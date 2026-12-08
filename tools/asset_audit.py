#!/usr/bin/env python3
# =============================================================================
#  tools/asset_audit.py — «что из данных не так» одной командой
# =============================================================================
#  Зачем: часть ошибок видно не в коде, а в данных — пропала картинка у
#  предмета, не совпало имя файла с названием в таблице, у модели не тот
#  рост, у спрайт-листа неверный размер тайла. Игрок это замечает как
#  «иконка не такая», а искать приходится по всему репозиторию.
#
#  Скрипт читает ТОЛЬКО источники (таблицы в t_inventory.c, константы
#  в t_textures.h, файлы в assets/) и печатает список проблем. Ничего
#  не меняет.
#
#  Запуск:  make assets
#
#  Два уровня вывода, и это важно:
#    ПРОБЛЕМЫ — то, что в игре будет видно как ошибка (нет иконки, предмет
#               в карте назван не так, разговор ведёт в несуществующий шаг).
#               Из-за них скрипт возвращает rc=1.
#    ЗАМЕТКИ  — состояние данных, а не поломка (мелкий спрайт, лишний
#               шестой файл травы). rc остаётся 0: иначе проверку встроить
#               в сборку нельзя, она всегда была бы красной.
# =============================================================================
import os
import re
import glob
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


def items():
    """Названия и слаг-имена предметов из таблицы g_defs."""
    text = read("src/t_inventory.c")
    names = re.findall(r'^\s*\{ "([^"]+)",\s*TINV_CAT_', text, re.M)

    slugs = {}
    block = re.search(r"g_slugs\[\]\s*=\s*\{(.*?)\};", text, re.S)
    if block:
        for ru, slug in re.findall(r'\{ "([^"]+)",\s*"([^"]+)" \}', block.group(1)):
            slugs[ru] = slug

    return names, slugs


def sprite_consts():
    text = read("src/t_textures.h")

    def num(name):
        m = re.search(r"#define\s+" + name + r"\s+(\d+)", text)
        return int(m.group(1)) if m else None

    return {k: num(k) for k in
            ("TSPRITE_TILE", "TSPRITE_ATLAS", "TSPRITE_PAD", "TSPRITE_COLS", "TSPRITE_ROWS")}


def item_lookup():
    """Русское имя -> (категория, «групповое» имя для заданий).

    Нужно, чтобы проверить «item» из карты: такого предмета не существует —
    он молча не подберётся, и сундук будет пустым при открытии.
    """
    text = read("src/t_inventory.c")
    cats = {}
    for ru, cat in re.findall(r'^\s*\{ "([^"]+)",\s*(TINV_CAT_[A-Z]+)', text, re.M):
        cats[ru] = cat
    groups = {}
    for cat, group in re.findall(r'case (TINV_CAT_[A-Z]+):\s*return "([^"]+)"', text):
        groups[cat] = group
    return cats, groups


def map_entities():
    """Сущности из карты TrenchBroom: списком словарей свойств.

    Разбор нарочно наивный: .map от TrenchBroom — плоский текст, где
    сущность это { "ключ" "значение" ... }. Полноценный разбор не нужен.
    """
    path = os.path.join(ROOT, "assets", "levels", "level1.map")
    if not os.path.exists(path):
        return []

    ents = []
    cur = None
    for line in read("assets/levels/level1.map").splitlines():
        line = line.strip()
        if line.startswith("//"):
            continue
        if line.startswith("{"):
            cur = {}
            continue
        if line.startswith("}"):
            if cur is not None:
                ents.append(cur)
            cur = None
            continue
        if cur is None:
            continue
        m = re.match(r'"([^"]+)"\s+"([^"]*)"', line)
        if m:
            cur[m.group(1)] = m.group(2)
    return ents


def dialog_data():
    """Разговоры из assets/dialogs/npc.txt.

    Возвращает (говорящие, шаги). Шаг — словарь с полями owner/id/text/
    next/links. Ссылки важны: «дальше» и «действие переход» с опечаткой
    дают разговор, который молча обрывается посреди реплики, и найти
    это глазами в 143 строках текста почти нельзя.
    """
    npcs = []
    pages = []
    cur = None

    path = os.path.join(ROOT, "assets", "dialogs", "npc.txt")
    if not os.path.exists(path):
        return npcs, pages

    owner = ""
    for raw in read("assets/dialogs/npc.txt").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue

        word, _, rest = line.partition(" ")
        rest = rest.strip()

        if word == "говорящий":
            parts = rest.split(None, 1)
            owner = parts[0] if parts else ""
            npcs.append(owner)
            continue

        if word == "шаг":
            cur = {"owner": owner, "id": rest.split()[0] if rest else "",
                   "next": "", "links": [], "has_text": False}
            pages.append(cur)
            continue

        if cur is None:
            continue

        if word in ("текст", "реплика"):
            cur["has_text"] = True
        elif word == "дальше":
            cur["next"] = rest.split()[0] if rest else ""
        elif word == "действие":
            parts = rest.split()
            if len(parts) >= 2 and parts[0] == "переход":
                cur["links"].append(parts[1])

    return npcs, pages


def png_size(path):
    """Ширина/высота из заголовка PNG (IHDR) — без библиотек."""
    with open(path, "rb") as f:
        head = f.read(26)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    return (int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big"))


# Самая дешёвая проверка на испорченный файл: PNG начинается с подписи,
# GLB — с "glTF". Так «файл переименовали из .jpg» видно без библиотек.
def file_magic_ok(path):
    ext = os.path.splitext(path)[1].lower()
    with open(path, "rb") as f:
        head = f.read(12)

    if ext == ".png":
        return head[:8] == b"\x89PNG\r\n\x1a\n"
    if ext == ".glb":
        return head[:4] == b"glTF"
    if ext == ".wav":
        return head[:4] == b"RIFF" and head[8:12] == b"WAVE"
    if ext == ".ogg":
        return head[:4] == b"OggS"
    if ext == ".mp3":
        return head[:3] == b"ID3" or head[:2] in (b"\xff\xfb", b"\xff\xf3")
    return True


def main():
    problems = []
    ok = []

    names, slugs = items()
    ok.append("предметов в таблице: %d" % len(names))


    missing_slug = [n for n in names if n not in slugs]
    if missing_slug:
        problems.append("у предмета нет файлового имени (slug) — иконка не найдётся: "
                        + ", ".join(missing_slug))

    # 1. Иконки предметов: item_<slug>.png
    item_dir = os.path.join(ROOT, "assets", "textures")
    icons = 0
    for name in names:
        slug = slugs.get(name)
        if not slug:
            continue
        path = os.path.join(item_dir, "item_%s.png" % slug)
        if os.path.exists(path):
            icons += 1
            if not file_magic_ok(path):
                problems.append("item_%s.png не похож на PNG (переименованный файл?)"
                                % slug)
            size = png_size(path)
            if size and (size[0] < 16 or size[1] < 16):
                problems.append("иконка слишком мелкая (%dx%d): item_%s.png" % (size[0], size[1], slug))
        else:
            problems.append("нет иконки: assets/textures/item_%s.png  (предмет «%s»)" % (slug, name))
    ok.append("иконок найдено: %d из %d" % (icons, len([n for n in names if n in slugs])))

    # 2. Спрайт-лист травы: размер и число тайлов
    c = sprite_consts()
    tile, atlas, pad = c["TSPRITE_TILE"], c["TSPRITE_ATLAS"], c["TSPRITE_PAD"]
    cols, rows = c["TSPRITE_COLS"], c["TSPRITE_ROWS"]

    if tile and pad and atlas and (cols * tile > atlas or rows * tile > atlas):
        problems.append("сетка спрайт-листа не влезает: %d x %d тайлов по %d px при атласе %d"
                        % (cols, rows, tile, atlas))

    sprite_files = sorted(glob.glob(os.path.join(item_dir, "sprite_herb_*.png")))
    # Источники травы СЕЙЧАС маленькие и не квадратные: это не ошибка, а
    # состояние данных (их вписывают в тайл при загрузке). Поэтому в
    # «проблемы» не идёт, но печатается — как только художник положит
    # картинку в 170x170, строка исчезнет.
    notes = []
    for f in sprite_files:
        size = png_size(f)
        name = os.path.basename(f)

        if not size:
            problems.append("%s: не PNG" % name)
        elif size[0] != size[1]:
            notes.append("%s: %dx%d — не квадрат, при загрузке впишется в тайл"
                         % (name, size[0], size[1]))
        elif tile and size[0] < tile:
            notes.append("%s: %d px меньше тайла %d — на экране будет мыло"
                         % (name, size[0], tile))

    ok.append("спрайтов травы: %d" % len(sprite_files))

    # 2a. Какой файл какой траве достался. Это единственное место, где это
    #     видно: порядок задаёт массив herb_item_names в main.c, а не имя
    #     файла. Художнику нужно знать, что он рисует, — иначе «полынь»
    #     окажется крапивой. Таблицы в документации устаревают, поэтому
    #     печатаем её из кода.
    herb_names = []
    m = re.search(r"herb_item_names\[\]\s*=\s*\{(.*?)\};", read("src/main.c"), re.S)
    if m:
        herb_names = re.findall(r'"([^"]+)"', m.group(1))

    defs_cats, _ = item_lookup()

    for i, item in enumerate(herb_names):
        if item not in defs_cats:
            problems.append("трава: вид «%s» в herb_item_names отсутствует в таблице "
                            "предметов — у него не будет ни описания, ни иконки" % item)

    if herb_names and len(herb_names) > len(sprite_files):
        problems.append("видов травы %d, а файлов sprite_herb_*.png всего %d — "
                        "часть видов останется без своей картинки"
                        % (len(herb_names), len(sprite_files)))

    # Первое совпадение по имени выигрывает (см. therb_variant_of_name),
    # поэтому «полынь» на втором месте — это не второй тайл полыни, а
    # просто пустой слот: его картинку никто не увидит.
    mapping = []
    seen = set()
    for i, item in enumerate(herb_names):
        if i >= len(sprite_files):
            break
        if item in seen:
            mapping.append("sprite_herb_%d.png -> (не используется, «%s» уже занята "
                           "ранее)" % (i + 1, item))
            notes.append("sprite_herb_%d.png не показывается: вид «%s» уже занял "
                         "более ранний тайл" % (i + 1, item))
            continue
        seen.add(item)
        mapping.append("sprite_herb_%d.png -> %s" % (i + 1, item))

    # 3. Модели людей: имя файла = роль
    roles = ["herbalist", "merchant"]
    for role in roles:
        path = os.path.join(ROOT, "assets", "models", "npc_%s.glb" % role)
        if not os.path.exists(path):
            problems.append("нет модели роли «%s»: assets/models/npc_%s.glb" % (role, role))
        elif not file_magic_ok(path):
            problems.append("npc_%s.glb не начинается с glTF — это не модель"
                            % role)

    ok.append("моделей людей: %d из %d"
              % (sum(os.path.exists(os.path.join(ROOT, "assets", "models", "npc_%s.glb" % r))
                     for r in roles), len(roles)))

    # 4. Звук: расширения, которые движок умеет читать
    audio = []
    for ext in ("*.wav", "*.ogg", "*.flac", "*.mp3"):
        audio += glob.glob(os.path.join(ROOT, "assets", "audio", "**", ext), recursive=True)
    others = [f for f in glob.glob(os.path.join(ROOT, "assets", "audio", "**", "*"), recursive=True)
              if os.path.isfile(f) and not f.lower().endswith((".wav", ".ogg", ".flac", ".mp3"))]
    # README/LICENSE рядом со звуками — это нормально, а не «битый звук».
    ignored = (".md", ".txt")
    others = [f for f in others if not f.lower().endswith(ignored)]
    if others:
        problems.append("звуковые файлы в неизвестном формате (движок их не сыграет): "
                        + ", ".join(os.path.relpath(f, ROOT) for f in others[:5]))
    # Заголовок файла: переименованный .jpg с именем ".wav" raylib не прочитает,
    # а лог скажет только «звук не загрузился» — без имени причины.
    for f in audio:
        if not file_magic_ok(f):
            problems.append("звук не в своём формате (переименован?): assets/audio/%s"
                            % os.path.relpath(f, os.path.join(ROOT, "assets", "audio")))

    ok.append("звуковых файлов: %d" % len(audio))

    # 4a. Текстуры мира: шесть имён заданы в t_textures.c. Нет файла — стена
    #  рисуется процедурной, и «своя текстура не подхватилась» выглядит как
    #  «я положил картинку, а её нет». Поэтому проверяем именно список.
    world_tex = re.findall(r'const char \*names\[TEX_INDEX_COUNT\] = \{(.*?)\};',
                           read("src/t_textures.c"), re.S)
    if world_tex:
        wanted = re.findall(r'"([^"]+)"', world_tex[0])
        #  Своя картинка может лежать и в textures/custom/ — она перекрывает
        #  заглушку. Считать её отсутствующей значило бы советовать положить
        #  файл, который уже лежит.
        absent = [n for n in wanted
                  if not os.path.exists(os.path.join(item_dir, n + ".png"))
                  and not os.path.exists(os.path.join(item_dir, "custom", n + ".png"))]
        for n in absent:
            notes.append("нет своей текстуры %s.png — этот материал рисуется "
                         "кодом (положить файл можно в textures/ или в "
                         "textures/custom/, подхватится сам)" % n)
        ok.append("текстур мира: %d из %d" % (len(wanted) - len(absent), len(wanted)))

    # 5. Карта: предметы и люди из сущностей TrenchBroom
    #    Самая обидная ошибка — опечатка в «item»: предмет просто не появится,
    #    и это выглядит как «сундук пустой», а не как ошибка данных.
    cats, groups = item_lookup()
    # «монеты» и «деньги» — не предмет, а счётчик: tinv_add_money, отдельная
    # строка в сумке. Поэтому их нет в таблице, но в карте они законны.
    money = {"монеты", "деньги"}
    known = set(cats) | set(groups.values()) | money
    ents = [e for e in map_entities() if "classname" in e]

    used_items = set()
    for e in ents:
        for key in ("item", "reward"):
            val = e.get(key, "")
            if val and val not in known:
                problems.append("в карте у «%s» %s «%s» — такого предмета нет"
                                % (e["classname"], key, val))
            if val:
                used_items.add(val)

        if e["classname"] == "npc_talker":
            role = e.get("role", "")
            if not role:
                notes.append("человек «%s» без role — получит роль по умолчанию"
                             % e.get("name", "?"))
            elif role.replace("npc_", "") not in roles:
                problems.append("в карте у человека «%s» роль «%s», а модели "
                                "assets/models/npc_%s.glb нет"
                                % (e.get("name", "?"), role, role.replace("npc_", "")))

    ok.append("сущностей в карте: %d (предметов из таблицы: %d)"
              % (len(ents), len(used_items)))

    # 6. Имена файлов иконок: в списке g_slugs не должно быть строк, которых
    #    нет в таблице g_defs. Это «мёртвое» имя: файл item_<slug>.png лежит,
    #    но ни один предмет на него не ссылается — и предмет с таким именем
    #    (например «основа») рисуется общим тайлом травы.
    # Одно файловое имя может обслуживать два написания (верёвка/веревка),
    # поэтому «осиротевшим» считается только имя, на которое не ссылается
    # НИ ОДИН предмет из таблицы.
    used_slugs = {slugs[n] for n in names if n in slugs}
    # «монеты» — счётчик (см. выше), у него своя иконка, но строки в
    # таблице предметов нет и не будет.
    orphans = sorted(ru for ru in set(slugs) - set(names) - money
                     if slugs[ru] not in used_slugs)
    for ru in orphans:
        icon = os.path.join(item_dir, "item_%s.png" % slugs[ru])
        if os.path.exists(icon):
            problems.append("есть иконка и файловое имя, но нет строки в таблице "
                            "предметов: «%s» (item_%s.png)" % (ru, slugs[ru]))
        else:
            notes.append("файловое имя «%s» есть, а предмета в таблице нет — "
                         "можно удалить строку или добавить предмет" % ru)

    # 7. Диалоги: ссылки «дальше» и «действие переход» должны существовать
    npcs, pages = dialog_data()
    ids = {(p["owner"], p["id"]) for p in pages}

    for p in pages:
        owner, pid = p["owner"], p["id"]
        if not p["has_text"] and not p["next"] and not p["links"]:
            problems.append("шаг «%s/%s» пустой: ни текста, ни перехода" % (owner, pid))

        for target in ([p["next"]] if p["next"] else []) + p["links"]:
            if (owner, target) not in ids:
                problems.append("диалог «%s»: шаг «%s» ведёт в «%s», а такого шага нет"
                                % (owner, pid, target))

    for owner in npcs:
        if not any(p["owner"] == owner and p["id"] == "начать" for p in pages):
            problems.append("у говорящего «%s» нет шага «начать» — разговор не начнётся"
                            % owner)

    ok.append("разговоров: %d (говорящих %d, шагов %d)" % (len(npcs), len(npcs), len(pages)))

    # 7a. Каждый говорящий в файле должен стоять в карте: иначе разговор
    #     есть, а человека с таким "dialog" нет — реплики никто не услышит.
    dialog_in_map = {e.get("dialog", "") for e in ents if e.get("dialog")}
    for owner in npcs:
        if owner not in dialog_in_map:
            problems.append("разговор «%s» есть в npc.txt, но в карте нет человека "
                            "со свойством dialog «%s»" % (owner, owner))

    # 7b. Звуки: что код просит по имени, должно лежать в паке.
    #     Опечатка в имени звука — это просто тишина, без единой ошибки в логе,
    #     поэтому проверяем списком.
    #  Код больше не зовёт звуки по имени: он зовёт РОЛИ («snd_coin»), а
    #  какое имя за ролью — решает карта в src/t_sndmap.c. Поэтому проверяем
    #  две вещи: все роли из кода есть в таблице и ни одно правило не
    #  осталось без единого файла — иначе это тишина без ошибки в логе.
    asked = set()
    for src_file in glob.glob(os.path.join(ROOT, "src", "*.c")):
        text = open(src_file, encoding="utf-8").read()
        asked |= set(re.findall(r'taudio_play_named(?:_loop)?\([^,]+,\s*"([^"]+)"', text))
        asked |= set(re.findall(r'play_role\([^,]+,\s*"([^"]+)"', text))

    #  Таблица ролей: «snd_x», затем её ключи в фигурных скобках.
    rules = {}
    sndmap = read("src/t_sndmap.c") if os.path.exists(os.path.join(ROOT, "src", "t_sndmap.c")) else ""
    for m in re.finditer(r'\{\s*"(snd_[a-z_0-9]+)"\s*,\s*\{(.*?)\}\s*,\s*TSND_', sndmap, re.S):
        rules[m.group(1)] = re.findall(r'"([^"]+)"', m.group(2))

    known = set(rules)
    for role in sorted(asked & known):
        keys = rules[role]
        #  Хоть один ключ роли должен существовать хоть где-то: в нашем паке,
        #  в custom/ или в скачанном наборе gl2/.
        found = False
        for key in keys:
            for base in ("hl2like", "custom", "gl2"):
                for ext in ("wav", "ogg", "flac", "mp3"):
                    if os.path.exists(os.path.join(ROOT, "assets", "audio", base, key + "." + ext)):
                        found = True
                        break
                if found: break
            if found: break
        if not found:
            notes.append("роль «%s» есть в коде, но ни одного её файла нет "
                         "(играет встроенный запасной): %s"
                         % (role, ", ".join(keys[:3])))

    have_sounds = set()
    for f in audio:
        rel = os.path.relpath(f, os.path.join(ROOT, "assets", "audio"))
        parts = rel.split(os.sep)
        have_sounds.add("/".join(parts[1:]).rsplit(".", 1)[0])

    #  Роль, которой нет в таблице, — это опечатка в main.c: она молчит
    #  всегда, потому что искать нечего.
    for role in sorted(asked - known):
        if role.startswith("snd_") and "/" not in role:
            problems.append("код зовёт роль «%s», а в src/t_sndmap.c её нет — "
                            "звук не сыграет никогда" % role)

    ok.append("ролей звука просит код: %d, правил в таблице: %d"
              % (len(asked), len(rules)))

    # 8. Шрифт интерфейса: должен уметь кириллицу (проверяется по имени файла)
    fonts = glob.glob(os.path.join(ROOT, "assets", "fonts", "*.ttf"))
    if not fonts:
        problems.append("нет ни одного .ttf в assets/fonts — интерфейс останется без кириллицы")
    ok.append("шрифтов: %d" % len(fonts))

    # ---- Вывод ---------------------------------------------------------------
    print("АУДИТ ДАННЫХ (assets/ + таблицы в src/)")
    for line in ok:
        print("  . " + line)

    if mapping:
        print("\nКАКОЙ ФАЙЛ КАКОЙ ТРАВЕ (порядок задаёт main.c):")
        for line in mapping:
            print("  . " + line)

    if notes:
        print("\nЗАМЕТКИ (%d) — не ошибки, но стоит знать:" % len(notes))
        for n in notes:
            print("  ~ " + n)

    if problems:
        print("\nПРОБЛЕМЫ (%d):" % len(problems))
        for p in problems:
            print("  ! " + p)
        return 1

    print("\nпроблем нет")
    return 0


if __name__ == "__main__":
    sys.exit(main())

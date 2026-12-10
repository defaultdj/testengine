#!/usr/bin/env python3
# =============================================================================
#  tools/gen_map.py — карта кода для человека и для ИИ
# =============================================================================
#  Зачем: чтобы понять «где что лежит», не читая 19 тысяч строк. Файл
#  docs/MAP.md собирается ИЗ ИСХОДНИКОВ, поэтому он не врёт: если функция
#  переехала в другой модуль, это видно после `make map`.
#
#  Что попадает в карту:
#    * модули: файл, строки, назначение (первая строка шапки), от чего зависит;
#    * публичный API: сигнатуры из .h (тело — не нужно, имена — нужны);
#    * тесты: какие блоки есть, где они и сколько в них проверок;
#    * шейдеры: константы GLSL;
#    * данные: config.ini, ассеты, паки звука.
#
#  Чего в карте НЕТ намеренно: текста функций и объяснений «почему так».
#  «Почему» живёт в шапках модулей и в docs/design.md — карта только
#  отвечает на вопрос «куда смотреть».
#
#  Запуск:  make map        (перезаписать docs/MAP.md)
#           make map-check  (проверить, что карта не устарела)
# =============================================================================
import os
import re
import sys
import glob

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Метка в консоли: fprintf(stderr, "\n[имя]\n"). В исходнике обратный слэш
# и n — два символа, поэтому в шаблоне их тоже два.
LABEL_RE = re.compile(r'fprintf\(stderr, "\\n\[([^\]]+)\]')
OUT = os.path.join(ROOT, "docs", "MAP.md")

TYPE_PREFIX = (
    "void", "bool", "int", "float", "double", "char", "const", "unsigned",
    "size_t", "Vector2", "Vector3", "Matrix", "Rectangle", "Color",
    "Texture2D", "RenderTexture2D", "Camera3D", "Model", "Shader", "Font",
    "Mesh", "struct", "T",
)


def rel(p):
    return os.path.relpath(p, ROOT)


def read(p):
    with open(p, encoding="utf-8") as f:
        return f.read()


def header_purpose(text):
    """Первая содержательная строка шапки: «//  t_x.h — ...» или текст ниже."""
    lines = text.split("\n")
    for line in lines[:6]:
        s = line.strip()
        if not s.startswith("//"):
            continue
        s = s[2:].strip()
        if not s or set(s) <= set("=-"):
            continue
        # «t_x.h — смысл» -> смысл
        m = re.match(r"^t_\w+\.[ch]\s*[—-]\s*(.+)$", s)
        return (m.group(1) if m else s).strip()
    return ""


def module_purpose(path, text):
    """Назначение модуля: из .h, иначе из .c."""
    h = os.path.splitext(path)[0] + ".h"
    if os.path.exists(h):
        p = header_purpose(read(h))
        if p:
            return p
    return header_purpose(text)


def strip_comments(text):
    out = []
    for line in text.split("\n"):
        if line.strip().startswith("//"):
            continue
        out.append(line)
    return "\n".join(out)


def public_api(hpath):
    """Сигнатуры функций из заголовка. Тела, typedef и макросы — мимо."""
    if not os.path.exists(hpath):
        return []

    text = strip_comments(read(hpath))
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)

    # Разрезаем по ';' верхнего уровня (скобки не считаем: прототипы плоские,
    # а struct/typedef отсеются по ключевым словам).
    parts = text.split(";")
    api = []

    with open(hpath, encoding="utf-8") as f:
        original = f.read().split("\n")

    for part in parts:
        stmt = " ".join(part.split())
        if not stmt or "(" not in stmt:
            continue
        if stmt.startswith("#") or "typedef" in stmt or "=" in stmt:
            continue
        if not stmt.startswith(TYPE_PREFIX):
            continue
        if not re.match(r"^[A-Za-z_][\w \t\*]*\b\w+\s*\(", stmt):
            continue

        # Номер строки, где объявлена — чтобы сразу прыгнуть.
        name_m = re.search(r"\b(\w+)\s*\(", stmt)
        name = name_m.group(1) if name_m else ""
        lineno = 0
        for i, l in enumerate(original, 1):
            if name and re.search(r"\b" + re.escape(name) + r"\s*\(", l) and not l.strip().startswith("//"):
                lineno = i
                break

        stmt = stmt.replace("struct TNpcSet", "TNpcSet")
        api.append((stmt, lineno))

    # Убираем дубли (одно объявление, разбитое переносом)
    seen, uniq = set(), []
    for stmt, lineno in api:
        key = re.sub(r"\s+", "", stmt)
        if key in seen:
            continue
        seen.add(key)
        uniq.append((stmt, lineno))
    return uniq


def deps(cpath):
    text = read(cpath)
    out = []
    for m in re.finditer(r'^#include\s+"(t_\w+)\.h"', text, re.M):
        name = m.group(1)
        if name not in out:
            out.append(name)
    return out


def split_functions(text):
    """Функции одного файла: (имя, строка начала, строка конца).

    Не настоящий парсер C, но для стиля проекта (фигурная скобка на своей
    строке, `}` в нулевой колонке) этого достаточно. Считать скобки внутри
    строк и комментариев не надо: в объявлениях функций их нет.
    """
    out = []
    lines = text.split("\n")
    cur = None

    for i, line in enumerate(lines, 1):
        if cur is None:
            m = re.match(r"^(?:static\s+)?\w[\w \*]*\b(\w+)\s*\([^;]*$", line)
            if m and "(" in line:
                cur = {"name": m.group(1), "line": i, "end": i}
            continue

        if line.startswith("}"):
            cur["end"] = i
            out.append(cur)
            cur = None

    return out


def test_sections():
    """Разделы тестов: по одной функции на раздел.

    Каждая `test_x()` печатает свою метку `[имя]` первой строкой — по ней
    консоль и говорит, где провал. Поэтому раздел = функция, а метка —
    то, что написано в её теле.

    Проверки разъехались по `tests/test_*.c`, поэтому сканируем все такие
    файлы, а порядок берём из run_tests.c: там видно, в каком порядке они
    реально запускаются (и в каком порядке печатается консоль).
    """
    run_path = os.path.join(ROOT, "tests", "run_tests.c")
    order = []
    for line in read(run_path).split("\n"):
        m = re.match(r"^\s+(test_\w+)\(\);", line)
        if m:
            order.append(m.group(1))
    rank = {name: i for i, name in enumerate(order)}

    sections = []
    for path in sorted(glob.glob(os.path.join(ROOT, "tests", "test_*.c"))):
        text = read(path)
        lines = text.split("\n")
        rel = os.path.relpath(path, ROOT)

        for f in split_functions(text):
            if not f["name"].startswith("test_"):
                continue

            label = ""
            checks = 0
            for line in lines[f["line"] - 1:f["end"]]:
                m = LABEL_RE.search(line)
                if m and not label:
                    label = m.group(1)
                checks += line.count("CHECK(")

            # Помощники вроде test_aim_camera() — не раздел: у них нет метки
            # и нет проверок. В список идут только настоящие тесты.
            if not label and checks == 0:
                continue

            sections.append({"label": label or f["name"], "name": f["name"],
                             "line": f["line"], "end": f["end"], "checks": checks,
                             "file": rel})

    # Неизвестные (не вызванные из main) — в конец, чтобы не терять.
    sections.sort(key=lambda s: rank.get(s["name"], 10**9))
    return sections


def shaders_info():
    path = os.path.join(ROOT, "src", "t_shaders.c")
    text = read(path)
    out = []
    for m in re.finditer(r"^const char \*(\w+)\s*=", text, re.M):
        name = m.group(1)
        lineno = text[: m.start()].count("\n") + 1
        kind = "вершинный" if name.endswith("_VS") else ("фрагментный" if name.endswith("_FS") else "")
        out.append((name, lineno, kind))
    return out


def assets_info():
    out = []
    patterns = [
        ("модели", "assets/models/*.glb"),
        ("текстуры", "assets/textures/*.png"),
        ("спрайты-листы", "assets/textures/sprite_*.png"),
        ("карты", "assets/levels/*"),
        ("списки моделей", "assets/*.props"),
        ("диалоги", "assets/dialogs/*"),
        ("шрифты", "assets/fonts/*"),
        ("звук", "assets/audio/**/*"),
    ]
    for label, pat in patterns:
        files = glob.glob(os.path.join(ROOT, pat), recursive=True)
        files = [f for f in files if os.path.isfile(f)]
        if files:
            total = sum(os.path.getsize(f) for f in files)
            out.append((label, len(files), total, rel(os.path.dirname(files[0])) + "/"))
    return out


def human_size(n):
    if n >= 1024 * 1024:
        return "%.1f МБ" % (n / 1024.0 / 1024.0)
    if n >= 1024:
        return "%.0f КБ" % (n / 1024.0)
    return "%d Б" % n


def build():
    src_c = sorted(glob.glob(os.path.join(ROOT, "src", "*.c")))
    src_h = sorted(glob.glob(os.path.join(ROOT, "src", "*.h")))

    total_c = sum(len(read(f).split("\n")) for f in src_c)
    total_h = sum(len(read(f).split("\n")) for f in src_h)
    total_t = sum(len(read(f).split("\n"))
                  for f in glob.glob(os.path.join(ROOT, "tests", "*.c")))

    L = []
    A = L.append

    A("# Карта кода")
    A("")
    A("> **Файл собран автоматически** (`make map`). Правки перезапишутся —")
    A("> меняй исходники, а не этот файл. Устарела карта или нет — скажет")
    A("> `make map-check`.")
    A("")
    A("Отвечает на вопрос «куда смотреть», и только на него. «Почему так» —")
    A("в шапках модулей и в [design.md](design.md), «что дальше» — в")
    A("[next-session.md](next-session.md).")
    A("")
    A("Объём: **%d** строк кода (`src/*.c`), **%d** строк в заголовках,"
      " **%d** строк тестов." % (total_c, total_h, total_t))
    A("")
    A("---")
    A("")
    A("## 1. Модули")
    A("")
    A("| модуль | строк | назначение | зависит от |")
    A("|---|---:|---|---|")
    for c in src_c:
        text = read(c)
        lines = len(text.split("\n"))
        name = os.path.splitext(os.path.basename(c))[0]
        d = [x for x in deps(c) if x != name]
        A("| `%s` | %d | %s | %s |" % (
            name, lines, module_purpose(c, text),
            ", ".join("`%s`" % x for x in d) if d else "—"))
    A("")
    A("## 2. Публичный API")
    A("")
    A("Только объявления из `.h` — по ним видно, что модуль умеет, не читая")
    A("реализацию. Номер строки — в заголовке.")
    A("")
    for h in src_h:
        api = public_api(h)
        name = os.path.basename(h)
        A("### `%s` — %s" % (name, header_purpose(read(h))))
        A("")
        if not api:
            A("_(только типы и константы)_")
            A("")
            continue
        A("```c")
        for stmt, lineno in api:
            A("%s;   // %s:%d" % (stmt, name, lineno))
        A("```")
        A("")

    A("## 3. Тесты")
    A("")
    sections = test_sections()
    A("Проверки разъехались по `tests/test_*.c` (один файл — один блок),")
    A("запускает их `tests/run_tests.c`. Всего проверок: **%d**."
      % sum(s2["checks"] for s2 in sections))
    A("")
    A("Разделы идут в том же порядке, что и в консоли: провал печатается")
    A("`[метка]`, поэтому ищи метку из вывода, а строку — в своём файле.")
    A("")
    A("| метка в консоли | функция | файл | строки | проверок |")
    A("|---|---|---|---|---:|")
    for sec in sections:
        A("| `[%s]` | `%s()` | `%s` | %d–%d | %d |" % (
            sec["label"], sec["name"], sec["file"],
            sec["line"], sec["end"], sec["checks"]))
    A("")
    A("Самый большой раздел — `[%s]` (%d проверок)." % (
        max(sections, key=lambda x: x["checks"])["label"],
        max(sec["checks"] for sec in sections)))
    A("")
    A("## 4. Шейдеры (`src/t_shaders.c`)")
    A("")
    A("| константа | вид | строка |")
    A("|---|---|---:|")
    for name, lineno, kind in shaders_info():
        A("| `%s` | %s | %d |" % (name, kind or "—", lineno))
    A("")
    A("GLSL — только ASCII. Кириллица в шейдере превращается в чёрный экран")
    A("без сообщения; это проверяет `test_shaders()`.")
    A("")
    A("## 5. Данные")
    A("")
    A("| что | файлов | вес | где |")
    A("|---|---:|---:|---|")
    for label, n, size, where in assets_info():
        A("| %s | %d | %s | `%s` |" % (label, n, human_size(size), where))
    A("")
    A("Уровень — `assets/levels/level1.map` (TrenchBroom), запасной —")
    A("`level1.txt`. Список моделей в сцене — `assets/level1.props`.")
    A("Настройки — `config.ini` (ключи и значения по умолчанию — в")
    A("`src/t_config.c`, `tconfig_set_defaults`).")
    A("")

    return "\n".join(L)


def main():
    text = build()
    check = "--check" in sys.argv

    if check:
        try:
            with open(OUT, encoding="utf-8") as f:
                old = f.read()
        except FileNotFoundError:
            old = ""
        if old != text:
            print("КАРТА УСТАРЕЛА: запусти `make map`", file=sys.stderr)
            return 1
        print("карта кода актуальна")
        return 0

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    print("записано: %s" % rel(OUT))
    return 0


if __name__ == "__main__":
    sys.exit(main())

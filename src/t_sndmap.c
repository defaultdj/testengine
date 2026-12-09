// =============================================================================
//  t_sndmap.c — карта звуков: роль в игре → файлы на диске
// =============================================================================
//  Смысл и три источника правил — в заголовке. Здесь только механика:
//  таблица ролей, разбор строки «роль=путь1,путь2», поиск роли по пути.
//
//  Почему всё состояние — статика модуля, а не поле TEngine: карту читают
//  из трёх мест (загрузка звука, звуковой аудит, тесты), и передавать её
//  через пол-движка ради сорока строк — лишний шум. Минус один: состояние
//  общее на процесс, поэтому tsnd_reset() есть и зовётся в тестах.
// =============================================================================
#include "t_sndmap.h"
#include "t_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// -----------------------------------------------------------------------------
//  Встроенная таблица: что за что отвечает
// -----------------------------------------------------------------------------
//  Слева роль (её зовёт main.c), справа — кандидаты в порядке предпочтения.
//  Первым идёт путь из набора HL2 (папка sound/ из GitHub), вторым — наш
//  пак hl2like, третьим — любой другой набор.
//
//  Почему не наоборот: свой пак у нас уже есть и играет, но игрок специально
//  скачал HL2 — значит его файлы важнее. Если HL2 нет, сразу берётся наш.
//
//  Последнее поле — запасной встроенный звук (синтез) на случай, когда нет
//  ни одного файла: игра не должна молчать из-за отсутствия ассетов.

typedef struct BuiltinRule {
    const char *role;
    const char *keys[TSDM_KEYS_MAX];
    int         fallback;
} BuiltinRule;

static const BuiltinRule k_builtin[] = {
    // Шаги — отдельная история: их набор собирается из папки steps/
    // (см. t_audio.c), потому что шаг должен звучать по кругу.
    { "snd_step", {
        "player/footsteps/concrete1", "player/footsteps/concrete2",
        "player/footsteps/concrete3", "player/footsteps/concrete4" },
      TSND_STEP },

    // Сумка: открыть — глухой удар по дереву, закрыть — мягкий стук.
    { "snd_bag_open",  { "physics/wood/wood_box_impact_soft2", "physics/wood_hit" },        TSND_PICKUP },
    { "snd_bag_close", { "physics/wood/wood_box_impact_soft3", "physics/thud_soft" },       TSND_PICKUP },

    // Взял предмет / монеты / отказ.
    { "snd_pickup", { "items/battery_pickup", "items/ammo_pickup", "ui/pickup" },           TSND_PICKUP },
    { "snd_coin",   { "ambient/levels/labs/coinslot1", "ui/coin" },                         TSND_COIN },
    { "snd_deny",   { "common/wpn_denyselect", "buttons/beep_err" },                        TSND_DENY },
    { "snd_ui_click", { "ui/buttonclick", "buttons/click" },                                TSND_PICKUP },

    // Сундук: скрип крышки + скрип дерева при открытии.
    { "snd_chest", { "doors/door_squeek1", "ambient/materials/wood_creak4", "ui/door_creak" }, TSND_CREAK },

    // Выбросил вещь на пол.
    { "snd_drop", { "physics/body/body_medium_impact_soft1", "physics/body_fall" },         TSND_PICKUP },

    // Тянешь траву: шелест стеблей. В HL2 отдельного «треска травы» нет,
    // поэтому берём шаги по траве — на слух это тот же шелест, и он не
    // звучит как металл, пока куст ещё в земле.
    { "snd_pluck_pull", { "player/footsteps/grass1", "player/footsteps/grass2",
                          "player/footsteps/grass3", "player/footsteps/grass4",
                          "physics/cardboard/cardboard_box_scrape_rough_loop1",
                          "physics/metal_scrape" },                                    TSND_PICKUP },

    // Трава сорвана: ШАГИ ПО ТРАВЕ, а не «мясо».
    //
    //  Было physics/body/body_medium_break3 — в HL2 это разрыв плоти, и
    //  игрок сказал прямо: «звучит как будто мясо ударил, а не растение
    //  сорвал». Ошибка была моя: подбирал по слову «break», а не по
    //  материалу. Материал растения — шелест травы, и в наборе он есть
    //  отдельными файлами (grass1..4), поэтому роль играет набором.
    //
    //  physics/wood_break в конце — это НАШ запасной, из hl2like. Он тоже
    //  растение, поэтому годится, когда набора нет; но стоять в списке
    //  набора ему нельзя (см. taudio_play_role: у наборов наш пак идёт
    //  вторым проходом). Иначе при скачанном HL2 первым мог сыграть он.
    { "snd_pluck", { "player/footsteps/grass1", "player/footsteps/grass2",
                     "player/footsteps/grass3", "player/footsteps/grass4",
                     "physics/wood_break" },                                            TSND_PICKUP },

    // Ящик/шкаф: заряд удержания E.
    { "snd_hold_wood", { "physics/wood/wood_box_impact_hard2", "physics/wood_hit" },        TSND_PICKUP },

    // Трава выросла заново рядом — тихий шорох, не «фанфара».
    { "snd_grow", { "ambient/materials/bump1", "ui/craft" },                                TSND_PICKUP },

    // Кирка по камню: удар металла о породу, а не «разбить дерево».
    // Порядок файлов — от сухого звона к глухому стуку: первый удар по
    // целой жиле звенит, добивающий по пустой — глуше.
    { "snd_mine", { "physics/metal/metal_solid_impact_hard1",
                    "physics/metal/metal_solid_impact_hard2",
                    "physics/concrete/concrete_impact_hard1",
                    "physics/concrete/concrete_impact_hard2" },                             TSND_MINE },

    // Сердце при плохом здоровье.
    { "snd_heartbeat", { "player/heartbeat1", "ambient/heartbeat" },                         TSND_BREATH },

    // Стоны «где-то там» — две роли, чтобы не звучало одинаково.
    { "snd_groan_a", { "ambient/creatures/town_moan1", "ambient/groan_low" },                TSND_BREATH },
    { "snd_groan_b", { "ambient/creatures/town_muffled_cry1", "ambient/groan_deep" },       TSND_BREATH },

    // Капля в темноте.
    { "snd_drip", { "ambient/water/distant_drip1", "ambient/levels/canals/drip1",
                    "physics/glass_break" },                                                TSND_DRIP },

    // Смерть игрока.
    { "snd_hurt", { "player/pain1", "ui/hurt" },                                            TSND_HURT },
};

#define TSDM_BUILTIN_COUNT ((int)(sizeof(k_builtin)/sizeof(k_builtin[0])))

// -----------------------------------------------------------------------------
//  Состояние
// -----------------------------------------------------------------------------

static TSndRule g_rules[TSDM_ROLES_MAX];
static int      g_count = 0;

// Строчные буквы — как tstr_ieq в t_audio.c: только латиница. Имена файлов
// в чужих наборах латинские, кириллица тут не встречается.
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static bool ieq(const char *a, const char *b)
{
    if (!a || !b) return a == b;
    while (*a && *b) { if (lower(*a) != lower(*b)) return false; a++; b++; }
    return *a == *b;
}

// Убираем пробелы по краям и переводы строк: файл правят руками, и лишний
// пробел не должен ломать правило.
static void trim(char *s)
{
    if (!s) return;

    char *b = s;
    while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n') b++;
    if (b != s) memmove(s, b, strlen(b) + 1);

    size_t n = strlen(s);
    while (n > 0)
    {
        char c = s[n - 1];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        s[--n] = '\0';
    }
}

// Путь к виду, по которому сравниваем: без расширения, без ведущего «sound/»
// и без «./». Один вид на правило и на файл — иначе «sound/x/y.wav» и «x/y»
// не совпадут, и правило будет молча не работать.
static void canon_path(const char *in, char *out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = '\0';
    if (!in) return;

    const char *p = in;
    while (*p == ' ' || *p == '\t') p++;
    while (p[0] == '.' && p[1] == '/') p += 2;

    if (!strncmp(p, "sound/", 6) || !strncmp(p, "Sound/", 6)) p += 6;

    const char *slash = p;
    for (const char *q = p; *q; q++) if (*q == '\\') slash = q;   // виндовый путь
    (void)slash;

    // Копируем с заменой «\» на «/»: набор могли распаковать и на Windows.
    int i = 0;
    for (; p[i] && i < cap - 1; i++) out[i] = (p[i] == '\\') ? '/' : p[i];
    out[i] = '\0';

    // Обрезаем расширение — у правила и у файла оно не должно решать.
    char *dot = strrchr(out, '.');
    if (dot && (ieq(dot, ".wav") || ieq(dot, ".ogg") || ieq(dot, ".mp3") || ieq(dot, ".flac")))
        *dot = '\0';
}

// -----------------------------------------------------------------------------
//  Правила
// -----------------------------------------------------------------------------

int tsnd_count(void) { return g_count; }

const TSndRule *tsnd_rule(int i)
{
    if (i < 0 || i >= g_count) return NULL;
    return &g_rules[i];
}

int tsnd_index(const char *role)
{
    if (!role) return -1;
    for (int i = 0; i < g_count; i++)
        if (!strcmp(g_rules[i].role, role)) return i;
    return -1;
}

int tsnd_fallback(int role)
{
    if (role < 0 || role >= g_count) return g_rules[0].fallback;
    return g_rules[role].fallback;
}

void tsnd_reset(void)
{
    memset(g_rules, 0, sizeof(g_rules));
    g_count = 0;

    for (int i = 0; i < TSDM_BUILTIN_COUNT && g_count < TSDM_ROLES_MAX; i++)
    {
        TSndRule *r = &g_rules[g_count++];
        snprintf(r->role, sizeof(r->role), "%.*s", (int)sizeof(r->role) - 1, k_builtin[i].role);
        r->key_count = 0;
        r->fallback = k_builtin[i].fallback;

        // Роли про траву — наборы: у HL2 материал записан четырьмя файлами,
        // и одна и та же запись на каждый срыв звучит как метроном.
        r->rotating = !strcmp(r->role, "snd_pluck") ||
                      !strcmp(r->role, "snd_pluck_pull");

        for (int k = 0; k < TSDM_KEYS_MAX && k_builtin[i].keys[k]; k++)
        {
            canon_path(k_builtin[i].keys[k], r->key[r->key_count], TSDM_KEY_LEN);
            if (r->key[r->key_count][0]) r->key_count++;
        }
    }
}

bool tsnd_add(const char *line)
{
    if (!line) return false;

    char buf[512];
    snprintf(buf, sizeof(buf), "%s", line);
    trim(buf);

    if (!buf[0] || buf[0] == '#') return false;

    char *eq = strchr(buf, '=');
    if (!eq) return false;

    *eq = '\0';

    char role[TSDM_ROLE_LEN];
    snprintf(role, sizeof(role), "%.*s", (int)sizeof(role) - 1, buf);
    trim(role);
    if (!role[0]) return false;

    // Звёздочка на конце — «это набор вариантов». Снимаем её до поиска
    // роли: имя роли не должно зависеть от того, как её записали в файле.
    bool rotating = false;
    size_t rlen = strlen(role);
    if (role[rlen - 1] == '*')
    {
        role[rlen - 1] = '\0';
        trim(role);
        rotating = true;
        if (!role[0]) return false;
    }

    // Ключи через запятую. Пустых не считаем: «a,,b» — та же опечатка,
    // что «a, b», и должна работать.
    char keys[TSDM_KEYS_MAX][TSDM_KEY_LEN];
    int  nkeys = 0;

    char *cur = eq + 1;
    while (cur && nkeys < TSDM_KEYS_MAX)
    {
        char *comma = strchr(cur, ',');
        if (comma) *comma = '\0';

        canon_path(cur, keys[nkeys], TSDM_KEY_LEN);
        if (keys[nkeys][0]) nkeys++;

        cur = comma ? comma + 1 : NULL;
    }

    if (nkeys == 0) return false;

    // Своё правило перекрывает встроенное ЦЕЛИКОМ, а не дополняет его:
    // иначе «хочу свои монеты» продолжало бы играть наши при отсутствии
    // своего файла, и было бы не понять, чей звук слышишь.
    int idx = tsnd_index(role);

    if (idx < 0)
    {
        if (g_count >= TSDM_ROLES_MAX)
        {
            TLOG_WARN("карта звуков полна (%d ролей), «%s» не принята", TSDM_ROLES_MAX, role);
            return false;
        }
        idx = g_count++;
        memset(&g_rules[idx], 0, sizeof(g_rules[idx]));
        snprintf(g_rules[idx].role, sizeof(g_rules[idx].role), "%s", role);
        g_rules[idx].fallback = TSND_PICKUP;
    }

    TSndRule *r = &g_rules[idx];
    memset(r->key, 0, sizeof(r->key));
    r->key_count = nkeys;
    for (int i = 0; i < nkeys; i++)
        snprintf(r->key[i], sizeof(r->key[i]), "%.*s", (int)sizeof(r->key[i]) - 1, keys[i]);

    r->rotating = rotating;
    return true;
}

// -----------------------------------------------------------------------------
//  Файл ролей
// -----------------------------------------------------------------------------

int tsnd_load(const char *assets_dir)
{
    if (!assets_dir || !assets_dir[0]) return 0;

    char path[700];
    snprintf(path, sizeof(path), "%s/audio/custom/roles.txt", assets_dir);

    if (!FileExists(path)) return 0;

    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    int read = 0;
    char line[512];

    while (fgets(line, sizeof(line), f))
    {
        if (tsnd_add(line)) read++;
    }

    fclose(f);

    if (read > 0)
        TLOG_INFO("карта звуков: %d своих правил из %s", read, path);

    return read;
}

// -----------------------------------------------------------------------------
//  Поиск роли по пути
// -----------------------------------------------------------------------------
//  Роль определяется по началу пути, а не по полному совпадению: правило
//  говорит «player/footsteps/concrete1», а в наборе файлов four варианта, и
//  все они — шаги. Сравнение по префиксу нужно поэтому, и оно же спасает от
//  перечисления всех вариантов руками.

int tsnd_role_of_path(const char *path)
{
    char key[TSDM_KEY_LEN];
    canon_path(path, key, sizeof(key));
    if (!key[0]) return -1;

    int best = -1;
    size_t best_len = 0;

    for (int i = 0; i < g_count; i++)
    {
        const TSndRule *r = &g_rules[i];

        for (int k = 0; k < r->key_count; k++)
        {
            size_t len = strlen(r->key[k]);
            if (len == 0) continue;

            // Совпадение обязано кончаться на границе пути: «concrete1» не
            // должен цеплять «concrete10», иначе один вариант шага заберёт
            // себе чужие файлы. Граница — конец строки или «/».
            if (strncmp(key, r->key[k], len) != 0) continue;
            if (key[len] && key[len] != '/') continue;

            // Самое длинное совпадение важнее короткого: path/wood_hit
            // должен попасть в wood_hit, а не в wood.
            if (len > best_len) { best_len = len; best = i; }
        }
    }

    return best;
}

int tsnd_describe(int role, char *buf, int cap)
{
    if (!buf || cap <= 0) return 0;
    buf[0] = '\0';

    const TSndRule *r = tsnd_rule(role);
    if (!r) return 0;

    int n = snprintf(buf, (size_t)cap, "%s:", r->role);

    for (int k = 0; k < r->key_count && n < cap; k++)
        n += snprintf(buf + n, (size_t)(cap - n), "%s%s", k ? ", " : " ", r->key[k]);

    return n;
}

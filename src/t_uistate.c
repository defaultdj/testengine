// =============================================================================
//  t_uistate.c — память о положении окон
// =============================================================================
#include "t_uistate.h"
#include "t_jason.h"
#include "t_log.h"

#include <math.h>
#include <sys/stat.h>

static TUiState g_state;

TUiState *tuistate(void) { return &g_state; }

void tuistate_init(TUiState *st)
{
    if (!st) return;
    memset(st, 0, sizeof(*st));
    for (int i = 0; i < TUI_WIN_COUNT; i++) st->win[i].valid = false;
}

// Создать папки на пути к файлу: "saves/ui.json" -> создаём "saves".
static void ensure_parent(const char *path)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", path);

    for (char *p = buf + 1; *p; p++)
    {
        if (*p != '/') continue;
        *p = '\0';
        mkdir(buf, 0755);
        *p = '/';
    }
}

// -----------------------------------------------------------------------------
//  Имена окон в файле
// -----------------------------------------------------------------------------
static const char *win_key(int which)
{
    switch (which)
    {
        case TUI_WIN_BAG:   return "bag";
        case TUI_WIN_TRADE: return "trade";
        case TUI_WIN_LOOT:  return "loot";
        default:            return NULL;
    }
}

void tuistate_set(TUiState *st, int which, float x, float y)
{
    if (!st || which < 0 || which >= TUI_WIN_COUNT) return;
    if (!isfinite(x) || !isfinite(y)) return;

    st->win[which].valid = true;
    st->win[which].x = x;
    st->win[which].y = y;
}

bool tuistate_get(const TUiState *st, int which, float *x, float *y)
{
    if (!st || which < 0 || which >= TUI_WIN_COUNT) return false;
    if (!st->win[which].valid) return false;

    float vx = st->win[which].x;
    float vy = st->win[which].y;

    // Мусор в файле (правили руками, старый формат) не должен утащить
    // окно за край. Отрицательные координаты — законные (окно может
    // висеть у левого края), но не безумные.
    if (!isfinite(vx) || !isfinite(vy)) return false;
    if (vx < -4000.0f || vx > 40000.0f) return false;
    if (vy < -4000.0f || vy > 40000.0f) return false;

    if (x) *x = vx;
    if (y) *y = vy;
    return true;
}

// -----------------------------------------------------------------------------
//  Разбор и запись
// -----------------------------------------------------------------------------
bool tuistate_parse(TUiState *st, const char *text)
{
    if (!st || !text) return false;

    tuistate_init(st);

    char err[256];
    TJValue *root = tj_parse(text, err, sizeof(err));
    if (!root)
    {
        TLOG_WARN("ui.json не разобрался: %s", err);
        return false;
    }

    for (int i = 0; i < TUI_WIN_COUNT; i++)
    {
        const char *key = win_key(i);
        if (!key) continue;

        const TJValue *w = tj_get(root, key);
        if (!w) continue;

        double x = tj_get_num(w, "x", 0.0);
        double y = tj_get_num(w, "y", 0.0);

        tuistate_set(st, i, (float)x, (float)y);
    }

    tj_free(root);
    return true;
}

int tuistate_format(const TUiState *st, char *buf, int cap)
{
    if (!st || !buf || cap <= 0) return 0;

    int n = snprintf(buf, (size_t)cap, "{\n");

    bool first = true;
    for (int i = 0; i < TUI_WIN_COUNT; i++)
    {
        const char *key = win_key(i);
        if (!key || !st->win[i].valid) continue;

        n += snprintf(buf + n, (size_t)(cap - n), "%s  \"%s\": { \"x\": %.1f, \"y\": %.1f }",
                      first ? "" : ",\n", key, st->win[i].x, st->win[i].y);
        if (n >= cap) return cap;
        first = false;
    }

    n += snprintf(buf + n, (size_t)(cap - n), "\n}\n");
    return n;
}

bool tuistate_load(TUiState *st, const char *path)
{
    if (!st) return false;
    tuistate_init(st);

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        TLOG_INFO("память окон '%s' ещё не создана", path);
        return false;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > 16384) { fclose(f); return false; }

    char *text = (char *)malloc((size_t)size + 1);
    if (!text) { fclose(f); return false; }

    size_t got = fread(text, 1, (size_t)size, f);
    text[got] = '\0';
    fclose(f);

    bool ok = tuistate_parse(st, text);
    free(text);

    if (ok) TLOG_INFO("память окон загружена из %s", path);
    return ok;
}

bool tuistate_save(const TUiState *st, const char *path)
{
    // Пустой путь — «некуда писать», это не ошибка: так работают тесты и
    // режим без файлов.
    if (!st || !path || !path[0]) return false;

    ensure_parent(path);

    char buf[2048];
    tuistate_format(st, buf, (int)sizeof(buf));

    FILE *f = fopen(path, "wb");
    if (!f)
    {
        TLOG_WARN("не смог записать память окон в '%s'", path);
        return false;
    }

    fputs(buf, f);
    fclose(f);

    return true;
}

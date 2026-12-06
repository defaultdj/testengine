// =============================================================================
//  t_config.c
// =============================================================================
// strtok_r относится к POSIX, поэтому включаем нужный макрос ДО заголовков
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
    #define _POSIX_C_SOURCE 200809L
#endif

#include "t_config.h"
#include "t_math.h"

#include <ctype.h>

// --- Разбор значений ---------------------------------------------------------

static char *trim_ws(char *s)
{
    while (*s && isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) end--;
    *end = '\0';
    return s;
}

// Обрезает комментарий (; или #) — но только если он не внутри значения.
// Для наших настроек достаточно: '#' и ';' начинают комментарий везде,
// потому что ни одно значение их не содержит.
static void strip_comment(char *s)
{
    for (char *p = s; *p; p++)
    {
        if (*p == ';' || *p == '#') { *p = '\0'; return; }
    }
}

static bool tstr_ieq(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++; b++;
    }
    return (*a == '\0') && (*b == '\0');
}

static bool parse_bool(const char *v, bool *out)
{
    if (!strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "on") || !strcmp(v, "yes"))
    { *out = true; return true; }
    if (!strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "off") || !strcmp(v, "no"))
    { *out = false; return true; }
    return false;
}

static bool parse_float(const char *v, float *out)
{
    char *end = NULL;
    float f = strtof(v, &end);
    if (end == v || !isfinite(f)) return false;
    *out = f;
    return true;
}

static bool parse_int(const char *v, int *out)
{
    char *end = NULL;
    long n = strtol(v, &end, 10);
    if (end == v) return false;
    *out = (int)n;
    return true;
}

// "170,160,140" -> три числа 0..255
static bool parse_rgb(const char *v, float out[3])
{
    float r = 0, g = 0, b = 0;
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", v);

    char *save = NULL;
    char *tok = strtok_r(buf, ", ", &save);
    if (!tok || !parse_float(tok, &r)) return false;
    tok = strtok_r(NULL, ", ", &save);
    if (!tok || !parse_float(tok, &g)) return false;
    tok = strtok_r(NULL, ", ", &save);
    if (!tok || !parse_float(tok, &b)) return false;

    out[0] = tm_clampf(r, 0.0f, 255.0f);
    out[1] = tm_clampf(g, 0.0f, 255.0f);
    out[2] = tm_clampf(b, 0.0f, 255.0f);
    return true;
}

// --- Значения по умолчанию ---------------------------------------------------

void tconfig_set_defaults(TConfig *cfg)
{
    memset(cfg, 0, sizeof(*cfg));

    cfg->window_width       = 1280;
    cfg->window_height      = 720;
    cfg->fullscreen         = false;
    cfg->vsync              = true;
    cfg->fov                = 70.0f;
    cfg->mouse_sensitivity  = 0.0022f;

    cfg->move_speed         = 3.4f;
    cfg->run_multiplier     = 1.7f;
    cfg->eye_height         = 1.62f;
    cfg->player_radius      = 0.28f;
    cfg->head_bob           = 0.018f;

    cfg->fog_enabled        = true;
    cfg->fog_start          = 3.0f;
    cfg->fog_end            = 18.0f;
    cfg->fog_color[0]       = 26.0f;
    cfg->fog_color[1]       = 24.0f;
    cfg->fog_color[2]       = 30.0f;
    cfg->ambient            = 0.34f;
    cfg->specular           = 0.55f;
    cfg->textures_hidef     = true;
    cfg->tex_tile_meters    = 1.0f;
    cfg->gamma              = 1.0f;

    cfg->debug_camera_start = false;
    cfg->show_stats         = true;
}

void tconfig_sanitize(TConfig *cfg)
{
    if (cfg->window_width  < 320) cfg->window_width  = 320;
    if (cfg->window_width  > 7680) cfg->window_width = 7680;
    if (cfg->window_height < 200) cfg->window_height = 200;
    if (cfg->window_height > 4320) cfg->window_height = 4320;

    cfg->fov               = tm_clampf(cfg->fov, 30.0f, 110.0f);
    cfg->mouse_sensitivity = tm_clampf(cfg->mouse_sensitivity, 0.0002f, 0.02f);

    cfg->move_speed     = tm_clampf(cfg->move_speed, 0.2f, 30.0f);
    cfg->run_multiplier = tm_clampf(cfg->run_multiplier, 1.0f, 5.0f);
    cfg->eye_height     = tm_clampf(cfg->eye_height, 0.2f, 3.0f);
    cfg->player_radius  = tm_clampf(cfg->player_radius, 0.05f, 0.5f);
    cfg->head_bob       = tm_clampf(cfg->head_bob, 0.0f, 0.2f);

    // Туман: начало не должно быть за концом, иначе шейдер даст артефакты
    cfg->fog_start = tm_clampf(cfg->fog_start, 0.0f, 500.0f);
    cfg->fog_end   = tm_clampf(cfg->fog_end, cfg->fog_start + 0.5f, 2000.0f);
    cfg->ambient   = tm_clamp01(cfg->ambient);
    cfg->specular  = tm_clampf(cfg->specular, 0.0f, 4.0f);
    cfg->tex_tile_meters = tm_clampf(cfg->tex_tile_meters, 0.1f, 8.0f);
    cfg->gamma = tm_clampf(cfg->gamma, 0.3f, 3.0f);
}

// --- Применение ключа --------------------------------------------------------

// full_key вида "window.width" или "width" (если секции не было)
bool tconfig_apply_line(TConfig *cfg, const char *line_raw)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", line_raw);

    char *line = trim_ws(buf);
    if (*line == '\0' || *line == '[' || *line == ';' || *line == '#') return false;

    strip_comment(line);
    line = trim_ws(line);
    if (*line == '\0') return false;

    char *eq = strchr(line, '=');
    if (!eq) return false;
    *eq = '\0';

    char *key = trim_ws(line);
    char *val = trim_ws(eq + 1);
    if (*key == '\0') return false;

    // Сравнение без учёта регистра — люди пишут по-разному
    const char *k = key;

    #define KEY_IS(name) (tstr_ieq(k, name))
    #define AS_INT(field)   do { int v; if (parse_int(val, &v)) { cfg->field = v; return true; } return false; } while (0)
    #define AS_FLOAT(field) do { float v; if (parse_float(val, &v)) { cfg->field = v; return true; } return false; } while (0)
    #define AS_BOOL(field)  do { bool v; if (parse_bool(val, &v)) { cfg->field = v; return true; } return false; } while (0)

    // Ключи принимаем и с секцией, и без неё: "window.fov" и "fov" — одно и то же.
    // Так config.ini можно писать как угодно, а секции остаются для читаемости.
    if (KEY_IS("window.width") || KEY_IS("width"))    AS_INT(window_width);
    if (KEY_IS("window.height") || KEY_IS("height"))  AS_INT(window_height);
    if (KEY_IS("window.fullscreen") || KEY_IS("fullscreen")) AS_BOOL(fullscreen);
    if (KEY_IS("window.vsync") || KEY_IS("vsync"))    AS_BOOL(vsync);
    if (KEY_IS("window.fov") || KEY_IS("render.fov") || KEY_IS("fov")) AS_FLOAT(fov);
    if (KEY_IS("window.mouse_sensitivity") || KEY_IS("mouse_sensitivity")) AS_FLOAT(mouse_sensitivity);

    if (KEY_IS("player.move_speed") || KEY_IS("move_speed"))         AS_FLOAT(move_speed);
    if (KEY_IS("player.run_multiplier") || KEY_IS("run_multiplier")) AS_FLOAT(run_multiplier);
    if (KEY_IS("player.eye_height") || KEY_IS("eye_height"))         AS_FLOAT(eye_height);
    if (KEY_IS("player.radius") || KEY_IS("radius") || KEY_IS("player_radius")) AS_FLOAT(player_radius);
    if (KEY_IS("player.head_bob") || KEY_IS("head_bob"))             AS_FLOAT(head_bob);

    if (KEY_IS("render.fog_enabled") || KEY_IS("fog_enabled")) AS_BOOL(fog_enabled);
    if (KEY_IS("render.fog_start") || KEY_IS("fog_start"))     AS_FLOAT(fog_start);
    if (KEY_IS("render.fog_end") || KEY_IS("fog_end"))         AS_FLOAT(fog_end);
    if (KEY_IS("render.fog_color") || KEY_IS("fog_color"))
    {
        float c[3];
        if (parse_rgb(val, c)) { cfg->fog_color[0]=c[0]; cfg->fog_color[1]=c[1]; cfg->fog_color[2]=c[2]; return true; }
        return false;
    }
    if (KEY_IS("render.ambient") || KEY_IS("ambient"))   AS_FLOAT(ambient);
    if (KEY_IS("render.specular") || KEY_IS("specular")) AS_FLOAT(specular);
    if (KEY_IS("render.tex_tile_meters") || KEY_IS("tex_tile_meters")) AS_FLOAT(tex_tile_meters);
    if (KEY_IS("render.gamma") || KEY_IS("window.gamma") || KEY_IS("gamma")) AS_FLOAT(gamma);
    if (KEY_IS("render.textures_hidef") || KEY_IS("textures_hidef")) AS_BOOL(textures_hidef);

    if (KEY_IS("debug.camera_start") || KEY_IS("camera_start")) AS_BOOL(debug_camera_start);
    if (KEY_IS("debug.show_stats") || KEY_IS("show_stats"))     AS_BOOL(show_stats);

    #undef KEY_IS
    #undef AS_INT
    #undef AS_FLOAT
    #undef AS_BOOL

    return false;
}

// --- Загрузка файла ----------------------------------------------------------

bool tconfig_load(TConfig *cfg, const char *path)
{
    tconfig_set_defaults(cfg);
    cfg->keys_loaded = 0;
    cfg->keys_default = 0;

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        snprintf(cfg->source_path, sizeof(cfg->source_path), "%s", path ? path : "");
        tconfig_sanitize(cfg);
        return false;
    }

    snprintf(cfg->source_path, sizeof(cfg->source_path), "%s", path);

    char section[64] = "";
    char line[512];
    int line_no = 0;

    while (fgets(line, sizeof(line), f))
    {
        line_no++;

        char *t = trim_ws(line);
        if (*t == '[')
        {
            char *close = strchr(t, ']');
            if (close)
            {
                *close = '\0';
                snprintf(section, sizeof(section), "%s", trim_ws(t + 1));
            }
            continue;
        }
        if (*t == '\0' || *t == ';' || *t == '#') continue;

        // "width = 800" внутри [window] -> "window.width"
        char full[192];
        char probe[512];
        snprintf(probe, sizeof(probe), "%s", t);

        char *eq = strchr(probe, '=');
        if (!eq) { fprintf(stderr, "[config] строка %d: нет '=' — пропускаю\n", line_no); continue; }
        *eq = '\0';
        char *k = trim_ws(probe);

        if (section[0]) snprintf(full, sizeof(full), "%s.%s", section, k);
        else            snprintf(full, sizeof(full), "%s", k);

        if (tconfig_apply_line(cfg, full) || tconfig_apply_line(cfg, t))
        {
            cfg->keys_loaded++;
        }
        else
        {
            fprintf(stderr, "[config] строка %d: неизвестный ключ '%s' (или плохое значение)\n", line_no, full);
        }
    }
    fclose(f);

    tconfig_sanitize(cfg);
    return true;
}

// --- Шаблон конфига ----------------------------------------------------------

int tconfig_write_template(char *buf, int cap)
{
    static const char *text =
        "; ============================================================\n"
        ";  testengine — настройки\n"
        ";  Строки, начинающиеся с ';' или '#', — комментарии.\n"
        ";  Значения можно менять как угодно, движок всё зажмёт в разумные рамки.\n"
        "; ============================================================\n"
        "\n"
        "[window]\n"
        "width = 1280\n"
        "height = 720\n"
        "fullscreen = false\n"
        "vsync = true\n"
        "fov = 70                ; угол обзора по вертикали\n"
        "mouse_sensitivity = 0.0022\n"
        "\n"
        "[player]\n"
        "move_speed = 3.4        ; м/с, обычная ходьба\n"
        "run_multiplier = 1.7    ; во сколько раз быстрее при Shift\n"
        "eye_height = 1.62       ; высота глаз, м\n"
        "radius = 0.28           ; радиус игрока для столкновений, м\n"
        "head_bob = 0.018        ; покачивание головы при ходьбе (0 — выключить)\n"
        "\n"
        "[render]\n"
        "fog_enabled = true\n"
        "fog_start = 3.0         ; с какого расстояния начинается дымка\n"
        "fog_end = 18.0          ; на каком всё утопает в тумане\n"
        "fog_color = 26,24,30\n"
        "ambient = 0.34          ; общая засветка сцены\n"
        "specular = 0.55         ; сила блика на металле\n"
        "tex_tile_meters = 1.0   ; сколько метров занимает один повтор текстуры\n"
        "gamma = 1.0             ; яркость картинки: >1 светлее, <1 темнее\n"
        "textures_hidef = true   ; true — HD-текстуры, false — как в 2002-м\n"
        "\n"
        "[debug]\n"
        "camera_start = false    ; true — стартовать в свободной камере\n"
        "show_stats = true       ; FPS, позиция, счётчики\n";

    int n = (int)strlen(text);
    if (n > cap - 1) n = cap - 1;
    memcpy(buf, text, (size_t)n);
    buf[n] = '\0';
    return n;
}

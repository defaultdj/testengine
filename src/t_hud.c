// =============================================================================
//  t_hud.c
// =============================================================================
#include "t_hud.h"
#include "t_ui.h"
#include "t_log.h"

#include <stdarg.h>
#include <string.h>

// Цвета в духе старых игр: тёплый песок и болотная зелень
#define HUD_TEXT   (Color){ 226, 214, 186, 255 }
#define HUD_DIM    (Color){ 150, 142, 120, 255 }
#define HUD_ACCENT (Color){ 214, 168, 88, 255 }
#define HUD_BG     (Color){ 10, 9, 12, 205 }
#define HUD_WARN   (Color){ 214, 108, 68, 255 }

static bool load_fonts(THud *hud)
{
    // Пробуем сначала наши ассеты (их можно заменить на любой TTF),
    // потом системные шрифты — чтобы движок запускался где угодно.
    const char *candidates[] = {
        "assets/fonts/DejaVuSansMono.ttf",
        "assets/fonts/main.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };

    const char *found = NULL;
    for (int i = 0; i < T_ARRAY_COUNT(candidates); i++)
    {
        if (FileExists(candidates[i])) { found = candidates[i]; break; }
    }

    if (found)
    {
        // ВАЖНО: LoadFontEx с codepoints = NULL грузит ТОЛЬКО латиницу
        // (коды 32..126), поэтому весь русский текст превращался в "?????".
        // Поэтому собираем явный список кодов: ASCII + кириллица + знаки,
        // которые реально использует интерфейс.
        static int codepoints[512];
        int cp_count = 0;

        for (int c = 32; c <= 126; c++) codepoints[cp_count++] = c;      // латиница, цифры, пунктуация
        for (int c = 0x0410; c <= 0x044F; c++) codepoints[cp_count++] = c; // А-я
        codepoints[cp_count++] = 0x0401;   // Ё
        codepoints[cp_count++] = 0x0451;   // ё
        codepoints[cp_count++] = 0x00B0;   // градус °
        codepoints[cp_count++] = 0x2014;   // тире —
        codepoints[cp_count++] = 0x2013;   // – 
        codepoints[cp_count++] = 0x00AB;   // «
        codepoints[cp_count++] = 0x00BB;   // »
        codepoints[cp_count++] = 0x2026;   // …
        codepoints[cp_count++] = 0x2192;   // →
        codepoints[cp_count++] = 0x00D7;   // ×

        // Шрифт грузим в двух размерах: мелкий для статистики, крупный для консоли
        hud->font_small = LoadFontEx(found, 18, codepoints, cp_count);
        hud->font_big   = LoadFontEx(found, 26, codepoints, cp_count);

        if (hud->font_small.texture.id > 0 && hud->font_big.texture.id > 0)
        {
            // Билинейная фильтрация убирает "зубцы" на TTF при масштабировании
            SetTextureFilter(hud->font_small.texture, TEXTURE_FILTER_BILINEAR);
            SetTextureFilter(hud->font_big.texture, TEXTURE_FILTER_BILINEAR);
            TLOG_INFO("шрифт: %s (%d символов, включая кириллицу)", found, cp_count);
            return true;
        }
    }

    TLOG_WARN("TTF не найден, беру встроенный шрифт raylib (мелкий и без кириллицы)");
    hud->font_small = GetFontDefault();
    hud->font_big   = GetFontDefault();
    return false;
}

// Шрифт для подсказок из других модулей (t_interact рисует «[E] …»).
// Держим копию структуры Font — это просто id + атлас, копировать безопасно.
static Font g_prompt_font;

void draw_text_shadow(Font font, const char *text, Vector2 pos, float size, Color color);

bool thud_font_ready(void) { return g_prompt_font.texture.id > 0; }
Font thud_font(void) { return (g_prompt_font.texture.id > 0) ? g_prompt_font : GetFontDefault(); }

// -----------------------------------------------------------------------------
//  Экран загрузки
// -----------------------------------------------------------------------------
//  Окно уже создано, но мир ещё не собран. Здесь нельзя звать ничего из
//  HUD: шрифт грузится в конце, и thud_font() на этот момент пуст.
//
//  Поэтому рисуем встроенным шрифтом raylib и простыми прямоугольниками.
//  Плавность — своя: полоска догоняет заказанное значение, а не прыгает;
//  подпись меняется только когда реально сменился шаг.
static float g_load_shown = 0.0f;      // что видно сейчас (0..1)
static float g_load_want  = 0.0f;      // что заказали
static char  g_load_what[128] = "";    // подпись шага
static char  g_load_title[128] = "";   // заголовок окна

void thud_loading_begin(const char *title)
{
    g_load_shown = 0.0f;
    g_load_want  = 0.0f;

    snprintf(g_load_what,  sizeof(g_load_what),  "%s", "starting");
    snprintf(g_load_title, sizeof(g_load_title), "%s", title ? title : "");

    // Первый кадр рисуем сразу: иначе до следующего шага окно остаётся
    // чёрным, а именно этого мы и хотели избежать.
    thud_loading_step("starting", 0.0f);
}

void thud_loading_step(const char *what, float progress01)
{
    if (progress01 < 0.0f) progress01 = 0.0f;
    if (progress01 > 1.0f) progress01 = 1.0f;

    g_load_want = progress01;

    if (what && what[0]) snprintf(g_load_what, sizeof(g_load_what), "%s", what);

    // Догоняем заказанное, но не мгновенно: между шагами глаз успевает
    // увидеть движение. 0.25 — примерно за пять кадров.
    for (int i = 0; i < 6; i++)
        g_load_shown += (g_load_want - g_load_shown)*0.25f;

    if (g_load_shown < 0.0f) g_load_shown = 0.0f;

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    BeginDrawing();
    ClearBackground((Color){ 14, 13, 16, 255 });

    // Заголовок сверху, крупно (встроенный шрифт умеет только латиницу —
    // поэтому заголовок передаётся латиницей, см. t_hud.h).
    int title_size = sh/14;
    if (title_size < 18) title_size = 18;
    if (title_size > 48) title_size = 48;

    // Ширину считаем сама: MeasureText() в тестах (и на встроенном шрифте
    // при неинициализированном окне) может не быть — а экран загрузки
    // обязан работать всегда, даже когда «всё остальное ещё не готово».
    Font def = GetFontDefault();

    if (g_load_title[0])
    {
        int tw = (int)MeasureTextEx(def, g_load_title, (float)title_size, 1.0f).x;
        DrawText(g_load_title, (sw - tw)/2, sh/2 - title_size - 40, title_size,
                 (Color){ 214, 196, 152, 255 });
    }

    // Полоска: рамка + заливка. Ширина — треть экрана, но не больше 520 px:
    // на 4К полоска во весь экран выглядит как индикатор установщика.
    int bw = sw/3;
    if (bw > 520) bw = 520;
    if (bw < 160) bw = 160;

    int bh = 6;
    int bx = (sw - bw)/2;
    int by = sh/2;

    DrawRectangle(bx - 1, by - 1, bw + 2, bh + 2, (Color){ 60, 56, 48, 255 });
    DrawRectangle(bx, by, (int)(bw*g_load_shown), bh, (Color){ 214, 168, 88, 255 });

    // Подпись шага под полоской, мелко и приглушённо.
    if (g_load_what[0])
    {
        int fs = 16;
        int tw = (int)MeasureTextEx(def, g_load_what, (float)fs, 1.0f).x;
        DrawText(g_load_what, (sw - tw)/2, by + bh + 14, fs,
                 (Color){ 150, 142, 120, 255 });
    }

    EndDrawing();
}

void thud_loading_end(void)
{
    // Ничего не освобождаем: экран — это два числа и две строки. Функция
    // оставлена, чтобы вызывающий код читался симметрично.
    g_load_want = 1.0f;
    g_load_shown = 1.0f;
}

void thud_init(THud *hud)
{
    memset(hud, 0, sizeof(*hud));
    hud->show_stats = true;
    hud->show_help = false;
    hud->ready = load_fonts(hud);
    g_prompt_font = hud->font_small;
}

void thud_shutdown(THud *hud)
{
    g_prompt_font = (Font){ 0 };
    Font def = GetFontDefault();
    if (hud->font_small.texture.id != def.texture.id) UnloadFont(hud->font_small);
    if (hud->font_big.texture.id != def.texture.id)   UnloadFont(hud->font_big);
    memset(hud, 0, sizeof(*hud));
}

static void vsay(char *dst, int cap, const char *fmt, va_list args)
{
    vsnprintf(dst, (size_t)cap, fmt, args);
}

void thud_message(THud *hud, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsay(hud->message, sizeof(hud->message), fmt, args);
    va_end(args);
    hud->message_timer = 3.0f;
}

void thud_log(THud *hud, const char *fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsay(line, sizeof(line), fmt, args);
    va_end(args);

    if (hud->console_lines < (int)T_ARRAY_COUNT(hud->console_log))
    {
        int idx = hud->console_lines++;
        snprintf(hud->console_log[idx], sizeof(hud->console_log[idx]), "%s", line);
    }
    else
    {
        // Сдвигаем: старые строки уходят
        for (int i = 1; i < (int)T_ARRAY_COUNT(hud->console_log); i++)
        {
            memcpy(hud->console_log[i - 1], hud->console_log[i], sizeof(hud->console_log[i]));
        }
        snprintf(hud->console_log[hud->console_lines - 1], sizeof(hud->console_log[0]), "%s", line);
    }
}

void thud_update(THud *hud, float dt)
{
    if (hud->message_timer > 0.0f)
    {
        hud->message_timer -= dt;
        if (hud->message_timer < 0.0f) hud->message_timer = 0.0f;
    }
}

// Рисует текст с "тенью" в один пиксель: так читается на любом фоне
void draw_text_shadow(Font font, const char *text, Vector2 pos, float size, Color color)
{
    DrawTextEx(font, text, (Vector2){ pos.x + 1.0f, pos.y + 1.0f }, size, 1.0f, (Color){ 0, 0, 0, 160 });
    DrawTextEx(font, text, pos, size, 1.0f, color);
}

void thud_draw(THud *hud, const char *stats_text, bool paused)
{
    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    //  Весь HUD — окна «мрачной 95-й» из t_ui: фаска, полоса заголовка,
    //  утопленное поле под текст. Раньше это были плоские чёрные плашки,
    //  и они не читались как интерфейс рядом с сумкой, которая уже была
    //  сделана окном. Теперь один стиль на всё.
    const float title_h = 22.0f;
    const float body_pad = 8.0f;    // отступ тела от фаски окна
    const float text_pad = 6.0f;    // отступ текста внутри утопленного поля

    // --- Статистика слева сверху ---------------------------------------------
    if (hud->show_stats && stats_text)
    {
        const float size = 18.0f;
        const float line_h = 21.0f;

        int lines = 1;
        for (const char *p = stats_text; *p; p++) if (*p == '\n') lines++;

        float box_w = 0.0f;
        {
            // Ширина по самой длинной строке
            char tmp[512];
            int n = 0;
            for (const char *p = stats_text; ; p++)
            {
                if (*p == '\n' || *p == '\0')
                {
                    tmp[n] = '\0';
                    Vector2 m = MeasureTextEx(hud->font_small, tmp, size, 1.0f);
                    if (m.x > box_w) box_w = m.x;
                    n = 0;
                    if (*p == '\0') break;
                }
                else if (n < (int)sizeof(tmp) - 1)
                {
                    tmp[n++] = *p;
                }
            }
        }

        Rectangle frame = {
            8.0f, 8.0f,
            box_w + text_pad*2.0f + body_pad*2.0f,
            title_h + body_pad*2.0f + text_pad*2.0f + lines*line_h
        };

        TUiWindow win = tui_window(frame, "СОСТОЯНИЕ", false);
        tui_sunken(win.body);

        char line[512];
        int n = 0;
        float y = win.body.y + text_pad;
        for (const char *p = stats_text; ; p++)
        {
            if (*p == '\n' || *p == '\0')
            {
                line[n] = '\0';
                if (n > 0) draw_text_shadow(hud->font_small, line,
                                            (Vector2){ win.body.x + text_pad, y },
                                            size, HUD_TEXT);
                n = 0;
                y += line_h;
                if (*p == '\0') break;
            }
            else if (n < (int)sizeof(line) - 1)
            {
                line[n++] = *p;
            }
        }
    }

    // --- Подсказка по управлению ---------------------------------------------
    if (hud->show_help)
    {
        // ВАЖНО: lines в точности равно числу строк в массиве ниже.
        // Раньше стояло 12 при десяти строках, и рисовались три пустые —
        // заметно только глазами, поэтому теперь считаем из массива.
        const char *help[] = {
            "WASD  — идти",
            "Shift — бежать",
            "мышь  — осмотреться",
            "E     — взять / сорвать / открыть / поговорить",
            "        у торговца полки — из разговора, а не клавишей",
            "I     — сумка (ПКМ по вещи — меню)",
            "Tab   — сумка (то же, что I)",
            "F1    — эта справка",
            "F2    — свободная камера (полёт)",
            "F3    — снять паузу",
            "F4    — статистика\n"
            "F6/F7 — следующий / прошлый день (отладка)",
            "F5    — сохранить позицию",
            "F10   — что я сейчас вижу (отладка глазами)",
            "F12   — снимок экрана в shots/",
            "+ / - — ускорить время (x1 / x2 / x4)",
            "F11   — полный экран",
            "Esc   — пауза (F3 — продолжить)",
        };

        const int lines = (int)(sizeof(help)/sizeof(help[0]));
        const float line_h = 24.0f;
        const float w = 620.0f;
        const float h = title_h + body_pad*2.0f + text_pad*2.0f + lines*line_h;

        float x = (sw - w)*0.5f;
        float y = sh - h - 30.0f;
        if (y < 8.0f) y = 8.0f;

        TUiWindow win = tui_window((Rectangle){ x, y, w, h }, "УПРАВЛЕНИЕ", false);
        tui_sunken(win.body);

        for (int i = 0; i < lines; i++)
        {
            draw_text_shadow(hud->font_small, help[i],
                             (Vector2){ win.body.x + text_pad,
                                        win.body.y + text_pad + i*line_h },
                             18.0f, HUD_TEXT);
        }
    }

    // --- Пауза ----------------------------------------------------------------
    if (paused)
    {
        const float w = 320.0f;
        const float h = title_h + body_pad*2.0f + 70.0f;

        Rectangle frame = { (sw - w)*0.5f, sh*0.40f, w, h };
        TUiWindow win = tui_window(frame, "ПАУЗА", false);
        tui_sunken(win.body);

        tui_text_center("игра остановлена",
                        (Rectangle){ win.body.x, win.body.y + 8.0f,
                                     win.body.width, 24.0f },
                        16.0f, HUD_TEXT);

        tui_text_center("F3 — продолжить",
                        (Rectangle){ win.body.x, win.body.y + 38.0f,
                                     win.body.width, 24.0f },
                        16.0f, HUD_ACCENT);
    }

    // --- Всплывающее сообщение -------------------------------------------------
    if (hud->message_timer > 0.0f && hud->message[0])
    {
        float alpha = hud->message_timer > 2.0f ? 1.0f : hud->message_timer*0.5f;

        Vector2 m = MeasureTextEx(hud->font_small, hud->message, 18.0f, 1.0f);
        float x = (sw - m.x)*0.5f;
        float y = sh - 80.0f;

        Rectangle box = { x - 14.0f, y - 8.0f, m.x + 28.0f, 34.0f };
        tui_raised(box);

        //  Затухание: 95-я не умеет полупрозрачных фасок, поэтому гасим
        //  окно тёмной вуалью ДО текста — он гаснет отдельно и остаётся
        //  читаемым до конца.
        if (alpha < 1.0f)
        {
            DrawRectangleRec(box, (Color){ 0, 0, 0,
                              (unsigned char)((1.0f - alpha)*255.0f) });
        }

        draw_text_shadow(hud->font_small, hud->message,
                         (Vector2){ x, y }, 18.0f, Fade(HUD_ACCENT, alpha));
    }

    // --- Консоль ---------------------------------------------------------------
    if (hud->console_open)
    {
        const float line_h = 26.0f;
        const float h = title_h + body_pad*2.0f + text_pad*2.0f + 10.0f*line_h;
        float y = sh - h;

        TUiWindow win = tui_window((Rectangle){ 0.0f, y, (float)sw, h },
                                   "КОНСОЛЬ", false);
        tui_sunken(win.body);

        for (int i = 0; i < hud->console_lines; i++)
        {
            draw_text_shadow(hud->font_small, hud->console_log[i],
                             (Vector2){ win.body.x + text_pad,
                                        win.body.y + text_pad + i*line_h },
                             18.0f, HUD_TEXT);
        }
    }
}

// Подсказка действия: одна строка внизу по центру, с тёмной подложкой.
// Нужна, чтобы игрок понимал, что можно сделать с объектом, не читая мануал.
void thud_draw_bag_panel(const char **lines, int count)
{
    if (!lines || count <= 0) return;

    Font font = (g_prompt_font.texture.id > 0) ? g_prompt_font : GetFontDefault();

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    float w = 0.0f;
    for (int i = 0; i < count; i++)
    {
        Vector2 m = MeasureTextEx(font, lines[i], 18.0f, 1.0f);
        if (m.x > w) w = m.x;
    }

    const float line_h = 22.0f;
    const float text_pad = 6.0f;
    const float box_w = w + text_pad*2.0f + 8.0f;
    const float box_h = 22.0f + 8.0f + text_pad*2.0f + count*line_h;
    float x = (float)sw - box_w - 18.0f;
    float y = 18.0f;

    if (y + box_h > (float)sh*0.6f) return;   // не лезем на половину экрана

    //  Та же «мрачная 95-я», что у сумки: панель — окно с заголовком,
    //  строки лежат в утопленном поле. Раньше это была плоская плашка
    //  с надписью «сумка», и рядом с настоящим окном сумки она выглядела
    //  как обрывок другого интерфейса.
    TUiWindow win = tui_window((Rectangle){ x, y, box_w, box_h }, "СУМКА", false);
    tui_sunken(win.body);

    for (int i = 0; i < count; i++)
    {
        draw_text_shadow(font, lines[i],
                         (Vector2){ win.body.x + text_pad,
                                    win.body.y + text_pad + (float)i*line_h },
                         18.0f, (Color){ 226, 214, 186, 255 });
    }
}

void thud_draw_action_prompt(const char *text)
{
    if (!text || !text[0]) return;

    // Шрифт с кириллицей: запоминаем его при инициализации HUD, чтобы
    // подсказку можно было рисовать из любого модуля.
    Font font = (g_prompt_font.texture.id > 0) ? g_prompt_font : GetFontDefault();

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    Vector2 m = MeasureTextEx(font, text, 20.0f, 1.0f);
    float x = (sw - m.x)*0.5f;
    float y = sh*0.5f + 46.0f;

    DrawRectangle((int)(x - 14), (int)(y - 7), (int)(m.x + 28), 32, (Color){ 14, 13, 16, 190 });
    DrawRectangleLines((int)(x - 14), (int)(y - 7), (int)(m.x + 28), 32, (Color){ 120, 110, 84, 220 });
    draw_text_shadow(font, text, (Vector2){ x, y }, 20.0f, (Color){ 240, 228, 196, 255 });
}


// -----------------------------------------------------------------------------
//  2D-рамка и подписи (Deus Ex style)
// -----------------------------------------------------------------------------
//  В Deus Ex (2000) при наведении на предмет появлялась не 3D-обводка, а
//  плоская рамка из четырёх уголков прямо на экране, а под ней — название.
//  Это дешевле (нет лишней геометрии в мире) и читается лучше: подпись
//  всегда горизонтальна и не искажена перспективой.
// -----------------------------------------------------------------------------
//  Иконки предметов
// -----------------------------------------------------------------------------
//  Каждому предмету — свой тайл атласа. Раньше на всё был один тайл травы,
//  поэтому и бинт, и хлеб, и железо выглядели одинаковым пучком.
//
//  Раньше картинка выбиралась одной функцией по имени, но список предметов
//  живёт в таблице t_inventory.c, а тащить таблицу в HUD не хочется (HUD
//  рисует, а не знает про мир). Поэтому здесь — простая ТАБЛИЦА СООТВЕТСТВИЯ
//  «имя файла → тайл», которую заполняет main.c при загрузке
//  (thud_set_item_sprite). Нет записи — берём общий тайл травы.
#define THUD_ITEM_MAX 32

typedef struct THudItemIcon {
    char name[32];
    int  segment;
} THudItemIcon;

static THudItemIcon g_icons[THUD_ITEM_MAX];
static int      g_icon_count;

static Texture2D g_item_atlas;
static int g_item_herb_seg = -1;
static int g_item_coin_seg = -1;

void thud_reset_item_sprites(void)
{
    g_icon_count = 0;
    g_item_herb_seg = -1;
    g_item_coin_seg = -1;
}

void thud_set_item_atlas(Texture2D atlas)
{
    g_item_atlas = atlas;
}

void thud_set_item_fallback(int herb_segment, int coin_segment)
{
    g_item_herb_seg = herb_segment;
    g_item_coin_seg = coin_segment;
}

void thud_set_item_sprite(const char *item_name, int segment)
{
    if (!item_name || !item_name[0] || segment < 0) return;

    // Уже есть — просто обновляем тайл
    for (int i = 0; i < g_icon_count; i++)
    {
        if (!strcmp(g_icons[i].name, item_name))
        {
            g_icons[i].segment = segment;
            return;
        }
    }

    if (g_icon_count >= THUD_ITEM_MAX) return;

    snprintf(g_icons[g_icon_count].name, sizeof(g_icons[0].name), "%s", item_name);
    g_icons[g_icon_count].segment = segment;
    g_icon_count++;
}

Texture2D thud_item_atlas(void) { return g_item_atlas; }

int thud_item_segment(const char *item_name)
{
    if (g_item_atlas.id <= 0) return -1;
    if (!item_name || !item_name[0]) return -1;

    // Своя иконка предмета
    for (int i = 0; i < g_icon_count; i++)
        if (!strcmp(g_icons[i].name, item_name)) return g_icons[i].segment;

    // Деньги
    if (strstr(item_name, "монет") || strstr(item_name, "деньг"))
        return g_item_coin_seg;

    // Всё остальное — общий тайл травы (лучше, чем ничего)
    return g_item_herb_seg;
}

Rectangle thud_atlas_tile(Texture2D atlas, int segment)
{
    Rectangle r = { 0, 0, 0, 0 };
    if (atlas.id <= 0 || segment < 0) return r;

    // Тайл 100 из текстуры 512 — не пятая часть (512/5 = 102.4). Считаем
    // через реальные числа из t_textures.h, иначе спрайт «съезжает» на
    // соседний тайл и показывает обрезки — эту ошибку уже проходили.
    int tile = TSPRITE_TILE;
    if (tile > atlas.width/TSPRITE_COLS) tile = atlas.width/TSPRITE_COLS;

    int col = segment % TSPRITE_COLS;
    int row = segment / TSPRITE_COLS;

    r.x = (float)(col*tile);
    r.y = (float)(row*tile);
    r.width  = (float)tile;
    r.height = (float)tile;

    return r;
}

// Четыре уголка одним местом: и подложка, и контур рисуются этой функцией.
//
//  Плечи задаются ПООТДЕЛЬНОСТИ (TL, TR, BL, BR): при захвате цели уголки
//  защёлкиваются по очереди, и общая длина плеча не дала бы этого показать.
//  Обычная рамка — четыре одинаковых числа через обёртку ниже.
static void draw_brackets_arms(float x, float y, float w, float h,
                               float a0, float a1, float a2, float a3,
                               float t, Color c)
{
    DrawRectangle((int)roundf(x),           (int)roundf(y),           (int)a0, (int)t, c);
    DrawRectangle((int)roundf(x),           (int)roundf(y),           (int)t,  (int)a0, c);

    DrawRectangle((int)roundf(x+w-a1),      (int)roundf(y),           (int)a1, (int)t, c);
    DrawRectangle((int)roundf(x+w-t),       (int)roundf(y),           (int)t,  (int)a1, c);

    DrawRectangle((int)roundf(x),           (int)roundf(y+h-t),       (int)a2, (int)t, c);
    DrawRectangle((int)roundf(x),           (int)roundf(y+h-a2),      (int)t,  (int)a2, c);

    DrawRectangle((int)roundf(x+w-a3),      (int)roundf(y+h-t),       (int)a3, (int)t, c);
    DrawRectangle((int)roundf(x+w-t),       (int)roundf(y+h-a3),      (int)t,  (int)a3, c);
}

static void draw_brackets(float x, float y, float w, float h, float arm, float t, Color c)
{
    draw_brackets_arms(x, y, w, h, arm, arm, arm, arm, t, c);
}

void thud_draw_corner_frame(Rectangle r, Color color, float thick, float arm)
{
    if (r.width < 4.0f || r.height < 4.0f) return;

    //  Координаты ОКРУГЛЯЮТСЯ, а не усекаются: при съезде рамки на доли
    //  пикселя усечение «прилипало» к целому и контур дрожал на повороте
    //  камеры. Округление делит разницу поровну между кадрами.
    float t = fmaxf(1.0f, roundf(thick));
    float x = roundf(r.x), y = roundf(r.y);
    float w = roundf(r.width), h = roundf(r.height);

    // Уголок не длиннее половины стороны: на мелкой рамке (трава вдали)
    // иначе два соседних уголка наезжают друг на друга в «крестик».
    float maxarm = fminf(w, h)*0.5f;
    if (arm > maxarm) arm = maxarm;
    arm = roundf(arm);
    if (arm < t + 1.0f) arm = t + 1.0f;

    // Тёмная подложка на 1 px шире: на пёстром фоне (трава, кирпич) светлый
    // контур без неё терялся.
    Color dark = { 0, 0, 0, (unsigned char)(color.a*0.45f) };
    draw_brackets(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, arm + 2.0f, t + 2.0f, dark);

    draw_brackets(x, y, w, h, arm, t, color);
}

//  То же, но каждое плечо своей длины. Нужно захвату цели: уголки
//  защёлкиваются по очереди, и рамка «собирается» на глазах, а не
//  появляется целиком. Порядок — TL, TR, BL, BR: его же отдаёт
//  tframe_lock_arm, чтобы рисование и расчёт не разошлись.
void thud_draw_corner_frame_arms(Rectangle r, Color color, float thick,
                                 const float arms[4])
{
    if (!arms) return;
    if (r.width < 4.0f || r.height < 4.0f) return;

    float t = fmaxf(1.0f, roundf(thick));
    float x = roundf(r.x), y = roundf(r.y);
    float w = roundf(r.width), h = roundf(r.height);

    //  Каждое плечо ограничивается отдельно: на мелкой рамке (трава вдали)
    //  длинное плечо иначе наезжает на соседний уголок и получается крест.
    float maxarm = fminf(w, h)*0.5f;
    float a[4];

    for (int i = 0; i < 4; i++)
    {
        a[i] = roundf(arms[i]);
        if (a[i] > maxarm) a[i] = maxarm;
        if (a[i] < t + 1.0f) a[i] = t + 1.0f;
    }

    //  Подложка — те же плечи на 1 px шире: на пёстром фоне светлый
    //  контур без неё терялся (та же причина, что и у обычной рамки).
    Color dark = { 0, 0, 0, (unsigned char)(color.a*0.45f) };

    draw_brackets_arms(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f,
                       a[0] + 2.0f, a[1] + 2.0f, a[2] + 2.0f, a[3] + 2.0f,
                       t + 2.0f, dark);

    draw_brackets_arms(x, y, w, h, a[0], a[1], a[2], a[3], t, color);
}

//  Четыре уголка с «хвостом» внутрь вдоль стороны: форма из Deus Ex 2000.
//  Хвост продолжает плечо уголка вглубь рамки и сужается к концу — так
//  контур читается как «приборная вилка», а не как четыре отдельных L.
//
//  Почему НЕ трогаем draw_brackets: тот уже проверен и используется для
//  подложки и для старой формы. Здесь отдельная функция: если хвост окажется
//  лишним — её вызов убирается в одном месте, старая рамка остаётся целой.
void thud_draw_corner_frame_tailed(Rectangle r, Color color, float thick,
                                   float arm, float tail)
{
    if (r.width < 4.0f || r.height < 4.0f) return;

    //  Ноль хвоста = старая форма. Так проще: не надо держать два пути
    //  в t_frame.c, и обратная совместимость не ломается.
    if (tail <= 0.5f)
    {
        thud_draw_corner_frame(r, color, thick, arm);
        return;
    }

    float t = fmaxf(1.0f, roundf(thick));
    float x = roundf(r.x), y = roundf(r.y);
    float w = roundf(r.width), h = roundf(r.height);

    float maxarm = fminf(w, h)*0.5f;
    if (arm > maxarm) arm = maxarm;
    arm = roundf(arm);
    if (arm < t + 1.0f) arm = t + 1.0f;

    //  Хвост не может выйти за половину стороны: иначе на маленькой рамке
    //  (трава вдали) хвосты встретятся в середине и получат крест.
    if (tail > maxarm - arm) tail = maxarm - arm;
    if (tail < 0.0f) tail = 0.0f;
    tail = roundf(tail);

    //  Длина хвоста — одна на всю функцию. Раньше она объявлялась внутри
    //  блока «подложка», и второй блок (основная форма) её не видел:
    //  компилятор справедливо ругался «tl не описан».
    float tl = tail;

    //  Сначала старая форма целиком — она даёт «L» и подложку.
    Color dark = { 0, 0, 0, (unsigned char)(color.a*0.45f) };

    //  Подложка с хвостом: рисуем «L» + хвост на 1 px шире и на 2 px дальше.
    //  Без этого на пёстром фоне (трава, кирпич) светлый хвост терялся бы
    //  ровно так же, как терялся старый контур без подложки.
    draw_brackets(x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f, arm + 2.0f, t + 2.0f, dark);

    //  Хвост-подложка: четыре тонких прямоугольника, по одному на угол.
    //  Сужаем к концу: рисуем двумя прямоугольниками разной длины, чтобы
    //  получилось «сходит на нет» без лишней геометрии.
    {
        float tt = t + 2.0f;
        float tx = x - 1.0f, ty = y - 1.0f, tw = w + 2.0f, th = h + 2.0f;
        float ta = arm + 2.0f;

        // верх-лево: вдоль верха и вдоль левой стороны
        DrawRectangle((int)roundf(tx + ta),         (int)roundf(ty),         (int)roundf(tl), (int)roundf(tt), dark);
        DrawRectangle((int)roundf(tx),              (int)roundf(ty + ta),    (int)roundf(tt), (int)roundf(tl), dark);

        // верх-право
        DrawRectangle((int)roundf(tx + tw - ta - tl),(int)roundf(ty),        (int)roundf(tl), (int)roundf(tt), dark);
        DrawRectangle((int)roundf(tx + tw - tt),    (int)roundf(ty + ta),    (int)roundf(tt), (int)roundf(tl), dark);

        // низ-лево
        DrawRectangle((int)roundf(tx + ta),         (int)roundf(ty + th - tt),(int)roundf(tl), (int)roundf(tt), dark);
        DrawRectangle((int)roundf(tx),              (int)roundf(ty + th - ta - tl),(int)roundf(tt), (int)roundf(tl), dark);

        // низ-право
        DrawRectangle((int)roundf(tx + tw - ta - tl),(int)roundf(ty + th - tt),(int)roundf(tl), (int)roundf(tt), dark);
        DrawRectangle((int)roundf(tx + tw - tt),    (int)roundf(ty + th - ta - tl),(int)roundf(tt), (int)roundf(tl), dark);
    }

    //  Теперь основная форма: «L» + хвост основным цветом.
    draw_brackets(x, y, w, h, arm, t, color);

    //  Хвост: от конца плеча внутрь вдоль стороны. Вторая половина хвоста
    //  короче — «сужается к концу», и на глаз это читается как «плавно
    //  сходит на нет», хотя геометрически это два прямоугольника.
    {
        float half = tl*0.5f;
        float rest = tl - half;

        // верх-лево
        DrawRectangle((int)roundf(x + arm),         (int)roundf(y),         (int)roundf(half), (int)t, color);
        DrawRectangle((int)roundf(x + arm + half),  (int)roundf(y),         (int)roundf(rest), (int)t, (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        DrawRectangle((int)roundf(x),               (int)roundf(y + arm),   (int)t, (int)roundf(half), color);
        DrawRectangle((int)roundf(x),               (int)roundf(y + arm + half), (int)t, (int)roundf(rest), (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        // верх-право
        DrawRectangle((int)roundf(x + w - arm - half),(int)roundf(y),       (int)roundf(half), (int)t, color);
        DrawRectangle((int)roundf(x + w - arm - tl),  (int)roundf(y),       (int)roundf(rest), (int)t, (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        DrawRectangle((int)roundf(x + w - t),       (int)roundf(y + arm),   (int)t, (int)roundf(half), color);
        DrawRectangle((int)roundf(x + w - t),       (int)roundf(y + arm + half), (int)t, (int)roundf(rest), (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        // низ-лево
        DrawRectangle((int)roundf(x + arm),         (int)roundf(y + h - t),(int)roundf(half), (int)t, color);
        DrawRectangle((int)roundf(x + arm + half),  (int)roundf(y + h - t),(int)roundf(rest), (int)t, (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        DrawRectangle((int)roundf(x),               (int)roundf(y + h - arm - half),(int)t, (int)roundf(half), color);
        DrawRectangle((int)roundf(x),               (int)roundf(y + h - arm - tl),  (int)t, (int)roundf(rest), (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        // низ-право
        DrawRectangle((int)roundf(x + w - arm - half),(int)roundf(y + h - t),(int)roundf(half), (int)t, color);
        DrawRectangle((int)roundf(x + w - arm - tl),  (int)roundf(y + h - t),(int)roundf(rest), (int)t, (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });

        DrawRectangle((int)roundf(x + w - t),       (int)roundf(y + h - arm - half),(int)t, (int)roundf(half), color);
        DrawRectangle((int)roundf(x + w - t),       (int)roundf(y + h - arm - tl),  (int)t, (int)roundf(rest), (Color){ color.r, color.g, color.b, (unsigned char)(color.a*0.65f) });
    }
}

// Зарядка действия под рамкой.
//
//  Три сигнала сразу, потому что одним цветом «набирается» не читается:
//   1) ПОЛОСКА под нижней гранью — заполняется слева направо, видно точно;
//   2) УГОЛКИ чуть растут — рамка «напрягается»;
//   3) цвет уходит в тёплый — к концу заряда рамка почти янтарная.
//
//  Полоска живёт ВНУТРИ рамки, а не под ней: подпись стоит снаружи, и
//  лишняя линия под рамкой начала бы с ней драться за место.
void thud_draw_hold_progress(Rectangle r, float progress, Color color, float ui)
{
    if (progress <= 0.001f) return;

    if (progress > 1.0f) progress = 1.0f;

    float pad = 5.0f*ui;
    float h   = 3.0f*ui;

    float x = r.x + pad;
    float w = r.width - pad*2.0f;

    if (w < 4.0f) return;

    float y = r.y + r.height - h - pad*0.6f;

    // Тёмная дорожка: без неё на светлом полу полоска «плывёт».
    DrawRectangle((int)roundf(x), (int)roundf(y), (int)roundf(w), (int)roundf(h),
                  (Color){ 0, 0, 0, (unsigned char)(color.a*0.35f) });

    // Заливка. К концу она светлее: «вот-вот сработает».
    unsigned char a = (unsigned char)(color.a*(0.55f + 0.45f*progress));

    Color fill = {
        (unsigned char)(color.r + (255 - color.r)*progress*0.65f),
        (unsigned char)(color.g + (196 - color.g)*progress*0.65f),
        (unsigned char)(color.b + (92  - color.b)*progress*0.65f),
        a
    };

    float fw = w*progress;
    if (fw >= 1.0f)
        DrawRectangle((int)roundf(x), (int)roundf(y), (int)roundf(fw), (int)roundf(h), fill);

    // «Голова» заливки — короткий яркий штрих. Глаз ловит движение даже
    // боковым зрением, а без него полоска читается как статичная.
    if (progress > 0.02f && progress < 0.999f)
    {
        float hx = x + fw - 1.5f*ui;
        DrawRectangle((int)roundf(hx), (int)roundf(y - ui),
                      (int)roundf(1.5f*ui), (int)roundf(h + 2.0f*ui),
                      (Color){ 255, 232, 170, a });
    }
}

// -----------------------------------------------------------------------------
//  Диегетическая панель у рамки
// -----------------------------------------------------------------------------
//  Всё, что здесь есть, подчинено одной идее: это НЕ окно интерфейса, а
//  показание прибора. Отсюда три ограничения, которые видно на экране:
//
//   1) у панели нет заголовка, нет тени-«облачка» и нет скруглений —
//      только тонкая кромка и подложка, чтобы текст читался на любом фоне;
//   2) выноска не «приклеена» к панели, а БЕЖИТ по ней: короткие штрихи,
//      смещение которых зависит от phase. Живая линия читается как сигнал,
//      неподвижная — как декоративная рамка;
//   3) у края экрана панель прижимается, а не обрезается: показание,
//      которого не видно, прибор не выдаёт.
//
//  Панель не считает ничего сама: где встать — thud_panel_rect, что написать
//  — t_interact. Здесь только кисть.
void thud_panel_rect(Rectangle frame, int lines, float row_h, float wide,
                     TTargetPanel *out)
{
    if (!out) return;

    if (lines < 1) lines = 1;
    if (row_h < 1.0f) row_h = 15.0f;

    const float pad_x = 9.0f;
    const float pad_y = 6.0f;
    const float gap   = 12.0f;      // зазор до рамки: панель не липнет к контуру

    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();

    float h = (float)lines*row_h + pad_y*2.0f;
    float w = wide + pad_x*2.0f;

    if (w < 96.0f) w = 96.0f;
    if (w > sw*0.42f) w = sw*0.42f;      // панель никогда не занимает пол-экрана

    //  Приоритет стороны: справа, слева, над. Справа — потому что рамка обычно
    //  по центру, а читаем мы слева направо: панель справа не закрывает
    //  объект, на который смотрим.
    float x_right = frame.x + frame.width + gap;
    float x_left  = frame.x - gap - w;

    bool side_right = true;
    float x;

    if (x_right + w <= sw - 10.0f)
    {
        x = x_right;
    }
    else if (x_left >= 10.0f)
    {
        x = x_left;
        side_right = false;
    }
    else
    {
        //  Оба бока заняты (объект занимает почти весь экран — стоим
        //  вплотную). Ставим над рамкой по центру: это последнее место,
        //  которое остаётся, и там она хотя бы читается.
        x = frame.x + frame.width*0.5f - w*0.5f;
        side_right = true;
    }

    //  Вертикаль: панель выравнивается по ВЕРХУ рамки, а не по центру. Так
    //  она не съезжает вниз, когда объект высокий (шкаф), и не уезжает за
    //  верхний край у низкого (сундук на полу).
    float y = frame.y - (lines - 1)*row_h*0.35f;

    if (y + h > sh - 10.0f) y = sh - 10.0f - h;
    if (y < 10.0f) y = 10.0f;
    if (x < 10.0f) x = 10.0f;
    if (x + w > sw - 10.0f) x = sw - 10.0f - w;

    out->box = (Rectangle){ x, y, w, h };
    out->lines = lines;
    out->side_right = side_right;

    //  Точка примыкания выноски: та сторона панели, что смотрит на рамку,
    //  и середина по высоте.
    out->anchor_x = side_right ? x : (x + w);
    out->anchor_y = y + h*0.5f;
    out->leader   = (Rectangle){ frame.x, frame.y, frame.width, frame.height };
}

void thud_draw_target_panel(const TTargetPanel *p, const TPanelLine *lines,
                            float alpha, float flow, float glitch)
{
    if (!p || !lines || alpha <= 0.01f) return;

    Font font = thud_font();

    float a = alpha > 1.0f ? 1.0f : alpha;
    if (a < 0.0f) a = 0.0f;

    //  ЦВЕТ ПОКАЗАНИЯ ВЕДЁТ ПАНЕЛЬ, а не наоборот. Отказ — это не «красная
    //  строка в списке», а состояние прибора: кромка, выноска и бегущая
    //  полоска уходят в красное вместе. Иначе глаз читает «панель работает,
    //  просто одна строка сердитая».
    //
    //  Смотрим ровно на последнюю строку: её собирает t_interact, и она
    //  единственная окрашивается в цвет отказа.
    bool deny = false;

    {
        for (int i = 0; i < p->lines; i++)
        {
            const Color *lc = &lines[i].color;
            if (lc->r > 150 && lc->g < 110 && lc->b < 90) { deny = true; break; }
        }
    }

    //  Сбой прибора: на 0.08 с панель съезжает на пару пикселей и теряет
    //  часть альфы. Дрожь детерминированная (от phase, а не от rand) — иначе
    //  тест не может её предсказать, а кадр нельзя повторить.
    float jitter = 0.0f;
    float ga = 1.0f;

    if (glitch > 0.0f)
    {
        float g = glitch/0.08f;
        if (g > 1.0f) g = 1.0f;

        jitter = (flow > 0.5f ? 2.0f : -2.0f)*g;
        ga = 1.0f - 0.28f*g;
        a *= ga;
    }

    Rectangle box = p->box;
    box.x += jitter;

    const Color edge = deny ? (Color){ 176,  96,  76, (unsigned char)(165.0f*a) }
                            : (Color){ 150, 156, 138, (unsigned char)(150.0f*a) };
    const Color bg   = {  10,  12,  11, (unsigned char)(176.0f*a) };
    const Color wipe = deny ? (Color){ 198, 110,  84, (unsigned char)( 80.0f*a) }
                            : (Color){ 176, 198, 150, (unsigned char)( 70.0f*a) };

    DrawRectangle((int)box.x, (int)box.y, (int)box.width, (int)box.height, bg);

    //  Верхняя кромка «прорисовывается» слева направо при появлении: пока
    //  alpha мала, кромка короче. Это дешёвый способ сделать появление
    //  читаемым, не двигая саму панель (двигающаяся панель — это уже
    //  «выезжающее окно», а не показание).
    float edge_len = box.width*(0.25f + 0.75f*a);
    DrawRectangle((int)box.x, (int)box.y, (int)edge_len, 1, edge);
    DrawRectangle((int)box.x, (int)(box.y + box.height - 1), (int)box.width, 1,
                  (Color){ edge.r, edge.g, edge.b, (unsigned char)(edge.a*0.45f) });
    DrawRectangle((int)box.x, (int)box.y, 1, (int)box.height,
                  (Color){ edge.r, edge.g, edge.b, (unsigned char)(edge.a*0.45f) });

    //  Бегущая полоска по нижней кромке: очень короткая и очень тусклая.
    //  Задача — показать «прибор работает», а не привлечь к себе взгляд.
    {
        float wmark = box.width*0.16f;
        float mx = box.x + (box.width + wmark)*(flow - wmark/box.width);
        if (mx < box.x) mx = box.x;

        DrawRectangle((int)mx, (int)(box.y + box.height - 1), (int)wmark, 1, wipe);
    }

    // ---- Выноска ------------------------------------------------------------
    //  От панели к рамке, пунктиром. Точка входа — середина стороны панели,
    //  выход — ближайшая точка контура рамки по горизонтали (по центру).
    {
        float x0 = p->anchor_x, y0 = p->anchor_y;
        float x1 = (x0 < box.x + box.width*0.5f)
                     ? p->leader.x                                  // панель слева
                     : (p->leader.x + p->leader.width);             // панель справа
        float y1 = p->leader.y + p->leader.height*0.5f;

        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = sqrtf(dx*dx + dy*dy);

        if (len > 2.0f)
        {
            const float dash = 4.0f;
            const float step = 8.0f;
            int segs = (int)(len/step);

            for (int i = 0; i < segs; i++)
            {
                //  Смещение бежит к рамке: +flow в фазе, поэтому «искры»
                //  ползут от строки к предмету — от данных к цели.
                float u = ((float)i/ (float)segs) + flow;
                u -= (float)(int)u;

                float t0 = u;
                float t1 = u + dash/len;
                if (t1 > 1.0f) t1 = 1.0f;

                //  Ближе к рамке — ярче: выноска «приходит» в цель.
                float near = u;
                unsigned char la = (unsigned char)(edge.a*(0.25f + 0.75f*near));

                DrawLineEx((Vector2){ x0 + dx*t0, y0 + dy*t0 },
                           (Vector2){ x0 + dx*t1, y0 + dy*t1 },
                           1.0f, (Color){ edge.r, edge.g, edge.b, la });
            }

            //  Уголок-«наконечник» у рамки: одна жирная точка, чтобы связь
            //  читалась даже когда панель далеко.
            DrawRectangle((int)x1 - 1, (int)y1 - 1, 2, 2, edge);
        }
    }

    // ---- Строки -------------------------------------------------------------
    {
        const float pad_x = 9.0f;
        const float pad_y = 6.0f;

        float row_h = (p->lines > 0) ? (box.height - pad_y*2.0f)/(float)p->lines
                                     : 15.0f;

        for (int i = 0; i < p->lines; i++)
        {
            const TPanelLine *ln = &lines[i];
            if (!ln->text[0]) continue;

            //  Первая строка крупнее: это название/заголовок показания.
            float size = (i == 0) ? 15.0f : 13.0f;
            if (row_h < size + 2.0f) size = row_h - 2.0f;
            if (size < 9.0f) size = 9.0f;

            Vector2 m = MeasureTextEx(font, ln->text, size, 1.0f);

            float tx = box.x + pad_x;

            //  Первую строку центрируем, остальные — по левому краю. Так
            //  заголовок читается как заголовок, а данные — как данные.
            if (i == 0 && m.x < box.width - pad_x*2.0f)
                tx = box.x + (box.width - m.x)*0.5f;

            float ty = box.y + pad_y + (float)i*row_h + (row_h - size)*0.5f;

            Color c = ln->color;
            c.a = (unsigned char)((float)c.a*a);

            draw_text_shadow(font, ln->text, (Vector2){ roundf(tx), roundf(ty) },
                             size, c);
        }
    }
}

void thud_draw_hidden_marker(Rectangle frame, float alpha, float flow)
{
    if (alpha <= 0.01f) return;

    float a = alpha > 1.0f ? 1.0f : alpha;

    //  Ромб, а не рамка: форму сигнала игрок отличает от «настоящей» цели
    //  быстрее, чем читает надпись. Размер мал намеренно — это не объект,
    //  а отметка «здесь что-то есть».
    float cx = frame.x + frame.width*0.5f;
    float cy = frame.y + frame.height*0.5f;
    float r  = 9.0f + 1.5f*sinf(flow*6.28318531f);

    Color c = { 150, 156, 138, (unsigned char)(190.0f*a) };

    Vector2 pts[4] = {
        { cx,     cy - r },
        { cx + r, cy     },
        { cx,     cy + r },
        { cx - r, cy     },
    };

    for (int i = 0; i < 4; i++)
    {
        Vector2 p0 = pts[i];
        Vector2 p1 = pts[(i + 1) % 4];

        //  Пунктир: сплошной ромб читается как «объект», пунктир — как
        //  «отметка на карте». Нам нужно второе.
        float dx = p1.x - p0.x, dy = p1.y - p0.y;
        float len = sqrtf(dx*dx + dy*dy);
        int segs = (int)(len/6.0f);

        for (int s = 0; s < segs; s++)
        {
            float t0 = (float)s/(float)segs;
            float t1 = t0 + 0.55f/(float)segs;
            if (t1 > 1.0f) t1 = 1.0f;

            DrawLineEx((Vector2){ p0.x + dx*t0, p0.y + dy*t0 },
                       (Vector2){ p0.x + dx*t1, p0.y + dy*t1 }, 1.0f, c);
        }
    }
}

// Вспомогательное: размеры всех строк подписи.
static void caption_metrics(const char *title, const char *action, const char *message,
                            float title_alpha, float action_alpha, float msg_alpha,
                            Rectangle frame,
                            bool *has_title, bool *has_action, bool *has_msg,
                            Vector2 *tm, Vector2 *am, Vector2 *mm,
                            float *wmax, float *h)
{
    Font font = thud_font();

    const float title_size = 19.0f;
    const float act_size   = 16.0f;
    const float msg_size   = 16.0f;

    *has_title  = title && title[0]  && title_alpha  > 0.02f;
    *has_action = action && action[0] && action_alpha > 0.02f;
    *has_msg    = message && message[0] && msg_alpha > 0.01f;

    *tm = (Vector2){ 0 };
    *am = (Vector2){ 0 };
    *mm = (Vector2){ 0 };

    *wmax = frame.width;

    if (*has_title)  { *tm = MeasureTextEx(font, title, title_size, 1.0f);  if (tm->x > *wmax) *wmax = tm->x; }
    if (*has_action) { *am = MeasureTextEx(font, action, act_size, 1.0f);   if (am->x > *wmax) *wmax = am->x; }
    if (*has_msg)    { *mm = MeasureTextEx(font, message, msg_size, 1.0f);  if (mm->x > *wmax) *wmax = mm->x; }

    *h = 4.0f;

    if (*has_title)  *h += title_size + 3.0f;
    if (*has_action) *h += act_size + 2.0f;
    if (*has_msg)    *h += msg_size + 4.0f;
}

void thud_object_caption_rect(Rectangle frame, const char *title,
                              const char *action, const char *message,
                              float title_alpha, float action_alpha,
                              float msg_alpha, Rectangle *out)
{
    if (!out) return;

    bool has_title, has_action, has_msg;
    Vector2 tm, am, mm;
    float wmax, h;

    caption_metrics(title, action, message, title_alpha, action_alpha, msg_alpha,
                    frame, &has_title, &has_action, &has_msg, &tm, &am, &mm, &wmax, &h);

    float pad = 6.0f;

    float screen_w = (float)GetScreenWidth();
    float screen_h = (float)GetScreenHeight();

    float x = frame.x + frame.width*0.5f - wmax*0.5f - pad;
    float bw = wmax + pad*2.0f;

    bool above = (frame.y - 6.0f - h) >= 4.0f;
    float y = above ? (frame.y - 6.0f - h) : (frame.y + frame.height + 6.0f);

    if (y + h > screen_h - 4.0f) y = screen_h - 4.0f - h;
    if (y < 4.0f) y = 4.0f;

    if (x < 8.0f) x = 8.0f;
    if (x + bw > screen_w - 8.0f) x = screen_w - 8.0f - bw;

    out->x = x;
    out->y = y;
    out->width  = bw;
    out->height = h;
}

float thud_draw_object_caption_at(Rectangle box, const char *title,
                                  const char *action, const char *message,
                                  float msg_alpha, float title_alpha,
                                  float action_alpha)
{
    Font font = thud_font();

    const float title_size = 19.0f;
    const float act_size   = 16.0f;
    const float msg_size   = 16.0f;

    bool has_title  = title && title[0]  && title_alpha  > 0.02f;
    bool has_action = action && action[0] && action_alpha > 0.02f;
    bool has_msg    = message && message[0] && msg_alpha > 0.01f;

    float pad = 6.0f;

    float x = box.x, y = box.y, bw = box.width;
    float wmax = bw - pad*2.0f;
    float h = box.height;

    Vector2 tm = { 0 }, am = { 0 }, mm = { 0 };

    if (has_title)  tm = MeasureTextEx(font, title, title_size, 1.0f);
    if (has_action) am = MeasureTextEx(font, action, act_size, 1.0f);
    if (has_msg)    mm = MeasureTextEx(font, message, msg_size, 1.0f);

    // Подложка проявляется вместе с названием (title_alpha), а не выскакивает
    // раньше текста: иначе на входе видна пустая плашка.
    float pa = title_alpha > 1.0f ? 1.0f : title_alpha;
    if (pa < 0.0f) pa = 0.0f;

    DrawRectangle((int)x, (int)y, (int)bw, (int)h, (Color){ 12, 11, 13, (unsigned char)(170.0f*pa) });
    DrawRectangle((int)x, (int)y, (int)bw, 1, (Color){ 120, 110, 84, (unsigned char)(200.0f*pa) });

    float ty = y + 2.0f;

    if (has_title)
    {
        unsigned char a = (unsigned char)(255.0f*(title_alpha > 1.0f ? 1.0f : title_alpha));

        draw_text_shadow(font, title, (Vector2){ x + pad + (wmax - tm.x)*0.5f, ty },
                         title_size, (Color){ 240, 228, 196, a });
        ty += title_size + 3.0f;

        DrawRectangle((int)(x + pad), (int)ty - 1, (int)(bw - pad*2), 1,
                      (Color){ 120, 110, 84, (unsigned char)(120*title_alpha) });
        ty += 2.0f;
    }

    if (has_action)
    {
        unsigned char a = (unsigned char)(235.0f*(action_alpha > 1.0f ? 1.0f : action_alpha));
        float ax = x + pad + (wmax - am.x)*0.5f;

        //  Янтарь — только на клавише: «[E] сорвать». Глагол приглушённый.
        //  Раньше вся строка была одного цвета, и глаз не находил, чем
        //  именно нажимать. Скобки печатаются вместе с клавишей, чтобы
        //  кавычки не разъехались при смене шрифта.
        const char *close = (action[0] == '[') ? strchr(action, ']') : NULL;

        if (close)
        {
            char key[16];
            int n = (int)(close - action) + 1;
            if (n > (int)sizeof(key) - 1) n = (int)sizeof(key) - 1;
            memcpy(key, action, (size_t)n);
            key[n] = '\0';

            Vector2 km = MeasureTextEx(font, key, act_size, 1.0f);

            draw_text_shadow(font, key, (Vector2){ ax, ty }, act_size,
                             (Color){ 255, 196, 92, a });
            draw_text_shadow(font, close + 1, (Vector2){ ax + km.x + 1.0f, ty }, act_size,
                             (Color){ 190, 186, 172, a });
        }
        else
        {
            draw_text_shadow(font, action, (Vector2){ ax, ty }, act_size,
                             (Color){ 176, 168, 140, a });
        }

        ty += act_size + 2.0f;
    }

    if (has_msg)
    {
        Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
        draw_text_shadow(font, message, (Vector2){ x + pad + (wmax - mm.x)*0.5f, ty },
                         msg_size, mc);
    }

    return h;
}

float thud_draw_object_caption(Rectangle frame, const char *title,
                               const char *action, const char *message,
                               float msg_alpha, float title_alpha, float action_alpha)
{
    Rectangle box;
    thud_object_caption_rect(frame, title, action, message,
                             title_alpha, action_alpha, msg_alpha, &box);

    return thud_draw_object_caption_at(box, title, action, message,
                                       msg_alpha, title_alpha, action_alpha);
}

void thud_draw_anchored_message(const char *text, Vector2 anchor, float alpha)
{
    if (!text || !text[0] || alpha <= 0.01f) return;

    Font font = thud_font();
    Vector2 m = MeasureTextEx(font, text, 17.0f, 1.0f);

    float x = anchor.x - m.x*0.5f;
    float y = anchor.y;

    DrawRectangle((int)(x - 10), (int)(y - 5), (int)(m.x + 20), 28, Fade(HUD_BG, alpha*0.85f));
    DrawRectangle((int)(x - 10), (int)(y - 5), (int)(m.x + 20), 1, Fade((Color){ 120, 110, 84, 255 }, alpha));
    draw_text_shadow(font, text, (Vector2){ x, y }, 17.0f, Fade(HUD_ACCENT, alpha));
}

void thud_draw_text(const char *text, Vector2 pos, float size, Color color)
{
    if (!text || !text[0]) return;
    draw_text_shadow(thud_font(), text, pos, size, color);
}

// -----------------------------------------------------------------------------
//  Пиктограммы из линий
// -----------------------------------------------------------------------------
//  Картинок в репозитории нет намеренно: рисуем значки геометрией, чтобы
//  их нельзя было «узнать» как чужие иконки.
void thud_draw_icon(THudIcon icon, Vector2 pos, float size, Color color)
{
    float s = size;
    int x = (int)pos.x, y = (int)pos.y;

    switch (icon)
    {
        case THUD_ICON_HEALTH:
        {
            // Сердце из двух кругов и треугольника — грубо, но читается
            DrawCircle(x + (int)(s*0.32f), y + (int)(s*0.32f), s*0.30f, color);
            DrawCircle(x + (int)(s*0.68f), y + (int)(s*0.32f), s*0.30f, color);
            DrawTriangle((Vector2){ pos.x + s*0.02f, pos.y + s*0.36f },
                         (Vector2){ pos.x + s*0.98f, pos.y + s*0.36f },
                         (Vector2){ pos.x + s*0.50f, pos.y + s*0.95f }, color);
            break;
        }

        case THUD_ICON_MONEY:
        {
            DrawCircleLines(x + (int)(s*0.5f), y + (int)(s*0.5f), s*0.42f, color);
            DrawRectangle(x + (int)(s*0.46f), y + (int)(s*0.22f), 2, (int)(s*0.56f), color);
            break;
        }

        case THUD_ICON_HERB:
        {
            // Стебель и два листа
            DrawRectangle(x + (int)(s*0.46f), y + (int)(s*0.15f), 2, (int)(s*0.7f), color);
            DrawTriangle((Vector2){ pos.x + s*0.46f, pos.y + s*0.30f },
                         (Vector2){ pos.x + s*0.05f, pos.y + s*0.45f },
                         (Vector2){ pos.x + s*0.46f, pos.y + s*0.60f }, color);
            DrawTriangle((Vector2){ pos.x + s*0.50f, pos.y + s*0.40f },
                         (Vector2){ pos.x + s*0.92f, pos.y + s*0.55f },
                         (Vector2){ pos.x + s*0.50f, pos.y + s*0.70f }, color);
            break;
        }

        default: break;
    }
}

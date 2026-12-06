// =============================================================================
//  t_hud.c
// =============================================================================
#include "t_hud.h"
#include "t_log.h"

#include <stdarg.h>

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

void thud_init(THud *hud)
{
    memset(hud, 0, sizeof(*hud));
    hud->show_stats = true;
    hud->show_help = false;
    hud->ready = load_fonts(hud);
}

void thud_shutdown(THud *hud)
{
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
static void draw_text_shadow(Font font, const char *text, Vector2 pos, float size, Color color)
{
    DrawTextEx(font, text, (Vector2){ pos.x + 1.0f, pos.y + 1.0f }, size, 1.0f, (Color){ 0, 0, 0, 160 });
    DrawTextEx(font, text, pos, size, 1.0f, color);
}

void thud_draw(THud *hud, const char *stats_text, bool paused)
{
    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    // --- Статистика слева сверху ---------------------------------------------
    if (hud->show_stats && stats_text)
    {
        const float size = 18.0f;
        const float line_h = 21.0f;
        const float pad = 10.0f;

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

        DrawRectangle(0, 0, (int)(box_w + pad*2.0f), (int)(lines*line_h + pad*1.4f), HUD_BG);

        char line[512];
        int n = 0;
        float y = pad*0.7f;
        for (const char *p = stats_text; ; p++)
        {
            if (*p == '\n' || *p == '\0')
            {
                line[n] = '\0';
                if (n > 0) draw_text_shadow(hud->font_small, line, (Vector2){ pad, y }, size, HUD_DIM);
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
        const int lines = 8;
        const int h = 24*lines + 28;
        const int w = 560;
        int x = (sw - w)/2;
        int y = sh - h - 40;

        DrawRectangle(x, y, w, h, HUD_BG);
        DrawRectangleLines(x, y, w, h, (Color){ 90, 84, 70, 160 });

        const char *help[] = {
            "WASD  — идти",
            "Shift — бежать",
            "мышь  — осмотреться",
            "F1    — эта справка",
            "F2    — свободная камера (полёт)",
            "F5    — сохранить позицию",
            "F11   — полный экран",
            "Esc   — выход",
        };

        for (int i = 0; i < lines; i++)
        {
            draw_text_shadow(hud->font_small, help[i], (Vector2){ (float)x + 16.0f, (float)y + 14.0f + i*24.0f }, 18.0f, HUD_TEXT);
        }
    }

    // --- Пауза ----------------------------------------------------------------
    if (paused)
    {
        const char *t = "ПАУЗА";
        Vector2 m = MeasureTextEx(hud->font_big, t, 34.0f, 2.0f);
        draw_text_shadow(hud->font_big, t, (Vector2){ (sw - m.x)*0.5f, sh*0.42f }, 34.0f, HUD_ACCENT);

        const char *t2 = "F3 — продолжить";
        Vector2 m2 = MeasureTextEx(hud->font_small, t2, 18.0f, 1.0f);
        draw_text_shadow(hud->font_small, t2, (Vector2){ (sw - m2.x)*0.5f, sh*0.42f + 44.0f }, 18.0f, HUD_DIM);
    }

    // --- Всплывающее сообщение -------------------------------------------------
    if (hud->message_timer > 0.0f && hud->message[0])
    {
        float alpha = hud->message_timer > 2.0f ? 1.0f : hud->message_timer*0.5f;
        Color c = Fade(HUD_ACCENT, alpha);

        Vector2 m = MeasureTextEx(hud->font_small, hud->message, 18.0f, 1.0f);
        float x = (sw - m.x)*0.5f;
        float y = sh - 72.0f;

        DrawRectangle((int)(x - 12), (int)(y - 8), (int)(m.x + 24), 34, Fade(HUD_BG, alpha));
        draw_text_shadow(hud->font_small, hud->message, (Vector2){ x, y }, 18.0f, c);
    }

    // --- Консоль ---------------------------------------------------------------
    if (hud->console_open)
    {
        const int h = 26*10 + 20;
        int y = sh - h;

        DrawRectangle(0, y, sw, h, (Color){ 8, 8, 10, 225 });
        DrawRectangle(0, y, sw, 2, (Color){ 90, 84, 70, 200 });

        for (int i = 0; i < hud->console_lines; i++)
        {
            draw_text_shadow(hud->font_small, hud->console_log[i],
                             (Vector2){ 12.0f, (float)y + 12.0f + i*26.0f }, 18.0f, HUD_TEXT);
        }
    }
}

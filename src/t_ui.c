// =============================================================================
//  t_ui.c — виджеты «мрачная 95-я»: фаски, заголовки, крестик
// =============================================================================
#include "t_ui.h"
#include "t_hud.h"
#include "t_log.h"

// -----------------------------------------------------------------------------
//  Палитра
// -----------------------------------------------------------------------------
//  Специально БЕЗ синевы: в 95-й окно было серым, а у нас мир тёмный и
//  болотный, поэтому серый уходит в зелено-коричневый. Иначе окно выглядит
//  как чужая программа, вклеенная в игру.
static const TUiTheme g_theme = {
    .face       = { 58, 55, 50, 246 },     // фон окна
    .face_dark  = { 40, 38, 34, 246 },     // тень грани
    .light      = { 104, 99, 88, 255 },    // светлая грань
    .dark       = { 30, 29, 25, 255 },     // тёмная грань
    .deepest    = { 14, 13, 12, 255 },     // контур
    .text       = { 214, 206, 186, 255 },
    .title      = { 74, 60, 40, 255 },     // полоса заголовка
    .title_text = { 232, 220, 190, 255 },
    .field      = { 26, 25, 23, 255 },     // утопленный слот
    .field_dark = { 18, 18, 16, 255 },
    .accent     = { 150, 122, 70, 255 },   // подсветка
    .tip        = { 206, 194, 150, 250 },  // подсказка: светлая, как в 95-й
    .tip_text   = { 38, 33, 22, 255 },     // на светлом — почти чёрный
};

const TUiTheme *tui_theme(void) { return &g_theme; }

// -----------------------------------------------------------------------------
//  Кисти
// -----------------------------------------------------------------------------
//  Как устроена фаска в 95-й: две линии снаружи (светлая сверху и слева,
//  тёмная снизу и справа) и две внутри наоборот. Четыре линии — и плоский
//  прямоугольник превращается в «железку».
void tui_raised(Rectangle r)
{
    const TUiTheme *t = &g_theme;

    DrawRectangleRec(r, t->face);

    int x = (int)r.x, y = (int)r.y;
    int w = (int)r.width, h = (int)r.height;
    if (w < 4 || h < 4) return;

    // Наружная светлая — верх и лево
    DrawRectangle(x, y, w, 1, t->light);
    DrawRectangle(x, y, 1, h, t->light);

    // Наружная тёмная — низ и право
    DrawRectangle(x, y + h - 1, w, 1, t->dark);
    DrawRectangle(x + w - 1, y, 1, h, t->dark);

    // Внутренняя светлая — вторая линия сверху и слева
    DrawRectangle(x + 1, y + 1, w - 2, 1, t->face);
    DrawRectangle(x + 1, y + 1, 1, h - 2, t->face);
}

void tui_sunken(Rectangle r)
{
    const TUiTheme *t = &g_theme;

    DrawRectangleRec(r, t->field);

    int x = (int)r.x, y = (int)r.y;
    int w = (int)r.width, h = (int)r.height;
    if (w < 4 || h < 4) return;

    // Всё наоборот: тень внутри сверху-слева, свет снаружи снизу-справа
    DrawRectangle(x, y, w, 1, t->deepest);
    DrawRectangle(x, y, 1, h, t->deepest);

    DrawRectangle(x, y + h - 1, w, 1, t->light);
    DrawRectangle(x + w - 1, y, 1, h, t->light);

    DrawRectangle(x + 1, y + 1, w - 2, 1, t->field_dark);
    DrawRectangle(x + 1, y + 1, 1, h - 2, t->field_dark);
}

void tui_border(Rectangle r, Color c)
{
    DrawRectangleLinesEx(r, 1.0f, c);
}

// -----------------------------------------------------------------------------
//  Текст
// -----------------------------------------------------------------------------
void tui_text(const char *text, Vector2 pos, float size, Color color)
{
    if (!text || !text[0]) return;
    thud_draw_text(text, pos, size, color);
}

float tui_text_width(const char *text, float size)
{
    if (!text || !text[0]) return 0.0f;
    return MeasureTextEx(thud_font(), text, size, 1.0f).x;
}

void tui_text_center(const char *text, Rectangle r, float size, Color color)
{
    if (!text || !text[0]) return;

    Vector2 m = MeasureTextEx(thud_font(), text, size, 1.0f);
    tui_text(text,
             (Vector2){ r.x + (r.width - m.x)*0.5f, r.y + (r.height - m.y)*0.5f },
             size, color);
}

void tui_text_embossed(const char *text, Vector2 pos, float size, Color color)
{
    if (!text || !text[0]) return;

    // Тень вниз-вправо, как на кнопках 95-й
    tui_text(text, (Vector2){ pos.x + 1.0f, pos.y + 1.0f }, size, (Color){ 12, 11, 10, 220 });
    tui_text(text, pos, size, color);
}

// -----------------------------------------------------------------------------
//  Кнопка
// -----------------------------------------------------------------------------
//  В 95-й кнопка не «подсвечивалась», а меняла рельеф: обычная выпирает,
//  нажатая вдавлена, недоступная остаётся выпирающей, но текст гаснет.
//  Курсор над кнопкой добавляет янтарную рамку — единственная уступка
//  современности, иначе на тёмном фоне не видно, что кнопка живая.
TUiButtonState tui_button_state(Rectangle r, Vector2 mouse,
                                bool enabled, bool mouse_down)
{
    if (!enabled) return TUI_BTN_DISABLED;
    if (!CheckCollisionPointRec(mouse, r)) return TUI_BTN_NORMAL;
    return mouse_down ? TUI_BTN_PRESSED : TUI_BTN_HOVER;
}

void tui_button(Rectangle r, const char *label, TUiButtonState state, float size)
{
    const TUiTheme *t = tui_theme();

    if (state == TUI_BTN_PRESSED) tui_sunken(r);
    else                          tui_raised(r);

    if (state == TUI_BTN_HOVER) tui_border(r, t->accent);

    Color c = t->text;
    if (state == TUI_BTN_DISABLED) c = t->dark;
    else if (state == TUI_BTN_HOVER) c = (Color){ 236, 214, 158, 255 };

    float w = tui_text_width(label, size);
    Vector2 pos = { r.x + (r.width - w)*0.5f,
                    r.y + (r.height - size)*0.5f };

    // Нажатая подпись съезжает вместе с рельефом — иначе кнопка «не жмётся».
    if (state == TUI_BTN_PRESSED) { pos.x += 1.0f; pos.y += 1.0f; }

    tui_text(label, pos, size, c);
}

// -----------------------------------------------------------------------------
//  Подсказка
// -----------------------------------------------------------------------------
//  В 95-й подсказка не была окном: светло-жёлтый прямоугольник, тонкая
//  тёмная рамка, без заголовка и фаски. Так она и читается как «временная
//  записка», а не ещё одно окно поверх игры.
Rectangle tui_tooltip_layout(Vector2 anchor, float width, float height,
                             int sw, int sh)
{
    const float off    = 16.0f;   // чтобы курсор не закрывал первую строку
    const float margin = 4.0f;

    if (width  < 0.0f) width  = 0.0f;
    if (height < 0.0f) height = 0.0f;

    // На крошечном экране подсказка не может быть больше его самого.
    if (width  > (float)sw - margin*2.0f) width  = (float)sw - margin*2.0f;
    if (height > (float)sh - margin*2.0f) height = (float)sh - margin*2.0f;

    float x = anchor.x + off;
    float y = anchor.y + off;

    // Справа/снизу не влезло — разворачиваем на другую сторону от курсора.
    if (x + width  > (float)sw - margin) x = anchor.x - width  - off;
    if (y + height > (float)sh - margin) y = anchor.y - height - off;

    // Последняя страховка: даже после разворота не вылезаем за экран.
    if (x < margin) x = margin;
    if (y < margin) y = margin;
    if (x + width  > (float)sw - margin) x = (float)sw - margin - width;
    if (y + height > (float)sh - margin) y = (float)sh - margin - height;

    return (Rectangle){ x, y, width, height };
}

void tui_tooltip(Rectangle r)
{
    DrawRectangleRec(r, g_theme.tip);
    tui_border(r, g_theme.deepest);
}

// -----------------------------------------------------------------------------
//  Окно
// -----------------------------------------------------------------------------
TUiWindow tui_window_layout(Rectangle frame, bool close_box)
{
    TUiWindow w = { 0 };
    w.frame = frame;

    // Заголовок — 22 точки: ровно столько, чтобы влезло название и крестик.
    float title_h = 22.0f;
    if (title_h > frame.height) title_h = frame.height;
    if (title_h < 0.0f) title_h = 0.0f;

    w.title = (Rectangle){ frame.x, frame.y, frame.width, title_h };

    // Крестик в правом верхнем углу, с отступом 3 точки от края полосы.
    // В слишком узком/низком окне его негде разместить — не рисуем.
    if (close_box && frame.width >= 24.0f && title_h >= 20.0f)
    {
        w.close.width = 16.0f;
        w.close.height = 16.0f;
        w.close.x = frame.x + frame.width - w.close.width - 3.0f;
        w.close.y = frame.y + 3.0f;
    }

    // Тело — под заголовком, с отступом на фаску
    w.body.x = frame.x + 4.0f;
    w.body.y = frame.y + title_h + 4.0f;
    w.body.width = frame.width - 8.0f;
    w.body.height = frame.height - title_h - 8.0f;

    if (w.body.width < 0.0f) w.body.width = 0.0f;
    if (w.body.height < 0.0f) w.body.height = 0.0f;

    return w;
}

TUiWindow tui_window(Rectangle frame, const char *title, bool close_box)
{
    TUiWindow w = tui_window_layout(frame, close_box);

    // --- Отправка окна ---
    tui_raised(frame);

    // Полоса заголовка: не «выпирает», а вдавлена — как в 95-й
    Rectangle t = w.title;
    t.x += 3.0f; t.y += 3.0f;
    t.width -= 6.0f; t.height -= 4.0f;
    if (t.width < 0.0f) t.width = 0.0f;
    if (t.height < 0.0f) t.height = 0.0f;

    if (t.width > 0.0f && t.height > 0.0f)
    {
        DrawRectangleRec(t, g_theme.title);

        // Тёмная линия под полосой — она отделяет заголовок от содержимого
        DrawRectangle((int)t.x, (int)(t.y + t.height), (int)t.width, 1, g_theme.deepest);

        tui_text(title ? title : "",
                 (Vector2){ t.x + 5.0f, t.y + (t.height - 14.0f)*0.5f },
                 14.0f, g_theme.title_text);
    }

    // --- Крестик ---
    if (w.close.width > 0.0f)
    {
        tui_raised(w.close);

        // Сам крестик: две диагональные линии, нарисованные «ступеньками»
        // из прямоугольников. DrawLine в raylib рисует сглаженно и на
        // мелких размерах мылит, а нам нужны честные пиксели.
        for (int i = 0; i < 8; i++)
        {
            int px = (int)w.close.x + 4 + i;
            int py = (int)w.close.y + 4 + i;

            DrawRectangle(px, py, 1, 1, g_theme.text);
            DrawRectangle(px, (int)w.close.y + 11 - i, 1, 1, g_theme.text);
        }
    }

    return w;
}

bool tui_close_clicked(TUiWindow w)
{
    if (w.close.width <= 0.0f) return false;

    Vector2 m = GetMousePosition();
    return CheckCollisionPointRec(m, w.close) && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
}

void tui_close_hover(TUiWindow w)
{
    if (w.close.width <= 0.0f) return;

    Vector2 m = GetMousePosition();
    if (!CheckCollisionPointRec(m, w.close)) return;

    // Крестик подсвечивается тёмно-красным — единственный цветной элемент
    // во всём окне, поэтому сразу понятно, куда жать.
    DrawRectangleRec((Rectangle){ w.close.x + 2, w.close.y + 2,
                                  w.close.width - 4, w.close.height - 4 },
                     (Color){ 96, 40, 34, 255 });
}

// -----------------------------------------------------------------------------
//  Перенос по словам
// -----------------------------------------------------------------------------
//  Здесь и была причина «не весь текст влезает»: раньше каждая панель
//  резала текст по ЧИСЛУ СИМВОЛОВ в строке, а ширина букв разная — «Ш»
//  вдвое шире «I». В итоге строка либо не влезала в рамку, либо рвалась
//  задолго до её края, а последние строки просто не рисовались.
//
//  Теперь режем по НАСТОЯЩЕЙ ширине в точках и заранее считаем, сколько
//  строк получится: окно просит у текста его размер и подстраивается.
//
//  Работаем по байтам UTF-8: русский текст в этой кодировке, и разрез
//  возможен только по пробелу — а пробел однобайтовый. Значит разрезать
//  букву пополам невозможно.
// Приставить слово к строке. Возвращает false, если места в буфере нет —
// тогда слово просто уйдёт на новую строку (лучше потерять перенос, чем
// память).
static bool append_word(char *line, size_t cap, const char *word)
{
    size_t ll = strlen(line);
    size_t wl = strlen(word);

    size_t need = ll + (ll ? 1 : 0) + wl;
    if (need + 1 > cap) return false;

    if (ll) line[ll++] = ' ';
    memcpy(line + ll, word, wl + 1);
    return true;
}

// Ширина «строка + пробел + слово» без склейки буферов.
static float joined_width(const char *line, const char *word, float size)
{
    float w = tui_text_width(word, size);
    if (line[0]) w += tui_text_width(line, size) + tui_text_width(" ", size);
    return w;
}

TUiTextFit tui_measure_wrapped(const char *text, float size, float gap, float max_w)
{
    TUiTextFit fit = { 0 };

    if (!text || !text[0]) return fit;

    if (max_w < size*2.0f) max_w = size*2.0f;

    char word[TUI_WORD_MAX];
    char line[1024];

    line[0] = '\0';
    const char *p = text;

    while (*p)
    {
        while (*p == ' ' || *p == '\n') p++;
        if (!*p) break;

        int n = 0;
        while (*p && *p != ' ' && *p != '\n' && n < TUI_WORD_MAX - 1)
            word[n++] = *p++;
        word[n] = '\0';

        if (!n) continue;

        float w = joined_width(line, word, size);

        if (w <= max_w || !line[0])
        {
            append_word(line, sizeof(line), word);
        }
        else
        {
            float lw = tui_text_width(line, size);
            if (lw > fit.width) fit.width = lw;
            fit.lines++;

            line[0] = '\0';
            append_word(line, sizeof(line), word);
        }
    }

    if (line[0])
    {
        float lw = tui_text_width(line, size);
        if (lw > fit.width) fit.width = lw;
        fit.lines++;
    }

    if (fit.lines <= 0) fit.lines = 1;

    fit.height = (float)fit.lines*size + (float)(fit.lines - 1)*gap;
    return fit;
}

// Строка для рисования: если она последняя по лимиту, а текст ещё остался —
// подрезаем по ширине и ставим многоточие. Так игрок ВИДИТ, что текст
// обрезан, а не думает, что описание кончилось.
static void draw_line_ellipsis(const char *line, Vector2 pos, float size,
                               float max_w, Color color)
{
    char cut[1024];
    snprintf(cut, sizeof(cut), "%s", line);

    int cl = (int)strlen(cut);

    while (cl > 0 && tui_text_width(cut, size) > max_w - size*1.4f) cut[--cl] = '\0';

    size_t len = strlen(cut);
    if (len + 4 <= sizeof(cut)) memcpy(cut + len, "...", 4);

    tui_text(cut, pos, size, color);
}

float tui_text_wrapped(const char *text, Vector2 pos, float size, float gap,
                       float max_w, Color color, int max_lines)
{
    if (!text || !text[0]) return 0.0f;

    if (max_w < size*2.0f) max_w = size*2.0f;

    char word[TUI_WORD_MAX];
    char line[1024];

    line[0] = '\0';

    float y = pos.y;
    int drawn = 0;

    const char *p = text;

    while (*p)
    {
        if (max_lines > 0 && drawn >= max_lines) break;

        while (*p == ' ' || *p == '\n') p++;
        if (!*p) break;

        int n = 0;
        while (*p && *p != ' ' && *p != '\n' && n < TUI_WORD_MAX - 1)
            word[n++] = *p++;
        word[n] = '\0';

        if (!n) continue;

        if (joined_width(line, word, size) <= max_w || !line[0])
        {
            append_word(line, sizeof(line), word);
        }
        else
        {
            if (max_lines > 0 && drawn == max_lines - 1)
            {
                draw_line_ellipsis(line, (Vector2){ pos.x, y }, size, max_w, color);
                return y - pos.y + size;
            }

            tui_text(line, (Vector2){ pos.x, y }, size, color);
            y += size + gap;
            drawn++;

            line[0] = '\0';
            append_word(line, sizeof(line), word);
        }
    }

    if (line[0] && (max_lines <= 0 || drawn < max_lines))
    {
        bool truncated = false;
        while (*p == ' ' || *p == '\n') p++;
        if (*p) truncated = true;

        if (truncated && max_lines > 0)
            draw_line_ellipsis(line, (Vector2){ pos.x, y }, size, max_w, color);
        else
            tui_text(line, (Vector2){ pos.x, y }, size, color);

        y += size + gap;
    }

    return y - pos.y;
}

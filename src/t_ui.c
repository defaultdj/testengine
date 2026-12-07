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
//  Окно
// -----------------------------------------------------------------------------
TUiWindow tui_window(Rectangle frame, const char *title, bool close_box)
{
    TUiWindow w = { 0 };
    w.frame = frame;

    // Заголовок — 22 точки: ровно столько, чтобы влезло название и крестик.
    w.title.x = frame.x;
    w.title.y = frame.y;
    w.title.width = frame.width;
    w.title.height = 22.0f;

    // Крестик в правом верхнем углу, с отступом 3 точки от края полосы
    if (close_box)
    {
        w.close.width = 16.0f;
        w.close.height = 16.0f;
        w.close.x = frame.x + frame.width - w.close.width - 3.0f;
        w.close.y = frame.y + 3.0f;
    }

    // Тело — под заголовком, с отступом на фаску
    w.body.x = frame.x + 4.0f;
    w.body.y = frame.y + w.title.height + 4.0f;
    w.body.width = frame.width - 8.0f;
    w.body.height = frame.height - w.title.height - 8.0f;

    // --- Отправка окна ---
    tui_raised(frame);

    // Полоса заголовка: не «выпирает», а вдавлена — как в 95-й
    Rectangle t = w.title;
    t.x += 3.0f; t.y += 3.0f;
    t.width -= 6.0f; t.height -= 4.0f;
    DrawRectangleRec(t, g_theme.title);

    // Тёмная линия под полосой — она отделяет заголовок от содержимого
    DrawRectangle((int)t.x, (int)(t.y + t.height), (int)t.width, 1, g_theme.deepest);

    tui_text(title ? title : "",
             (Vector2){ t.x + 5.0f, t.y + (t.height - 14.0f)*0.5f },
             14.0f, g_theme.title_text);

    // --- Крестик ---
    if (close_box)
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

// =============================================================================
//  tests/test_ui.c — геометрия окна и состояния кнопки «мрачной 95-й» без GPU
// =============================================================================
//  tui_window рисует, и проверить его тестом нельзя. Но размеры, которые
//  он использует (заголовок, крестик, тело), считаются отдельно в
//  tui_window_layout. Их и держим: если тело вылезет за окно или уйдёт
//  в минус, HUD нарисует мусор — а тест этого не увидит без экрана.
//
//  Зачем это вообще понадобилось: панель состояния и справка теперь
//  подстраиваются под текст, то есть размер окна заранее неизвестен.
//  Ошибка в геометрии проявлялась бы только на нестандартном разрешении.
// =============================================================================
#include "test_common.h"

static bool rect_inside(Rectangle inner, Rectangle outer)
{
    return inner.x >= outer.x - 0.01f
        && inner.y >= outer.y - 0.01f
        && inner.x + inner.width <= outer.x + outer.width + 0.01f
        && inner.y + inner.height <= outer.y + outer.height + 0.01f;
}

void test_ui_window(void)
{
    fprintf(stderr, "\n[интерфейс: геометрия окна 95-й]\n");

    // ---- Обычное окно с крестиком ----------------------------------------
    {
        Rectangle frame = { 100.0f, 50.0f, 300.0f, 200.0f };
        TUiWindow w = tui_window_layout(frame, true);

        CHECK(w.frame.x == frame.x && w.frame.y == frame.y);
        CHECK(w.frame.width == frame.width && w.frame.height == frame.height);

        CHECK(w.title.x == frame.x && w.title.y == frame.y);
        CHECK(w.title.width == frame.width);
        CHECK(w.title.height == 22.0f);

        CHECK(w.close.width == 16.0f && w.close.height == 16.0f);
        CHECK(rect_inside(w.close, w.title));

        CHECK(rect_inside(w.body, frame));
        CHECK(w.body.width > 0.0f && w.body.height > 0.0f);

        // Тело начинается ниже заголовка, а не поверх него
        CHECK(w.body.y >= w.title.y + w.title.height);
    }

    // ---- Без крестика ------------------------------------------------------
    {
        Rectangle frame = { 10.0f, 20.0f, 220.0f, 90.0f };
        TUiWindow a = tui_window_layout(frame, true);
        TUiWindow b = tui_window_layout(frame, false);

        CHECK(b.close.width == 0.0f && b.close.height == 0.0f);

        // Крестик не должен менять тело: окно с ним и без него одинаково
        CHECK(b.body.x == a.body.x && b.body.y == a.body.y);
        CHECK(b.body.width == a.body.width && b.body.height == a.body.height);
    }

    // ---- Крошечная рамка: ничего не уходит в минус -----------------------
    {
        Rectangle tiny = { 0.0f, 0.0f, 10.0f, 8.0f };
        TUiWindow w = tui_window_layout(tiny, true);

        CHECK(w.title.height <= tiny.height);
        CHECK(w.body.width >= 0.0f && w.body.height >= 0.0f);
        CHECK(w.close.width == 0.0f);   // крестик негде разместить

        // Нулевая высота — вырожденный случай, но и он не должен
        // давать отрицательное тело: DrawRectangle с минусом рисует мусор.
        Rectangle flat = { 5.0f, 5.0f, 100.0f, 0.0f };
        TUiWindow f = tui_window_layout(flat, false);
        CHECK(f.title.height == 0.0f);
        CHECK(f.body.height == 0.0f);
    }
}

// -----------------------------------------------------------------------------
//  Подсказка 95-й: у курсора, но не за краем экрана
// -----------------------------------------------------------------------------
//  Подсказка рисуется у мыши, а мышь может быть где угодно. Если не
//  разворачивать её у края, на правом слоте игрок увидит половину названия.
void test_ui_tooltip(void)
{
    fprintf(stderr, "\n[интерфейс: подсказка у курсора]\n");

    const int sw = 1280, sh = 720;
    const float w = 240.0f, h = 90.0f;

    // ---- Обычное место: справа-снизу от курсора ------------------------------
    {
        Rectangle r = tui_tooltip_layout((Vector2){ 200.0f, 200.0f }, w, h, sw, sh);
        CHECK(r.x > 200.0f);
        CHECK(r.y > 200.0f);
        CHECK(r.x + r.width  <= (float)sw - 4.0f + 0.01f);
        CHECK(r.y + r.height <= (float)sh - 4.0f + 0.01f);
    }

    // ---- Правый край: разворачивается влево от курсора -----------------------
    {
        Rectangle r = tui_tooltip_layout((Vector2){ (float)sw - 6.0f, 200.0f },
                                         w, h, sw, sh);
        CHECK(r.x < (float)sw - 6.0f);
        CHECK(r.x + r.width <= (float)sw - 4.0f + 0.01f);
        CHECK(r.x + r.width <= (float)sw - 6.0f + 0.01f);   // целиком слева от курсора
        CHECK(r.x >= 4.0f - 0.01f);
    }

    // ---- Нижний край: разворачивается вверх ----------------------------------
    {
        Rectangle r = tui_tooltip_layout((Vector2){ 200.0f, (float)sh - 6.0f },
                                         w, h, sw, sh);
        CHECK(r.y < (float)sh - 6.0f);
        CHECK(r.y + r.height <= (float)sh - 4.0f + 0.01f);
        CHECK(r.y + r.height <= (float)sh - 6.0f + 0.01f);  // целиком выше курсора
        CHECK(r.y >= 4.0f - 0.01f);
    }

    // ---- Подсказка больше экрана: сжимается, но не уходит в минус -----------
    {
        Rectangle r = tui_tooltip_layout((Vector2){ 10.0f, 10.0f },
                                         5000.0f, 5000.0f, 640, 480);
        CHECK(r.width  <= 640.0f - 8.0f + 0.01f);
        CHECK(r.height <= 480.0f - 8.0f + 0.01f);
        CHECK(r.x >= 4.0f - 0.01f);
        CHECK(r.y >= 4.0f - 0.01f);
        CHECK(r.x + r.width  <= 640.0f - 4.0f + 0.01f);
        CHECK(r.y + r.height <= 480.0f - 4.0f + 0.01f);
    }
}

// -----------------------------------------------------------------------------
//  Кнопка 95-й: четыре состояния без мыши и GPU
// -----------------------------------------------------------------------------
//  Действие в окне «сколько выбросить» теперь идёт по ОТПУСКАНИЮ, а не по
//  нажатию. Значит состояние «нажата» реально живёт на экране, и его можно
//  проверить числами: курсор над кнопкой + зажатая ЛКМ = вдавлена.
void test_ui_button(void)
{
    fprintf(stderr, "\n[интерфейс: кнопка 95-й]\n");

    Rectangle r = { 10.0f, 10.0f, 100.0f, 24.0f };
    Vector2 outside = { 200.0f, 200.0f };
    Vector2 inside  = { 50.0f, 20.0f };

    CHECK(tui_button_state(r, outside, true, false) == TUI_BTN_NORMAL);
    CHECK(tui_button_state(r, inside,  true, false) == TUI_BTN_HOVER);
    CHECK(tui_button_state(r, inside,  true, true)  == TUI_BTN_PRESSED);

    // Зажали в стороне и провели над кнопкой — она не нажата: иначе
    // отпускание после протяжки срабатывало бы как клик.
    CHECK(tui_button_state(r, outside, true, true) == TUI_BTN_NORMAL);

    // Недоступная кнопка не реагирует ни на курсор, ни на ЛКМ.
    CHECK(tui_button_state(r, inside, false, false) == TUI_BTN_DISABLED);
    CHECK(tui_button_state(r, inside, false, true)  == TUI_BTN_DISABLED);
}

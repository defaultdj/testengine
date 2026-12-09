// =============================================================================
//  t_char.c — окно персонажа
// =============================================================================
//  Правило этого файла: СЧИТАТЬ ЗДЕСЬ НЕЧЕГО. Все числа приходят снаружи
//  (t_health, t_interact::pick, репутация мира). Здесь только две вещи:
//  «какая доля полоски» и «каким цветом её рисовать». Именно они и проверены
//  тестами — остальное это линии на экране.
//
//  Так сделано специально. Как только карточка начнёт считать здоровье сама,
//  на экране появится третье мнение о том, сколько у игрока здоровья, и
//  однажды оно разойдётся с HUD. Уже проходили с рамкой.
// =============================================================================
#include "t_char.h"

#include <stdio.h>
#include <string.h>

#include "t_hud.h"
#include "t_log.h"

// Размеры окна. Подобраны так, чтобы карточка влезала целиком на 720p и при
// этом не выглядела «таблицей на весь экран».
#define TCHAR_W        360.0f
#define TCHAR_TITLE     24.0f      // полоса заголовка
#define TCHAR_PAD       10.0f
#define TCHAR_ROW_H     18.0f
#define TCHAR_SECTION_GAP 6.0f
#define TCHAR_BAR_H      8.0f

void tchar_init(TChar *ch)
{
    if (!ch) return;

    memset(ch, 0, sizeof(*ch));
    ch->open = false;
    ch->win_x = -1.0f;             // -1 — «ещё не ставили»
    ch->win_y = -1.0f;
    ch->hovered = -1;
}

void tchar_open(TChar *ch)
{
    if (!ch) return;
    ch->open = true;
    ch->dragging = false;
}

void tchar_close(TChar *ch)
{
    if (!ch) return;
    ch->open = false;
    ch->dragging = false;
}

void tchar_toggle(TChar *ch)
{
    if (!ch) return;
    if (ch->open) tchar_close(ch);
    else          tchar_open(ch);
}

float tchar_health_fill(int health, int health_max)
{
    if (health_max <= 0) return 0.0f;
    if (health <= 0) return 0.0f;

    float f = (float)health/(float)health_max;

    //  Больше максимума — всё равно полная полоска. Иначе лечение «сверх»
    //  вылезало бы за край поля и читалось как ошибка отрисовки.
    return f > 1.0f ? 1.0f : f;
}

Color tchar_health_color(float fill)
{
    //  Заём: цвет выбирается по ПОРОГАМ, а не градиентом. Градиент красивее,
    //  но игрок не различает «на 3 % хуже», а различает «стало красным».
    //  Пороги: до 25 % — опасно, до 55 % — терпимо, дальше — норма.
    if (fill <= 0.25f) return (Color){ 176, 72, 60, 255 };
    if (fill <= 0.55f) return (Color){ 176, 140, 64, 255 };
    return (Color){ 118, 158, 96, 255 };
}

Color tchar_infection_color(float infection)
{
    //  У заражения знак ОБРАТНЫЙ: чем больше, тем хуже. Поэтому 0 — это
    //  хорошо (зелёный), а 0.7 — уже плохо (красный). Перепутать знак и
    //  нарисовать «здоровье» вместо «заражения» — самая дорогая ошибка здесь.
    if (infection >= 0.70f) return (Color){ 176, 72, 60, 255 };
    if (infection >= 0.35f) return (Color){ 176, 140, 64, 255 };
    return (Color){ 118, 158, 96, 255 };
}

// -----------------------------------------------------------------------------
//  Строки карточки
// -----------------------------------------------------------------------------
//  Порядок строк несёт смысл, а не только верстку:
//
//    1. кто ты;
//    2. состояние — то, что убивает (здоровье, заражение, раны);
//    3. руки — то, чем работаешь;
//    4. навыки — то, что наработал.
//
//  Это порядок, в котором игрок задаёт себе вопросы: «кто я, как я, чем я,
//  что я умею». Переставлять строки «для красоты» нельзя: глаз читает
//  карточку сверху вниз и на этом порядке держится.
int tchar_build_rows(const TCharInfo *info, TCharRow *out, int max)
{
    if (!info || !out || max <= 0) return 0;

    int n = 0;

    #define ROW(KIND, LABEL, VALUE, FILL, COLOR)                    \
        do {                                                        \
            if (n >= max) return n;                                 \
            TCharRow *r = &out[n++];                                \
            memset(r, 0, sizeof(*r));                               \
            r->kind = (KIND);                                       \
            snprintf(r->label, TCHAR_TEXT, "%s", (LABEL));          \
            snprintf(r->value, TCHAR_TEXT, "%s", (VALUE));          \
            r->fill = (FILL);                                        \
            r->color = (COLOR);                                      \
        } while (0)

    // ---- 1. Кто ты ------------------------------------------------------
    ROW(TCHAR_ROW_HEAD, "ЛИЧНОЕ ДЕЛО", "", 0.0f, (Color){ 0 });

    {
        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%s", info->name[0] ? info->name : "—");
        ROW(TCHAR_ROW_TEXT, "ФАМИЛИЯ", v, 0.0f, (Color){ 0 });
    }

    {
        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%s", info->rank[0] ? info->rank : "—");
        ROW(TCHAR_ROW_TEXT, "СОСЛОВИЕ", v, 0.0f, (Color){ 0 });
    }

    // ---- 2. Состояние ---------------------------------------------------
    ROW(TCHAR_ROW_HEAD, "СОСТОЯНИЕ", "", 0.0f, (Color){ 0 });

    {
        float fill = tchar_health_fill(info->health, info->health_max);
        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%d / %d", info->health, info->health_max);
        ROW(TCHAR_ROW_BAR, "ЗДОРОВЬЕ", v, fill, tchar_health_color(fill));
    }

    {
        //  Заражение показываем в процентах: 0.22 — это «22 %», а не «0.22».
        //  Дробь в интерфейсе читается как код, а не как прибор.
        float inf = info->infection;
        if (inf < 0.0f) inf = 0.0f;
        if (inf > 1.0f) inf = 1.0f;

        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%d %%", (int)(inf*100.0f + 0.5f));
        ROW(TCHAR_ROW_BAR, "ЗАРАЖЕНИЕ", v, inf, tchar_infection_color(inf));
    }

    {
        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%d", info->wounds);
        ROW(TCHAR_ROW_TEXT, "РАНЫ", v, 0.0f, (Color){ 0 });
    }

    {
        char v[TCHAR_TEXT];
        snprintf(v, sizeof(v), "%.2f", (double)info->pus);
        ROW(TCHAR_ROW_TEXT, "ГНОЙ", v, 0.0f, (Color){ 0 });
    }

    // ---- 3. Руки --------------------------------------------------------
    ROW(TCHAR_ROW_HEAD, "РУКИ", "", 0.0f, (Color){ 0 });

    {
        //  Инструмент есть только если он есть: 0/0 — «нет инструмента»,
        //  а не «инструмент сломан». Это разные вещи, и путать их нельзя:
        //  сломанный чинят, отсутствующий — ищут.
        char v[TCHAR_TEXT];

        if (info->tool_hp_max <= 0 || info->tool[0] == '\0')
            snprintf(v, sizeof(v), "нет");
        else if (info->tool_hp <= 0)
            snprintf(v, sizeof(v), "%s — сломан", info->tool);
        else
            snprintf(v, sizeof(v), "%s %d / %d", info->tool, info->tool_hp, info->tool_hp_max);

        float fill = (info->tool_hp_max > 0)
                   ? tchar_health_fill(info->tool_hp, info->tool_hp_max) : 0.0f;

        //  Цвет прочности инструмента — «здоровье инструмента», тот же смысл:
        //  меньше осталось — краснее.
        ROW(info->tool_hp_max > 0 ? TCHAR_ROW_BAR : TCHAR_ROW_TEXT,
            "ИНСТРУМЕНТ", v, fill,
            info->tool_hp_max > 0 ? tchar_health_color(fill) : (Color){ 0 });
    }

    {
        //  Репутация бывает отрицательной, и это важнее нуля: «-3 враг»
        //  обязан отличаться от «0 не знают». Поэтому знак ставим всегда.
        char v[TCHAR_TEXT];

        if (info->reputation_word[0])
            snprintf(v, sizeof(v), "%+d «%s»", info->reputation, info->reputation_word);
        else
            snprintf(v, sizeof(v), "%+d", info->reputation);

        ROW(TCHAR_ROW_TEXT, "РЕПУТАЦИЯ", v, 0.0f, (Color){ 0 });
    }

    // ---- 4. Навыки ------------------------------------------------------
    if (info->skill_count > 0)
    {
        ROW(TCHAR_ROW_HEAD, "НАВЫКИ", "", 0.0f, (Color){ 0 });

        for (int i = 0; i < info->skill_count && i < TCHAR_MAX_SKILLS; i++)
        {
            const TCharSkill *sk = &info->skills[i];

            char v[TCHAR_TEXT];
            snprintf(v, sizeof(v), "ур. %d · %d", sk->level, sk->counter);

            ROW(TCHAR_ROW_SKILL, sk->name, v, 0.0f, (Color){ 0 });
        }
    }

    #undef ROW

    return n;
}

// -----------------------------------------------------------------------------
//  Окно
// -----------------------------------------------------------------------------
void tchar_center_window(TChar *ch)
{
    if (!ch) return;

    //  Высоту считаем по «худшему случаю»: все разделы и все навыки. Иначе
    //  окно прыгало бы в размерах, когда навык появился, — и уезжало бы
    //  из-под курсора.
    float h = TCHAR_TITLE + TCHAR_PAD + TCHAR_ROWS*TCHAR_ROW_H + 4*TCHAR_SECTION_GAP + TCHAR_PAD;

    ch->win_x = ((float)GetScreenWidth() - TCHAR_W)*0.5f;
    ch->win_y = ((float)GetScreenHeight() - h)*0.5f;

    if (ch->win_x < 4.0f) ch->win_x = 4.0f;
    if (ch->win_y < 4.0f) ch->win_y = 4.0f;
}

Rectangle tchar_window_rect(TChar *ch)
{
    Rectangle r = { 0 };
    if (!ch) return r;

    if (ch->win_x < 0.0f || ch->win_y < 0.0f) tchar_center_window(ch);

    float h = TCHAR_TITLE + TCHAR_PAD + TCHAR_ROWS*TCHAR_ROW_H + 4*TCHAR_SECTION_GAP + TCHAR_PAD;

    r.x = ch->win_x;
    r.y = ch->win_y;
    r.width = TCHAR_W;
    r.height = h;

    //  Не выпускаем окно за экран: заголовок всегда должен быть за что
    //  ухватить. Это же правило в сумке.
    float maxx = (float)GetScreenWidth() - r.width - 4.0f;
    float maxy = (float)GetScreenHeight() - TCHAR_TITLE - 4.0f;

    if (maxx > 4.0f && r.x > maxx) r.x = maxx;
    if (maxy > 4.0f && r.y > maxy) r.y = maxy;
    if (r.x < 4.0f) r.x = 4.0f;
    if (r.y < 4.0f) r.y = 4.0f;

    return r;
}

void tchar_update(TChar *ch, float dt)
{
    if (!ch) return;

    if (ch->message_timer > 0.0f)
    {
        ch->message_timer -= dt;
        if (ch->message_timer < 0.0f) ch->message_timer = 0.0f;
    }
}

// -----------------------------------------------------------------------------
//  Рисование
// -----------------------------------------------------------------------------
void tchar_draw(TChar *ch, const TCharInfo *info)
{
    if (!ch || !ch->open || !info) return;
    if (!thud_font_ready()) return;

    const TUiTheme *t = tui_theme();

    Rectangle win = tchar_window_rect(ch);

    //  То же окно, что у сумки: заголовок, крестик, выпирающие грани.
    TUiWindow W = tui_window(win, "ПЕРСОНАЖ", true);
    tui_close_hover(W);

    //  ---- Тело: строки карточки ------------------------------------------
    TCharRow rows[TCHAR_ROWS];
    int n = tchar_build_rows(info, rows, TCHAR_ROWS);

    float y = W.body.y + TCHAR_PAD*0.4f;
    float x = W.body.x + TCHAR_PAD*0.5f;
    float w = W.body.width - TCHAR_PAD;

    for (int i = 0; i < n; i++)
    {
        const TCharRow *r = &rows[i];

        if (r->kind == TCHAR_ROW_HEAD)
        {
            y += TCHAR_SECTION_GAP;
            tui_text(r->label, (Vector2){ x, y }, 11.0f, (Color){ 150, 138, 112, 255 });
            tui_border((Rectangle){ x, y + 13.0f, w, 1.0f }, t->dark);
            y += TCHAR_ROW_H;
            continue;
        }

        // Подпись слева
        tui_text(r->label, (Vector2){ x, y + 3.0f }, 11.0f, t->text);

        // Значение справа, по правому краю поля
        float vw = tui_text_width(r->value, 11.0f);
        tui_text(r->value, (Vector2){ x + w - vw - 2.0f, y + 3.0f }, 11.0f,
                 (r->kind == TCHAR_ROW_BAR && r->fill > 0.0f) ? r->color : t->text);

        //  Полоска — ПОД подписью, а не вместо неё: утопленное поле с
        //  заполнением. Так же выглядят слоты в сумке, и рука узнаёт элемент.
        if (r->kind == TCHAR_ROW_BAR)
        {
            Rectangle bar = { x, y + 11.0f, w, TCHAR_BAR_H };
            tui_sunken(bar);

            float fw = (bar.width - 4.0f)*r->fill;
            if (fw > 0.5f)
            {
                DrawRectangle((int)(bar.x + 2.0f), (int)(bar.y + 2.0f),
                              (int)fw, (int)(bar.height - 4.0f), r->color);
            }

            y += TCHAR_ROW_H + 4.0f;
            continue;
        }

        //  Навык: слева имя с маркером, справа уровень и счётчик.
        if (r->kind == TCHAR_ROW_SKILL)
        {
            tui_text("▸", (Vector2){ x, y + 3.0f }, 11.0f, t->accent);
            tui_text(r->label, (Vector2){ x + 12.0f, y + 3.0f }, 11.0f, t->text);
        }

        y += TCHAR_ROW_H;
    }

    //  ---- Нижняя строка ---------------------------------------------------
    //  Здесь подсказка по управлению, а не «нет данных»: пустая строка внизу
    //  окна выглядит как обрезанная верстка.
    if (ch->message_timer > 0.0f && ch->message[0])
        tui_text(ch->message, (Vector2){ x, win.y + win.height - 16.0f }, 10.0f, t->accent);
    else
        tui_text("C / ESC — закрыть · тянуть за заголовок", 
                 (Vector2){ x, win.y + win.height - 16.0f }, 10.0f,
                 (Color){ 110, 102, 88, 255 });
}

// -----------------------------------------------------------------------------
//  Ввод
// -----------------------------------------------------------------------------
bool tchar_input(TChar *ch, TCharInfo *info)
{
    (void)info;

    if (!ch || !ch->open) return false;

    Vector2 mouse = GetMousePosition();
    Rectangle win = tchar_window_rect(ch);

    //  Закрытие. C — «персонаж», ESC — привычное «убрать окно». Оба работают
    //  и когда окно тащат: тащат мышью, а не клавишей.
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_C))
    {
        tchar_close(ch);
        return false;
    }

    // ---- Крестик -----------------------------------------------------------
    {
        Rectangle close = tui_window(win, "ПЕРСОНАЖ", true).close;
        bool over = CheckCollisionPointRec(mouse, close);

        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            tchar_close(ch);
            return false;
        }
    }

    // ---- Перетаскивание за заголовок --------------------------------------
    {
        Rectangle title = { win.x, win.y, win.width, TCHAR_TITLE };

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, title))
        {
            ch->dragging = true;
            ch->drag_dx = mouse.x - win.x;
            ch->drag_dy = mouse.y - win.y;
        }

        if (ch->dragging)
        {
            if (IsMouseButtonDown(MOUSE_BUTTON_LEFT))
            {
                ch->win_x = mouse.x - ch->drag_dx;
                ch->win_y = mouse.y - ch->drag_dy;
            }
            else
            {
                ch->dragging = false;
            }
        }
    }

    return false;
}

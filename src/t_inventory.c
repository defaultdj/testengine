// =============================================================================
//  t_inventory.c — сумка: таблица предметов, клетки, экран
// =============================================================================
#include "t_inventory.h"
#include "t_hud.h"
#include "t_log.h"

// -----------------------------------------------------------------------------
//  Таблица предметов
// -----------------------------------------------------------------------------
//  Пока она живёт прямо в коде — это намеренно: предметов мало, и так
//  невозможно ошибиться с путями к файлам. Когда их станет два-три десятка,
//  перенесём в assets/items.txt тем же способом, что диалоги.
//
//  Колонки: имя | категория | описание | что сказать при использовании |
//           сколько лечит | можно использовать
// -----------------------------------------------------------------------------
static TItemDef g_defs[] = {
    { "трава",     TINV_CAT_HERB,    "Сушёная трава с грядок. Пахнет горько.",
      "поел травы — стало легче", 5, true },
    { "бинт",      TINV_CAT_MED,     "Полоска ткани. Перевязать рану.",
      "перевязал рану", 25, true },
    { "монеты",    TINV_CAT_CURRENCY,"Деньги. Пахнут чужими руками.",
      "", 0, false },
    { "ключ",      TINV_CAT_TOOL,    "Тяжёлый железный ключ. От чего — непонятно.",
      "", 0, false },
    { "записка",   TINV_CAT_MISC,    "Клочок бумаги с чьим-то почерком.",
      "", 0, false },
    { "хлеб",      TINV_CAT_FOOD,    "Чёрствый, но съедобный.",
      "съел хлеб", 15, true },
    { "железо",    TINV_CAT_MATERIAL,"Кусок ржавого железа. На что-нибудь сгодится.",
      "", 0, false },
    { "палка",     TINV_CAT_MATERIAL,"Кривая сухая палка.",
      "", 0, false },
    { "верёвка",   TINV_CAT_MATERIAL,"Скрученная из чего-то волокнистого.",
      "", 0, false },
};

static const int g_def_count = T_ARRAY_COUNT(g_defs);

void tinv_init_defs(void)
{
    // Ничего не делаем: таблица статическая. Функция оставлена, чтобы
    // вызывающий код не менялся, когда таблица поедет в файл.
    TLOG_INFO("предметов в таблице: %d", g_def_count);
}

const TItemDef *tinv_def(const char *name)
{
    if (!name) return NULL;
    for (int i = 0; i < g_def_count; i++)
        if (!strcmp(g_defs[i].name, name)) return &g_defs[i];
    return NULL;
}

const char *tinv_cat_name(TInvCategory cat)
{
    switch (cat)
    {
        case TINV_CAT_HERB:     return "травы";
        case TINV_CAT_FOOD:     return "еда";
        case TINV_CAT_MED:      return "лекарства";
        case TINV_CAT_TOOL:     return "инструменты";
        case TINV_CAT_CURRENCY: return "деньги";
        case TINV_CAT_WEAPON:   return "оружие";
        case TINV_CAT_MATERIAL: return "материалы";
        default:                return "прочее";
    }
}

// -----------------------------------------------------------------------------
//  Клетки
// -----------------------------------------------------------------------------
void tinv_init(TInventory *inv)
{
    if (!inv) return;
    memset(inv, 0, sizeof(*inv));
    inv->cursor = 0;
}

static void recount(TInventory *inv)
{
    inv->used = 0;
    for (int i = 0; i < TINV_SLOTS; i++)
        if (inv->slots[i].count > 0) inv->used++;
}

int tinv_count(const TInventory *inv, const char *name)
{
    if (!inv || !name) return 0;

    int total = 0;
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        if (inv->slots[i].count <= 0) continue;
        if (strcmp(inv->slots[i].name, name)) continue;
        total += inv->slots[i].count;
    }
    return total;
}

bool tinv_add(TInventory *inv, const char *name, int delta)
{
    if (!inv || !name || !name[0] || delta == 0) return false;

    // Сначала кладём в уже начатую клетку того же предмета
    if (delta > 0)
    {
        for (int i = 0; i < TINV_SLOTS && delta > 0; i++)
        {
            TInvSlot *s = &inv->slots[i];
            if (s->count <= 0 || strcmp(s->name, name)) continue;

            int room = TINV_STACK - s->count;
            if (room <= 0) continue;

            int put = (delta < room) ? delta : room;
            s->count += put;
            delta -= put;
        }
    }

    // Остаток — в свободные клетки (или вычитаем из существующих)
    while (delta != 0)
    {
        if (delta > 0)
        {
            int idx = -1;
            for (int i = 0; i < TINV_SLOTS; i++)
                if (inv->slots[i].count <= 0) { idx = i; break; }

            if (idx < 0)
            {
                TLOG_WARN("сумка полна: %s ×%d не влезло", name, delta);
                recount(inv);
                return false;
            }

            TInvSlot *s = &inv->slots[idx];
            int put = (delta < TINV_STACK) ? delta : TINV_STACK;
            snprintf(s->name, sizeof(s->name), "%s", name);
            s->count = put;
            delta -= put;
        }
        else
        {
            // Отрицательное: забираем из последней такой клетки
            int idx = -1;
            for (int i = TINV_SLOTS - 1; i >= 0; i--)
                if (inv->slots[i].count > 0 && !strcmp(inv->slots[i].name, name)) { idx = i; break; }

            if (idx < 0) break;

            TInvSlot *s = &inv->slots[idx];
            int take = (-delta < s->count) ? -delta : s->count;
            s->count -= take;
            delta += take;

            if (s->count <= 0) memset(s, 0, sizeof(*s));
        }
    }

    recount(inv);
    return true;
}

bool tinv_consume(TInventory *inv, const char *name, int count)
{
    if (count <= 0) return false;
    if (tinv_count(inv, name) < count) return false;
    return tinv_add(inv, name, -count);
}

void tinv_compact(TInventory *inv)
{
    if (!inv) return;

    int write = 0;
    for (int read = 0; read < TINV_SLOTS; read++)
    {
        if (inv->slots[read].count <= 0) continue;
        if (write != read) inv->slots[write] = inv->slots[read];
        write++;
    }

    for (int i = write; i < TINV_SLOTS; i++) memset(&inv->slots[i], 0, sizeof(inv->slots[i]));

    recount(inv);

    if (inv->cursor < 0) inv->cursor = 0;
    if (inv->cursor >= TINV_SLOTS) inv->cursor = TINV_SLOTS - 1;
}

int tinv_free_slots(const TInventory *inv)
{
    if (!inv) return 0;
    return TINV_SLOTS - inv->used;
}

// -----------------------------------------------------------------------------
//  Открыть / закрыть
// -----------------------------------------------------------------------------
void tinv_open(TInventory *inv)
{
    if (!inv) return;
    inv->open = true;
    inv->message[0] = '\0';
}

void tinv_close(TInventory *inv)
{
    if (!inv) return;
    inv->open = false;
}

// -----------------------------------------------------------------------------
//  Ввод
// -----------------------------------------------------------------------------
static void say(TInventory *inv, const char *text)
{
    snprintf(inv->message, sizeof(inv->message), "%s", text);
}

bool tinv_input(TInventory *inv, int *hp, int hp_max)
{
    if (!inv || !inv->open) return false;

    int col = inv->cursor % TINV_COLS;
    int row = inv->cursor / TINV_COLS;

    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A))  col--;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) col++;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))    row--;
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))  row++;

    if (col < 0) col = 0;
    if (col >= TINV_COLS) col = TINV_COLS - 1;
    if (row < 0) row = 0;
    if (row >= TINV_ROWS) row = TINV_ROWS - 1;

    inv->cursor = row*TINV_COLS + col;

    // Цифры — быстрый выбор клетки
    for (int n = 1; n <= 9; n++)
        if (IsKeyPressed(KEY_ZERO + n)) inv->cursor = n - 1;

    // ---- Использовать выбранное ---------------------------------------------
    if (IsKeyPressed(KEY_E) || IsKeyPressed(KEY_ENTER))
    {
        const TInvSlot *slot = &inv->slots[inv->cursor];
        if (slot->count <= 0)
        {
            say(inv, "пусто");
        }
        else
        {
            const TItemDef *def = tinv_def(slot->name);

            if (!def)
            {
                say(inv, "это использовать нельзя");
            }
            else if (!def->usable)
            {
                say(inv, "это использовать нельзя");
            }
            else if (def->heal > 0 && hp && *hp >= hp_max)
            {
                say(inv, "пока не нужно");
            }
            else
            {
                if (def->heal > 0 && hp)
                {
                    *hp += def->heal;
                    if (*hp > hp_max) *hp = hp_max;
                }

                tinv_consume(inv, slot->name, 1);
                tinv_compact(inv);

                say(inv, def->use_text[0] ? def->use_text : "использовано");
                TLOG_INFO("использовано: %s", def->name);
            }
        }
    }

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_I))
    {
        tinv_close(inv);
        return false;
    }

    return true;
}

// -----------------------------------------------------------------------------
//  Экран
// -----------------------------------------------------------------------------
//  Простая, но читаемая сетка: 5 x 4 клетки, справа — описание выбранного.
//  Края подсвечиваются, количество пишется в правом нижнем углу клетки.
void tinv_draw(const TInventory *inv, int hp, int hp_max)
{
    if (!inv || !inv->open) return;
    if (!thud_font_ready()) return;

    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();

    const float cell = 74.0f;
    const float gap = 8.0f;
    const float pad = 24.0f;

    const float grid_w = TINV_COLS*cell + (TINV_COLS - 1)*gap;
    const float grid_h = TINV_ROWS*cell + (TINV_ROWS - 1)*gap;
    const float panel_w = grid_w + pad*2.0f + 320.0f;
    const float panel_h = grid_h + pad*2.0f + 54.0f;

    float px = ((float)sw - panel_w)*0.5f;
    float py = ((float)sh - panel_h)*0.5f;
    if (px < 20.0f) px = 20.0f;
    if (py < 20.0f) py = 20.0f;

    // Затемнение под всей игрой — чтобы читалось
    DrawRectangle(0, 0, sw, sh, (Color){ 0, 0, 0, 120 });

    DrawRectangle((int)px, (int)py, (int)panel_w, (int)panel_h, (Color){ 14, 13, 17, 240 });
    DrawRectangleLines((int)px, (int)py, (int)panel_w, (int)panel_h, (Color){ 122, 108, 78, 235 });
    DrawRectangleLines((int)px + 3, (int)py + 3, (int)panel_w - 6, (int)panel_h - 6,
                       (Color){ 58, 52, 40, 170 });

    thud_draw_text("СУМКА", (Vector2){ px + pad, py + 12.0f }, 24.0f,
                   (Color){ 214, 168, 88, 255 });

    // Здоровье справа в заголовке
    {
        char hpbuf[64];
        snprintf(hpbuf, sizeof(hpbuf), "здоровье %d / %d", hp, hp_max);
        thud_draw_text(hpbuf, (Vector2){ px + pad + grid_w - 150.0f, py + 16.0f }, 18.0f,
                       (Color){ 200, 120, 100, 255 });
    }

    float gx = px + pad;
    float gy = py + 52.0f;

    // --- Сетка ----------------------------------------------------------------
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        int col = i % TINV_COLS;
        int row = i / TINV_COLS;

        float x = gx + col*(cell + gap);
        float y = gy + row*(cell + gap);

        bool selected = (i == inv->cursor);
        const TInvSlot *slot = &inv->slots[i];

        Color bg = selected ? (Color){ 42, 38, 30, 230 } : (Color){ 22, 21, 26, 210 };
        DrawRectangle((int)x, (int)y, (int)cell, (int)cell, bg);

        DrawRectangleLines((int)x, (int)y, (int)cell, (int)cell,
                           selected ? (Color){ 240, 200, 120, 255 }
                                    : (Color){ 70, 66, 56, 210 });

        if (slot->count <= 0) continue;

        const TItemDef *def = tinv_def(slot->name);

        // Цвет «иконки» по категории — пока иконок нет, это цветной ромб
        Color icon = (Color){ 160, 150, 120, 255 };
        if (def)
        {
            switch (def->cat)
            {
                case TINV_CAT_HERB:     icon = (Color){ 110, 170, 90, 255 };  break;
                case TINV_CAT_FOOD:     icon = (Color){ 200, 160, 90, 255 };  break;
                case TINV_CAT_MED:      icon = (Color){ 210, 210, 200, 255 }; break;
                case TINV_CAT_CURRENCY: icon = (Color){ 222, 190, 80, 255 };  break;
                case TINV_CAT_TOOL:     icon = (Color){ 150, 160, 175, 255 }; break;
                case TINV_CAT_MATERIAL: icon = (Color){ 150, 120, 95, 255 };  break;
                case TINV_CAT_WEAPON:   icon = (Color){ 190, 120, 110, 255 }; break;
                default: break;
            }
        }

        DrawRectangle((int)x + 20, (int)y + 18, (int)cell - 40, (int)cell - 36, icon);

        // Название — мелко, по центру клетки
        Vector2 nm = MeasureTextEx(thud_font(), slot->name, 13.0f, 1.0f);
        thud_draw_text(slot->name,
                       (Vector2){ x + (cell - nm.x)*0.5f, y + cell - 26.0f }, 13.0f,
                       (Color){ 215, 208, 188, 255 });

        // Количество — крупно в правом нижнем углу
        if (slot->count > 1)
        {
            char cnt[16];
            snprintf(cnt, sizeof(cnt), "%d", slot->count);
            Vector2 cm = MeasureTextEx(thud_font(), cnt, 18.0f, 1.0f);
            thud_draw_text(cnt, (Vector2){ x + cell - cm.x - 6.0f, y + cell - 22.0f },
                           18.0f, (Color){ 240, 220, 150, 255 });
        }
    }

    // --- Описание выбранного ---------------------------------------------------
    float dx = gx + grid_w + 26.0f;
    float dy = gy + 4.0f;

    const TInvSlot *sel = &inv->slots[inv->cursor];

    if (sel->count <= 0)
    {
        thud_draw_text("пусто", (Vector2){ dx, dy }, 20.0f, (Color){ 140, 134, 120, 255 });
        thud_draw_text("наведи на предмет", (Vector2){ dx, dy + 30.0f }, 17.0f,
                       (Color){ 110, 106, 96, 255 });
    }
    else
    {
        thud_draw_text(sel->name, (Vector2){ dx, dy }, 22.0f, (Color){ 236, 224, 196, 255 });

        char meta[96];
        snprintf(meta, sizeof(meta), "количество: %d", sel->count);
        thud_draw_text(meta, (Vector2){ dx, dy + 30.0f }, 17.0f, (Color){ 170, 162, 140, 255 });

        const TItemDef *def = tinv_def(sel->name);
        if (def)
        {
            snprintf(meta, sizeof(meta), "категория: %s", tinv_cat_name(def->cat));
            thud_draw_text(meta, (Vector2){ dx, dy + 54.0f }, 17.0f,
                           (Color){ 170, 162, 140, 255 });

            // Описание — переносим вручную по словам
            {
                char line[48];
                const char *p = def->desc;
                float y = dy + 86.0f;
                int rows = 0;

                while (*p && rows < 5)
                {
                    int n = 0, last_space = -1;
                    while (*p && n < 30)
                    {
                        if (*p == ' ') last_space = n;
                        line[n++] = *p++;
                    }
                    if (*p && last_space > 6) { p -= (n - last_space); n = last_space; }
                    line[n] = '\0';

                    thud_draw_text(line, (Vector2){ dx, y }, 17.0f, (Color){ 200, 192, 172, 255 });
                    y += 24.0f;
                    rows++;
                    while (*p == ' ') p++;
                }
            }

            if (def->usable)
                thud_draw_text("E — использовать", (Vector2){ dx, gy + grid_h - 30.0f },
                               17.0f, (Color){ 214, 168, 88, 255 });
        }
        else
        {
            thud_draw_text("обычный предмет", (Vector2){ dx, dy + 80.0f }, 17.0f,
                           (Color){ 150, 144, 128, 255 });
        }
    }

    // --- Сообщение и подсказки -------------------------------------------------
    if (inv->message[0])
        thud_draw_text(inv->message, (Vector2){ px + pad, py + panel_h - 34.0f }, 18.0f,
                       (Color){ 226, 200, 140, 255 });

    {
        const char *hint = "стрелки — выбор     E — использовать     Esc — закрыть";
        Vector2 hm = MeasureTextEx(thud_font(), hint, 16.0f, 1.0f);
        thud_draw_text(hint,
                       (Vector2){ px + panel_w - hm.x - pad, py + panel_h - 34.0f },
                       16.0f, (Color){ 126, 120, 106, 255 });
    }
}

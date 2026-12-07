// =============================================================================
//  t_inventory.c — сумка справа, мышь, меню по ПКМ, простой крафт
// =============================================================================
#include "t_inventory.h"
#include "t_health.h"
#include "t_hud.h"
#include "t_log.h"

// -----------------------------------------------------------------------------
//  Таблица предметов
// -----------------------------------------------------------------------------
//  Одна строчка — один предмет. Порядок: имя, категория, описание,
//  что сказать при использовании, сколько лечит сразу, снимает ли гной,
//  можно ли использовать.
//
//  Травы специально разные: одна лечит, другая бодрит, третья вредит.
// -----------------------------------------------------------------------------
static TItemDef g_defs[] = {
    // --- травы ---------------------------------------------------------------
    { "трава",        TINV_CAT_HERB, "Луговая трава. Горькая, но не вредная: унимает голод и слегка правит здоровье.",
      "поел травы — чуть легче", 5.0f, 0, true, 3 },

    { "полынь",       TINV_CAT_HERB, "Полынь. Серебристая, пахнет горько. Сбивает жар и вытягивает гной из ран.",
      "полынь жжёт во рту, раны очищаются", 0.0f, 1, true, 6 },

    { "белладонна",   TINV_CAT_HERB, "Белладонна. Чёрные ягоды. В малой дозе унимает боль, в большой — калечит.",
      "в глазах потемнело", -12.0f, 0, true, 9 },

    { "крапива",      TINV_CAT_HERB, "Крапива. Жжётся, зато останавливает кровь и придаёт сил.",
      "крапива обожгла язык", 3.0f, 0, true, 4 },

    { "мухомор",      TINV_CAT_HERB, "Мухомор. Красная шляпка в белую крапинку. Есть — плохая идея, но в настойках он силён.",
      "мухомор обжёг горло", -18.0f, 0, true, 7 },

    // --- еда -----------------------------------------------------------------
    { "хлеб",         TINV_CAT_FOOD, "Чёрствый, но съедобный.",
      "съел хлеб", 15.0f, 0, true, 5 },

    // --- лекарства -----------------------------------------------------------
    { "бинт",         TINV_CAT_MED, "Полоска ткани. Урон НЕ лечит — только останавливает гной.",
      "", 0.0f, 0, false, 12 },

    { "настойка",     TINV_CAT_POTION, "Тёмная настойка на спирту. Жжёт и вылечивает.",
      "настойка обожгла горло, стало легче", 45.0f, 1, true, 40 },

    { "спирт",        TINV_CAT_MED, "Спирт. Пить можно, но лучше в дело.",
      "спирт обжёг", 8.0f, 1, true, 10 },

    // --- инструменты и материалы ---------------------------------------------
    { "ключ",         TINV_CAT_TOOL, "Тяжёлый железный ключ. От чего — непонятно.",
      "", 0.0f, 0, false, 0 },

    { "сосуд",        TINV_CAT_TOOL, "Пустой глиняный сосуд. Под настойку.",
      "", 0.0f, 0, false, 8 },

    { "ткань",        TINV_CAT_MATERIAL, "Кусок ткани. Из него выйдет бинт.",
      "", 0.0f, 0, false, 4 },

    { "железо",       TINV_CAT_MATERIAL, "Кусок ржавого железа. На что-нибудь сгодится.",
      "", 0.0f, 0, false, 6 },

    { "палка",        TINV_CAT_MATERIAL, "Кривая сухая палка.",
      "", 0.0f, 0, false, 2 },

    { "верёвка",      TINV_CAT_MATERIAL, "Скрученная из чего-то волокнистого.",
      "", 0.0f, 0, false, 3 },

    { "записка",      TINV_CAT_MISC, "Клочок бумаги с чьим-то почерком.",
      "", 0.0f, 0, false, 0 },
};

static const int g_def_count = T_ARRAY_COUNT(g_defs);

// -----------------------------------------------------------------------------
//  Рецепты крафта
// -----------------------------------------------------------------------------
//  Читается как «что + что = что». Порядок в игре не важен.
//  Логика по заказу: настойка = сосуд + травы + спирт, но у нас пара
//  предметов за раз, поэтому делаем цепочку:
//      сосуд + спирт   = основа настойки
//      основа + полынь = настойка
//  Так это остаётся примитивным, но всё равно требует трёх ингредиентов.
// -----------------------------------------------------------------------------
static TRecipe g_recipes[] = {
    // Бинты: ткань + спирт (спирт обеззараживает)
    { "ткань",  "спирт",  "бинт",      2 },

    // Основа настойки
    { "сосуд",  "спирт",  "основа",    1 },

    // Настойки из основы и травы
    { "основа", "полынь",     "настойка", 1 },
    { "основа", "крапива",    "настойка", 1 },
    { "основа", "мухомор",    "яд",       1 },

    // Простое
    { "палка",  "ткань",  "факел",     1 },
    { "палка",  "железо", "кирка",     1 },
};

static const int g_recipe_count = T_ARRAY_COUNT(g_recipes);

void tinv_init_defs(void)
{
    TLOG_INFO("предметов: %d, рецептов: %d", g_def_count, g_recipe_count);
}

const TItemDef *tinv_def(const char *name)
{
    if (!name) return NULL;
    for (int i = 0; i < g_def_count; i++)
        if (!strcmp(g_defs[i].name, name)) return &g_defs[i];
    return NULL;
}

int tinv_buy_price(const char *name)
{
    const TItemDef *def = tinv_def(name);
    return def ? def->price : 0;
}

int tinv_sell_price(const char *name)
{
    const TItemDef *def = tinv_def(name);
    if (!def || def->price <= 0) return 0;

    // Торговец берёт за полцены — иначе купил-продал был бы вечным двигателем.
    int half = def->price/2;
    return (half < 1) ? 1 : half;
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
        case TINV_CAT_POTION:   return "настойки";
        default:                return "прочее";
    }
}

int tinv_recipe_count(void) { return g_recipe_count; }

const TRecipe *tinv_recipe(int index)
{
    if (index < 0 || index >= g_recipe_count) return NULL;
    return &g_recipes[index];
}

const TRecipe *tinv_find_recipe(const char *a, const char *b)
{
    if (!a || !b) return NULL;

    for (int i = 0; i < g_recipe_count; i++)
    {
        const TRecipe *r = &g_recipes[i];

        if ((!strcmp(r->a, a) && !strcmp(r->b, b)) ||
            (!strcmp(r->a, b) && !strcmp(r->b, a)))
            return r;
    }
    return NULL;
}

// -----------------------------------------------------------------------------
//  Сумка
// -----------------------------------------------------------------------------
void tinv_init(TInventory *inv)
{
    if (!inv) return;
    memset(inv, 0, sizeof(*inv));
    inv->selected = -1;
    inv->hovered = -1;
    inv->holding = -1;
    inv->menu_slot = -1;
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

// «трава», «травы», «любая трава» — это не конкретный предмет, а ЛЮБАЯ
// трава. Нужно заданиям: просят траву — годится полынь, крапива, что угодно.
bool tinv_is_any_herb(const char *name)
{
    if (!name) return false;

    if (!strcmp(name, "трава") || !strcmp(name, "травы")) return true;
    if (!strcmp(name, "любая трава") || !strcmp(name, "любой травы")) return true;

    return false;
}

// Совпадает ли то, что просят, с тем, что есть (с учётом «любой травы»).
bool tinv_name_matches(const char *wanted, const char *have)
{
    if (!wanted || !have) return false;
    if (!strcmp(wanted, have)) return true;

    if (tinv_is_any_herb(wanted))
    {
        // Сначала смотрим в таблицу предметов (полынь, крапива, ...),
        // и только потом — в синонимы категорий.
        const TItemDef *def = tinv_def(have);
        if (def) return def->cat == TINV_CAT_HERB;

        return tinv_category_from_name(have) == TINV_CAT_HERB;
    }

    return false;
}

int tinv_category_from_name(const char *name)
{
    if (!name) return -1;

    // Сравниваем с тем, что показывает tinv_cat_name(). Так список категорий
    // остаётся в одном месте и не разъезжается.
    for (int c = 0; c < TINV_CAT_COUNT; c++)
        if (!strcmp(tinv_cat_name((TInvCategory)c), name)) return c;

    // Синонимы, которые естественно написать в задании
    if (!strcmp(name, "трава") || !strcmp(name, "травы"))  return TINV_CAT_HERB;
    if (!strcmp(name, "деньги"))                            return TINV_CAT_CURRENCY;
    if (!strcmp(name, "лекарство") || !strcmp(name, "лекарства")) return TINV_CAT_MED;
    if (!strcmp(name, "еда"))                               return TINV_CAT_FOOD;
    if (!strcmp(name, "материал") || !strcmp(name, "материалы")) return TINV_CAT_MATERIAL;

    return -1;
}

int tinv_count_group(const TInventory *inv, const char *name)
{
    if (!inv || !name) return 0;

    // Точное имя важнее категории: если в сумке есть предмет «трава»,
    // считаем именно его, а не все травы скопом.
    if (tinv_def(name)) return tinv_count(inv, name);

    int cat = tinv_category_from_name(name);
    if (cat < 0) return tinv_count(inv, name);

    int total = 0;
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        if (inv->slots[i].count <= 0) continue;

        const TItemDef *def = tinv_def(inv->slots[i].name);
        if (!def || (int)def->cat != cat) continue;

        total += inv->slots[i].count;
    }
    return total;
}

bool tinv_consume_group(TInventory *inv, const char *name, int count)
{
    if (!inv || count <= 0) return false;
    if (tinv_count_group(inv, name) < count) return false;

    if (tinv_def(name)) return tinv_consume(inv, name, count);

    int cat = tinv_category_from_name(name);
    if (cat < 0) return tinv_consume(inv, name, count);

    // Списываем по одному, чтобы не задеть «дорогие» травы первыми.
    // Порядок в таблице предметов: обычная трава, полынь, крапива,
    // белладонна, мухомор — то есть сначала самые простые.
    for (int pass = 0; pass < g_def_count && count > 0; pass++)
    {
        const TItemDef *def = &g_defs[pass];
        if ((int)def->cat != cat) continue;

        while (count > 0 && tinv_count(inv, def->name) > 0)
        {
            tinv_add(inv, def->name, -1);
            count--;
        }
    }

    tinv_compact(inv);
    return true;
}

bool tinv_add(TInventory *inv, const char *name, int delta)
{
    if (!inv || !name || !name[0] || delta == 0) return false;

    if (delta > 0)
    {
        // Сначала в уже начатую стопку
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

    while (delta != 0)
    {
        if (delta > 0)
        {
            int idx = -1;
            for (int i = 0; i < TINV_SLOTS; i++)
                if (inv->slots[i].count <= 0) { idx = i; break; }

            if (idx < 0)
            {
                TLOG_WARN("сумка полна: %s x%d не влезло", name, delta);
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

bool tinv_add_money(TInventory *inv, int delta)
{
    if (!inv) return false;
    inv->money += delta;
    if (inv->money < 0) inv->money = 0;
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

    // «В руке» мог съехать вместе с предметом — после уплотнения сбрасываем,
    // чтобы не совместить не то.
    inv->holding = -1;

    if (inv->selected >= TINV_SLOTS) inv->selected = -1;
}

int tinv_free_slots(const TInventory *inv)
{
    if (!inv) return 0;
    return TINV_SLOTS - inv->used;
}

// -----------------------------------------------------------------------------
//  Крафт
// -----------------------------------------------------------------------------
bool tinv_craft(TInventory *inv, const char *a, const char *b,
                char *out_result, int out_cap)
{
    if (out_result && out_cap > 0) out_result[0] = '\0';
    if (!inv || !a || !b) return false;

    const TRecipe *r = tinv_find_recipe(a, b);
    if (!r)
    {
        snprintf(inv->message, sizeof(inv->message), "%s и %s — ничего не выйдет", a, b);
        inv->message_timer = 2.5f;
        return false;
    }

    // Оба ингредиента должны быть в наличии
    if (tinv_count(inv, r->a) < 1 || tinv_count(inv, r->b) < 1)
    {
        snprintf(inv->message, sizeof(inv->message), "не хватает: нужно %s и %s", r->a, r->b);
        inv->message_timer = 2.5f;
        return false;
    }

    tinv_consume(inv, r->a, 1);
    tinv_consume(inv, r->b, 1);
    tinv_compact(inv);

    if (!tinv_add(inv, r->result, r->result_count))
    {
        snprintf(inv->message, sizeof(inv->message), "получилось, но сумка полна!");
        inv->message_timer = 3.0f;
        return false;
    }

    tinv_compact(inv);

    snprintf(inv->message, sizeof(inv->message), "получилось: %s", r->result);
    inv->message_timer = 3.0f;

    if (out_result) snprintf(out_result, out_cap, "%s", r->result);

    TLOG_INFO("крафт: %s + %s = %s", r->a, r->b, r->result);
    return true;
}

// -----------------------------------------------------------------------------
//  Открыть / закрыть
// -----------------------------------------------------------------------------
void tinv_open(TInventory *inv)
{
    if (!inv) return;
    inv->open = true;
    inv->message[0] = '\0';
    inv->message_timer = 0.0f;
    inv->menu_mode = TINV_MENU_NONE;
    inv->menu_slot = -1;
    inv->holding = -1;
    inv->hovered = -1;
}

void tinv_close(TInventory *inv)
{
    if (!inv) return;
    inv->open = false;
    inv->menu_mode = TINV_MENU_NONE;
    inv->holding = -1;
}

// -----------------------------------------------------------------------------
//  Геометрия экрана — одна функция на всех, чтобы клик и отрисовка совпадали
// -----------------------------------------------------------------------------
//  Слоты идут колонкой у правого края: 2 колонки по 6 слотов — компактно и
//  не закрывает середину экрана. Снизу отдельный слот денег.
typedef struct TInvLayout {
    int   cols, rows;
    float cell, gap;
    float x, y;            // левый верхний угол сетки
    float money_y;
    Rectangle rects[TINV_SLOTS];
    Rectangle money_rect;
    Rectangle menu_rect[3];
    int       menu_items;      // 2 или 3 — сколько пунктов реально в меню
} TInvLayout;

static void layout_build(TInvLayout *L, int sw, int sh, bool menu_open, int menu_slot,
                         int menu_items)
{
    memset(L, 0, sizeof(*L));

    L->cols = 2;
    L->rows = (TINV_SLOTS + 1)/2;      // 6 строк на 12 слотов
    L->cell = 54.0f;
    L->gap = 6.0f;

    float grid_w = L->cols*L->cell + (L->cols - 1)*L->gap;
    float grid_h = L->rows*L->cell + (L->rows - 1)*L->gap;

    L->x = (float)sw - grid_w - 18.0f;
    L->y = ((float)sh - grid_h)*0.5f - 30.0f;
    if (L->y < 16.0f) L->y = 16.0f;

    for (int i = 0; i < TINV_SLOTS; i++)
    {
        int col = i % L->cols;
        int row = i / L->cols;

        Rectangle r;
        r.x = L->x + col*(L->cell + L->gap);
        r.y = L->y + row*(L->cell + L->gap);
        r.width = L->cell;
        r.height = L->cell;
        L->rects[i] = r;
    }

    // Слот денег — под сеткой, на всю ширину
    L->money_rect.x = L->x;
    L->money_rect.y = L->y + grid_h + 10.0f;
    L->money_rect.width = grid_w;
    L->money_rect.height = 46.0f;

    // Меню по ПКМ — слева от слота
    if (menu_open && menu_slot >= 0)
    {
        Rectangle s = L->rects[menu_slot];
        float mw = 150.0f, mh = 26.0f;
        L->menu_items = menu_items;

        for (int i = 0; i < 3; i++)
        {
            Rectangle m;
            m.x = s.x - mw - 8.0f;
            m.y = s.y + i*(mh + 2.0f);
            m.width = mw;
            m.height = mh;

            // Не вылезаем за левый край
            if (m.x < 8.0f) m.x = s.x + s.width + 8.0f;

            L->menu_rect[i] = m;
        }
    }
}

// -----------------------------------------------------------------------------
//  Ввод
// -----------------------------------------------------------------------------
// Можно ли предмет «использовать» прямо сейчас.
// Бинт — особый случай: он не «лечит», а перевязывает, но использовать можно.
static bool item_actionable(const char *name)
{
    if (!name || !name[0]) return false;
    if (!strcmp(name, "бинт")) return true;

    const TItemDef *def = tinv_def(name);
    return def && def->usable;
}

static void say(TInventory *inv, const char *text)
{
    snprintf(inv->message, sizeof(inv->message), "%s", text);
    inv->message_timer = 2.5f;
}

static void transfer_money_to_stash(TInventory *inv)
{
    // Заглушка на будущее: обмен/торговля.
    T_UNUSED(inv);
}

static void use_item(TInventory *inv, int slot, THealth *health)
{
    if (slot < 0 || slot >= TINV_SLOTS) return;

    TInvSlot *s = &inv->slots[slot];
    if (s->count <= 0) { say(inv, "пусто"); return; }

    const TItemDef *def = tinv_def(s->name);

    // --- Бинт: это не «лечение», а остановка гноя -----------------------------
    if (!strcmp(s->name, "бинт"))
    {
        if (!health)
        {
            say(inv, "бинт нужно приложить к ране");
            return;
        }

        if (!thealth_needs_bandage(health))
        {
            say(inv, thealth_has_wounds(health) ? "все раны уже перевязаны"
                                                : "ран нет — бинт не нужен");
            return;
        }

        thealth_bandage(health);
        tinv_consume(inv, "бинт", 1);
        tinv_compact(inv);
        say(inv, "рана перевязана — гной остановлен");
        return;
    }

    if (!def || !def->usable)
    {
        say(inv, "это использовать нельзя");
        return;
    }

    // --- Настойки, травы, еда -------------------------------------------------
    if (health)
    {
        if (def->heal < 0.0f)
        {
            thealth_damage(health, -def->heal, 0);
        }
        else if (def->heal > 0.0f)
        {
            if (health->hp >= health->hp_max && def->cure == 0)
            {
                say(inv, "пока не нужно");
                return;
            }
            thealth_heal(health, def->heal);
        }

        if (def->cure)
        {
            int cured = 0;
            for (int i = 0; i < health->wounds; i++)
            {
                if (health->dirt[i] <= 0.05f) continue;
                health->dirt[i] *= 0.35f;
                cured++;
            }
            if (cured) thealth_heal(health, 0.0f);
        }
    }

    tinv_consume(inv, s->name, 1);
    tinv_compact(inv);

    say(inv, def->use_text[0] ? def->use_text : "использовано");
}

bool tinv_input(TInventory *inv, THealth *health)
{
    if (!inv || !inv->open) return false;

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    // Сколько пунктов в меню: у несъедобных предметов нет «использовать».
    int menu_items = 3;
    if (inv->menu_mode == TINV_MENU_ITEM && inv->menu_slot >= 0 &&
        inv->menu_slot < TINV_SLOTS &&
        !item_actionable(inv->slots[inv->menu_slot].name))
        menu_items = 2;

    TInvLayout L;
    layout_build(&L, sw, sh, inv->menu_mode != TINV_MENU_NONE, inv->menu_slot, menu_items);

    Vector2 mouse = GetMousePosition();

    // ---- Закрыть -------------------------------------------------------------
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_I) || IsKeyPressed(KEY_TAB))
    {
        if (inv->menu_mode != TINV_MENU_NONE)
        {
            inv->menu_mode = TINV_MENU_NONE;
            inv->menu_slot = -1;
            return true;
        }
        if (inv->holding >= 0)
        {
            inv->holding = -1;
            say(inv, "отпустил");
            return true;
        }
        tinv_close(inv);
        return false;
    }

    if (inv->message_timer > 0.0f) inv->message_timer -= GetFrameTime();

    // ---- Наведение -----------------------------------------------------------
    inv->hovered = -1;
    for (int i = 0; i < TINV_SLOTS; i++)
        if (CheckCollisionPointRec(mouse, L.rects[i])) { inv->hovered = i; break; }

    // ---- Меню по правой кнопке ----------------------------------------------
    if (inv->menu_mode == TINV_MENU_ITEM)
    {
        for (int i = 0; i < L.menu_items; i++)
        {
            if (!CheckCollisionPointRec(mouse, L.menu_rect[i])) continue;
            inv->menu_choice = i;
            break;
        }

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            int slot = inv->menu_slot;
            int choice = inv->menu_choice;

            inv->menu_mode = TINV_MENU_NONE;
            inv->menu_slot = -1;

            if (slot >= 0 && slot < TINV_SLOTS && inv->slots[slot].count > 0)
            {
                // Если «использовать» скрыт, нулевой пункт — уже «совместить».
                bool can_use = item_actionable(inv->slots[slot].name);
                int kind = can_use ? choice : choice + 1;

                if (kind == 0)
                {
                    use_item(inv, slot, health);
                }
                else if (kind == 1)
                {
                    // «Совместить»: берём предмет в руку
                    inv->holding = slot;
                    snprintf(inv->message, sizeof(inv->message),
                             "%s в руке — кликни второй предмет", inv->slots[slot].name);
                    inv->message_timer = 4.0f;
                }
                else
                {
                    // «Выкинуть»
                    char nm[TINV_NAME_MAX];
                    snprintf(nm, sizeof(nm), "%s", inv->slots[slot].name);
                    inv->slots[slot].count--;
                    tinv_compact(inv);
                    snprintf(inv->message, sizeof(inv->message), "выкинул: %s", nm);
                    inv->message_timer = 2.5f;
                }
            }
            return true;
        }

        // Клик мимо меню — закрыть его
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { inv->menu_mode = TINV_MENU_NONE; inv->menu_slot = -1; }
        return true;
    }

    // ---- ПКМ по слоту: открыть меню -----------------------------------------
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
    {
        if (inv->hovered >= 0 && inv->slots[inv->hovered].count > 0)
        {
            inv->menu_mode = TINV_MENU_ITEM;
            inv->menu_slot = inv->hovered;

            // Курсор ставим на первый реально доступный пункт, иначе
            // подсветка окажется на скрытом «использовать».
            inv->menu_choice = item_actionable(inv->slots[inv->hovered].name) ? 0 : 0;
        }
        return true;
    }

    // ---- ЛКМ: выбрать / совместить ------------------------------------------
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        // Деньги — отдельный слот
        if (CheckCollisionPointRec(mouse, L.money_rect))
        {
            inv->selected = -1;
            transfer_money_to_stash(inv);
            say(inv, "это все твои деньги");
            return true;
        }

        if (inv->hovered < 0) { inv->selected = -1; return true; }

        int slot = inv->hovered;

        if (inv->holding >= 0 && inv->holding != slot)
        {
            // Попытка крафта: то, что в руке + то, что кликнули
            char a[TINV_NAME_MAX], b[TINV_NAME_MAX];
            snprintf(a, sizeof(a), "%s", inv->slots[inv->holding].name);
            snprintf(b, sizeof(b), "%s", inv->slots[slot].name);

            char result[TINV_NAME_MAX];
            if (tinv_craft(inv, a, b, result, sizeof(result)))
            {
                char m[160];
                snprintf(m, sizeof(m), "%s + %s = %s", a, b, result);
                say(inv, m);
            }
            else
            {
                say(inv, "не совмещается");
            }
            inv->holding = -1;
            return true;
        }

        inv->selected = slot;
        return true;
    }

    if (IsKeyPressed(KEY_E) || IsKeyPressed(KEY_ENTER))
    {
        int slot = (inv->selected >= 0) ? inv->selected : inv->hovered;
        use_item(inv, slot, health);
        return true;
    }

    return true;
}

// -----------------------------------------------------------------------------
//  Отрисовка
// -----------------------------------------------------------------------------
static Color slot_icon_color(const TItemDef *def)
{
    if (!def) return (Color){ 150, 145, 128, 255 };

    switch (def->cat)
    {
        case TINV_CAT_HERB:     return (Color){ 110, 150, 82, 255 };
        case TINV_CAT_FOOD:     return (Color){ 190, 150, 88, 255 };
        case TINV_CAT_MED:      return (Color){ 196, 190, 176, 255 };
        case TINV_CAT_CURRENCY: return (Color){ 222, 190, 80, 255 };
        case TINV_CAT_TOOL:     return (Color){ 146, 156, 170, 255 };
        case TINV_CAT_MATERIAL: return (Color){ 144, 116, 92, 255 };
        case TINV_CAT_WEAPON:   return (Color){ 186, 118, 108, 255 };
        case TINV_CAT_POTION:   return (Color){ 120, 88, 148, 255 };
        default:                return (Color){ 150, 145, 128, 255 };
    }
}

void tinv_draw(TInventory *inv)
{
    if (!inv || !inv->open) return;
    if (!thud_font_ready()) return;

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    // Сумка НЕ затемняет всю игру: она висит справа, как на референсе.
    // Лёгкая полоса затемнения только под панелью, чтобы читался текст.
    int menu_items = 3;
    if (inv->menu_mode == TINV_MENU_ITEM && inv->menu_slot >= 0 &&
        inv->menu_slot < TINV_SLOTS &&
        !item_actionable(inv->slots[inv->menu_slot].name))
        menu_items = 2;

    TInvLayout L;
    layout_build(&L, sw, sh, inv->menu_mode != TINV_MENU_NONE, inv->menu_slot, menu_items);

    float panel_w = L.money_rect.width + 22.0f;
    float panel_x = L.x - 11.0f;
    float panel_y = L.y - 34.0f;
    float panel_h = (L.money_rect.y + L.money_rect.height) - panel_y + 10.0f;

    DrawRectangle((int)panel_x, (int)panel_y, (int)panel_w, (int)panel_h,
                  (Color){ 10, 9, 11, 200 });
    DrawRectangleLines((int)panel_x, (int)panel_y, (int)panel_w, (int)panel_h,
                       (Color){ 96, 86, 66, 220 });

    thud_draw_text("СУМКА", (Vector2){ panel_x + 10.0f, panel_y + 8.0f }, 17.0f,
                   (Color){ 206, 178, 120, 255 });

    // ---- Слоты ---------------------------------------------------------------
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        Rectangle r = L.rects[i];
        bool hover = (i == inv->hovered);
        bool selected = (i == inv->selected);
        bool holding = (i == inv->holding);

        Color bg = (Color){ 18, 17, 20, 225 };
        if (hover) bg = (Color){ 34, 31, 26, 235 };
        if (selected) bg = (Color){ 44, 39, 28, 240 };

        DrawRectangleRec(r, bg);

        Color border = (Color){ 74, 68, 56, 220 };
        if (hover) border = (Color){ 150, 132, 96, 255 };
        if (selected) border = (Color){ 214, 178, 110, 255 };
        if (holding) border = (Color){ 120, 180, 120, 255 };

        DrawRectangleLinesEx(r, (holding || selected) ? 2.0f : 1.0f, border);

        const TInvSlot *s = &inv->slots[i];
        if (s->count <= 0) continue;

        const TItemDef *def = tinv_def(s->name);
        Color icon = slot_icon_color(def);

        // Значок. Если есть спрайт предмета — рисуем его (тем же атласом,
        // что и трава в мире); иначе остаётся цветной прямоугольник, чтобы
        // предмет без картинки всё равно был виден.
        Rectangle ic = { r.x + 12.0f, r.y + 8.0f, r.width - 24.0f, r.height - 26.0f };

        Texture2D atlas = thud_item_atlas();
        int seg = thud_item_segment(s->name);

        if (atlas.id > 0 && seg >= 0)
        {
            // Сначала тёмная подложка: светлый пучок на тёмном фоне читается
            DrawRectangleRec(ic, (Color){ 26, 26, 22, 210 });

            Rectangle src = thud_atlas_tile(atlas, seg);

            // Вписываем спрайт в слот, сохраняя пропорции тайла (он квадратный)
            float side = (ic.width < ic.height) ? ic.width : ic.height;
            side *= 0.92f;

            Rectangle dst = { ic.x + (ic.width - side)*0.5f,
                              ic.y + (ic.height - side)*0.5f,
                              side, side };

            DrawTexturePro(atlas, src, dst, (Vector2){ 0, 0 }, 0.0f, WHITE);
            DrawRectangleLinesEx(ic, 1.0f, (Color){ 20, 18, 16, 200 });
        }
        else
        {
            DrawRectangleRec(ic, icon);
            DrawRectangleLinesEx(ic, 1.0f, (Color){ 20, 18, 16, 200 });
        }

        // Название — мелко снизу
        Vector2 nm = MeasureTextEx(thud_font(), s->name, 11.0f, 1.0f);
        thud_draw_text(s->name, (Vector2){ r.x + (r.width - nm.x)*0.5f, r.y + r.height - 14.0f },
                       11.0f, (Color){ 208, 200, 180, 255 });

        // Количество — в левом верхнем углу, как в старых играх
        if (s->count > 1)
        {
            char cnt[16];
            snprintf(cnt, sizeof(cnt), "%d", s->count);
            thud_draw_text(cnt, (Vector2){ r.x + 3.0f, r.y + 1.0f }, 14.0f,
                           (Color){ 240, 224, 168, 255 });
        }
    }

    // ---- Деньги --------------------------------------------------------------
    //  Отдельный слот, но с количеством крупно: иначе непонятно, сколько у
    //  тебя денег вообще.
    Rectangle mr = L.money_rect;
    DrawRectangleRec(mr, (Color){ 30, 26, 16, 230 });
    DrawRectangleLinesEx(mr, 1.0f, (Color){ 168, 138, 70, 235 });

    {
        Texture2D atlas = thud_item_atlas();
        int seg = thud_item_segment("монеты");
        Rectangle ic = { mr.x + 10.0f, mr.y + 11.0f, 24.0f, 24.0f };

        if (atlas.id > 0 && seg >= 0)
            DrawTexturePro(atlas, thud_atlas_tile(atlas, seg), ic, (Vector2){ 0, 0 }, 0.0f, WHITE);
        else
        {
            DrawRectangle((int)ic.x, (int)ic.y, 24, 24, (Color){ 222, 190, 80, 255 });
            DrawRectangleLines((int)ic.x, (int)ic.y, 24, 24, (Color){ 90, 74, 30, 255 });
        }
    }

    thud_draw_text("монеты", (Vector2){ mr.x + 44.0f, mr.y + 6.0f }, 15.0f,
                   (Color){ 186, 170, 130, 255 });

    // Количество — крупно справа
    {
        char amount[32];
        snprintf(amount, sizeof(amount), "%d", inv->money);
        Vector2 am = MeasureTextEx(thud_font(), amount, 24.0f, 1.0f);
        thud_draw_text(amount, (Vector2){ mr.x + mr.width - am.x - 12.0f, mr.y + 10.0f },
                       24.0f, (Color){ 244, 220, 140, 255 });
    }

    // ---- Меню по правой кнопке ----------------------------------------------
    if (inv->menu_mode == TINV_MENU_ITEM)
    {
        bool can_use = (inv->menu_slot >= 0 && inv->menu_slot < TINV_SLOTS)
                     && item_actionable(inv->slots[inv->menu_slot].name);

        const char *labels[3] = { "использовать", "совместить", "выкинуть" };

        for (int i = 0; i < L.menu_items; i++)
        {
            // Если «использовать» нет — сдвигаем подписи
            const char *label = can_use ? labels[i] : labels[i + 1];
            Rectangle m = L.menu_rect[i];

            Color bg = (i == inv->menu_choice) ? (Color){ 52, 46, 32, 245 }
                                               : (Color){ 20, 18, 20, 240 };
            DrawRectangleRec(m, bg);
            DrawRectangleLinesEx(m, 1.0f, (Color){ 130, 116, 84, 230 });

            thud_draw_text(label, (Vector2){ m.x + 10.0f, m.y + 5.0f }, 17.0f,
                           (Color){ 214, 204, 178, 255 });
        }
    }

    // ---- Описание предмета ---------------------------------------------------
    //  Заказчик: «нет описания предметов». Панель висит слева от сумки и
    //  показывает то, на что наведена мышь (или выбранный слот).
    {
        int show = (inv->hovered >= 0) ? inv->hovered : inv->selected;

        if (show >= 0 && show < TINV_SLOTS && inv->slots[show].count > 0)
        {
            const TInvSlot *s2 = &inv->slots[show];
            const TItemDef *def = tinv_def(s2->name);

            float dw = 260.0f;
            float dx = panel_x - dw - 10.0f;
            float dy = L.y - 6.0f;
            if (dx < 10.0f) dx = 10.0f;

            float dh = 176.0f;

            DrawRectangle((int)dx, (int)dy, (int)dw, (int)dh, (Color){ 10, 9, 11, 214 });
            DrawRectangleLines((int)dx, (int)dy, (int)dw, (int)dh,
                               (Color){ 96, 86, 66, 220 });

            // Название
            thud_draw_text(s2->name, (Vector2){ dx + 12.0f, dy + 10.0f }, 20.0f,
                           (Color){ 236, 224, 186, 255 });

            // Категория и количество
            char meta[96];
            if (def)
            {
                snprintf(meta, sizeof(meta), "%s   x%d", tinv_cat_name(def->cat), s2->count);
                thud_draw_text(meta, (Vector2){ dx + 12.0f, dy + 38.0f }, 15.0f,
                               (Color){ 168, 158, 136, 255 });
            }

            // Описание с переносом по словам
            float ty = dy + 62.0f;
            const char *text = def ? def->desc : "Обычный предмет. Ничего особенного.";

            char line[64];
            int rows = 0;
            while (*text && rows < 5)
            {
                int n = 0, last_space = -1;
                while (*text && n < 40)
                {
                    if (*text == ' ') last_space = n;
                    line[n++] = *text++;
                }
                if (*text && last_space > 8) { text -= (n - last_space); n = last_space; }
                line[n] = '\0';

                thud_draw_text(line, (Vector2){ dx + 12.0f, ty }, 15.0f,
                               (Color){ 206, 198, 178, 255 });
                ty += 21.0f;
                rows++;
                while (*text == ' ') text++;
            }

            // Строка про эффект
            if (def && def->usable)
            {
                char eff[96];
                if (def->heal > 0.0f)      snprintf(eff, sizeof(eff), "лечит +%.0f", def->heal);
                else if (def->heal < 0.0f) snprintf(eff, sizeof(eff), "вредит %.0f здоровья", def->heal);
                else                        snprintf(eff, sizeof(eff), "эффекта нет");

                if (def->cure) strncat(eff, ", снимает гной", sizeof(eff) - strlen(eff) - 1);

                thud_draw_text(eff, (Vector2){ dx + 12.0f, dy + dh - 30.0f }, 15.0f,
                               (Color){ 200, 170, 110, 255 });
            }
            else if (!strcmp(s2->name, "бинт"))
            {
                thud_draw_text("перевязывает раны, не лечит",
                               (Vector2){ dx + 12.0f, dy + dh - 30.0f }, 15.0f,
                               (Color){ 200, 170, 110, 255 });
            }
        }
    }

    // ---- Подсказка внизу -----------------------------------------------------
    const char *hint = (inv->holding >= 0)
        ? "клик по второму предмету — совместить    Esc — отпустить"
        : "ПКМ — меню    E — использовать    I — закрыть";

    Vector2 hm = MeasureTextEx(thud_font(), hint, 15.0f, 1.0f);
    thud_draw_text(hint, (Vector2){ (float)sw - hm.x - 22.0f, (float)sh - 28.0f },
                   15.0f, (Color){ 140, 132, 114, 255 });

    // ---- Сообщение (что получилось / не вышло) -------------------------------
    if (inv->message_timer > 0.0f && inv->message[0])
    {
        Vector2 m = MeasureTextEx(thud_font(), inv->message, 17.0f, 1.0f);
        thud_draw_text(inv->message,
                       (Vector2){ (float)sw - m.x - 22.0f, (float)sh - 50.0f },
                       17.0f, (Color){ 234, 206, 150, 255 });
    }
}

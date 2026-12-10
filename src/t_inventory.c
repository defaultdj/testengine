// =============================================================================
//  t_inventory.c — сумка: вещи, стопки, деньги, крафт (без окна)
// =============================================================================
//  Окно, мышь и отрисовка — в t_invui.c; таблица предметов и рецептов —
//  в t_invdata.c. Здесь только состояние сумки и правила: что влезает,
//  сколько лежит, что получится при совмещении. Логику можно проверять
//  без GL, а правка окна не тянет за собой таблицу цен.
// =============================================================================
#include "t_inventory.h"
#include "t_log.h"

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

    // Окно ещё не поставлено: -1 значит «поставить по центру при открытии».
    inv->win_x = -1.0f;
    inv->win_y = -1.0f;
    inv->drag_slot = -1;
    inv->hover_trash = 0;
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
    int defs = tinv_def_count();
    for (int pass = 0; pass < defs && count > 0; pass++)
    {
        const TItemDef *def = tinv_def_at(pass);
        if (!def || (int)def->cat != cat) continue;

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

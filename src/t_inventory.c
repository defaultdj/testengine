// =============================================================================
//  t_inventory.c — сумка справа, мышь, меню по ПКМ, простой крафт
// =============================================================================
#include "t_inventory.h"
#include "t_health.h"
#include "t_hud.h"
#include "t_ui.h"
#include "t_uistate.h"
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

    //  «основа» получается крафтом (сосуд + спирт) и раньше жила только в
    //  рецептах и в списке имён файлов. Строки в таблице не было — значит,
    //  не было ни описания, ни категории, и в сумке она рисовалась тайлом
    //  травы, как «непонятный пучок». Отсюда строка: у неё есть картинка
    //  (item_osnova.png), значит должна быть и подпись.
    { "основа",       TINV_CAT_POTION, "Основа настойки: спирт в сосуде. Сама по себе не годится — нужна трава.",
      "", 0.0f, 0, false, 0 },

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

    // --- то, что получается крафтом ------------------------------------------
    //  Эти три предмета делаются (палка + ткань = факел, основа + мухомор = яд,
    //  палка + железо = кирка) и лежат в сундуках. Их не было в таблице —
    //  а значит, у них не было ни описания, ни иконки, и в сумке они
    //  выглядели чужим тайлом травы. Заодно у них появилось описание.
    { "факел",        TINV_CAT_TOOL, "Палка с тряпкой, пропитанной жиром. Горит долго, света даёт мало.",
      "", 0.0f, 0, false, 0 },

    { "яд",           TINV_CAT_POTION, "Тёмная жижа из мухомора. Не для питья.",
      "", 0.0f, 0, false, 12 },

    { "кирка",        TINV_CAT_TOOL, "Железная кирка на кривой палке. Камень берёт, кирпич — нет.",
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

int tinv_def_count(void) { return g_def_count; }

const TItemDef *tinv_def_at(int index)
{
    if (index < 0 || index >= g_def_count) return NULL;
    return &g_defs[index];
}

// Русское название -> имя файла. Таблицей, а не транслитерацией: файлов
// всё равно конечное число, и «ё» с «й» проще прописать руками, чем
// угадывать, что имел в виду автор файла.
static const struct { const char *ru, *slug; } g_slugs[] = {
    { "трава",      "trava" },
    { "полынь",     "polyn" },
    { "белладонна", "belladonna" },
    { "крапива",    "krapiva" },
    { "мухомор",    "mukhomor" },
    { "хлеб",       "hleb" },
    { "бинт",       "bint" },
    { "настойка",   "nastoyka" },
    { "спирт",      "spirt" },
    { "сосуд",      "sosud" },
    { "основа",     "osnova" },
    { "ключ",       "klyuch" },
    { "ткань",      "tkan" },
    { "железо",     "zhelezo" },
    { "палка",      "palka" },
    { "верёвка",    "veryovka" },
    { "веревка",    "veryovka" },
    { "записка",    "zapiska" },
    { "монеты",     "monety" },
    { "яд",         "yad" },
    { "факел",      "fakel" },
    { "кирка",      "kirka" },
};

bool tinv_file_slug(const char *name, char *out, int out_cap)
{
    if (!name || !name[0] || !out || out_cap <= 0) return false;

    for (int i = 0; i < T_ARRAY_COUNT(g_slugs); i++)
    {
        if (strcmp(name, g_slugs[i].ru)) continue;

        snprintf(out, (size_t)out_cap, "%s", g_slugs[i].slug);
        return true;
    }

    return false;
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
// Попросить звук. Игра проиграет его при следующем кадре.
static void want_sound(TInventory *inv, TInvSound id, int pitch_pct)
{
    if (!inv) return;
    inv->sound_request = (int)id;
    inv->sound_pitch_pct = pitch_pct;
}

int tinv_take_sound(TInventory *inv)
{
    if (!inv) return 0;

    int id = inv->sound_request;
    inv->sound_request = 0;
    return id;
}

// Запомнить позицию окна: и в памяти интерфейса (её сохранят на диск при
// закрытии окна и при выходе), и в самой сумке.
static void remember_position(TInventory *inv, float x, float y)
{
    if (!inv) return;

    inv->win_x = x;
    inv->win_y = y;

    tuistate_set(tuistate(), TUI_WIN_BAG, x, y);
}

// Вернуть окно туда, где оно стояло в прошлый раз.
// Возвращает false, если памяти нет.
static bool restore_position(TInventory *inv)
{
    float x, y;
    if (!tuistate_get(tuistate(), TUI_WIN_BAG, &x, &y)) return false;

    inv->win_x = x;
    inv->win_y = y;
    return true;
}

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
    inv->drag_slot = -1;
    inv->dragging = false;
    inv->hover_trash = 0;
    inv->close_armed = false;

    for (int i = 0; i < TINV_TOAST_MAX; i++)
    {
        inv->toasts[i].t = 0.0f;
        inv->toasts[i].text[0] = '\0';
    }

    // Где стоять: сначала память интерфейса (её пишем на диск), потом —
    // по центру. Позиция не сбрасывается между запусками игры.
    if (!restore_position(inv) && (inv->win_x < 0.0f || inv->win_y < 0.0f))
    {
        inv->win_x = 0.0f;
        inv->win_y = 0.0f;
        tinv_center_window(inv);
    }

    want_sound(inv, TINV_SND_OPEN, 100);

    // Позиция могла испортиться (сменили разрешение игры, свернули окно,
    // утащили за край в прошлой версии). Если окно не видно — возвращаем
    // его на экран, а не оставляем игрока с пустым местом.
    if (!tinv_window_on_screen(inv))
    {
        TLOG_WARN("сумка: окно было вне экрана (%.0f,%.0f) — ставлю по центру",
                  inv->win_x, inv->win_y);
        tinv_center_window(inv);
    }

    Rectangle opened = tinv_window_rect(inv);
    TLOG_DEBUG("сумка открыта: окно %.0f,%.0f %.0fx%.0f, экран %dx%d",
               opened.x, opened.y, opened.width, opened.height,
               GetScreenWidth(), GetScreenHeight());
}

void tinv_close(TInventory *inv)
{
    if (!inv) return;

    // «Сохранение позиции окна после закрытия»: пишем на диск сразу, а не
    // при выходе из игры. Если игру закроют крестиком — позиция уже цела.
    tuistate_set(tuistate(), TUI_WIN_BAG, inv->win_x, inv->win_y);
    tuistate_save(tuistate(), inv->ui_state_path);

    want_sound(inv, TINV_SND_CLOSE, 96);

    inv->open = false;
    inv->menu_mode = TINV_MENU_NONE;
    inv->holding = -1;
    inv->drag_slot = -1;
    inv->dragging = false;
    inv->close_armed = false;
    inv->ask_open = false;
}

// -----------------------------------------------------------------------------
//  Геометрия окна
// -----------------------------------------------------------------------------
//  Окно — настоящий прямоугольник с заголовком, а не «панель у края».
//  Размеры считаем ОТ содержимого и держим в одном месте: клик и отрисовка
//  обязаны видеть одно и то же, иначе после перетаскивания нажатия уезжают.
//
//  Сетка: 2 столбика по 6 слотов. Два столбика — это 12 слотов ровно, и
//  так сумка не растягивается в длинную ленту через пол-экрана.
#define TINV_COLS      2
#define TINV_ROWS      6
#define TINV_CELL      48.0f
#define TINV_GAP       4.0f
#define TINV_PAD       10.0f
#define TINV_TITLE     22.0f
#define TINV_MONEY_H   28.0f
#define TINV_TRASH_H   34.0f

//  Раскладка сверху вниз:
//     заголовок
//     полоса денег  — на всю ширину, сразу под заголовком
//     сетка 2x6
//     мусорка       — на всю ширину, в самом низу
//
//  Раньше деньги и мусорка стояли РЯДОМ в нижнем ряду, и вдвоём не влезали
//  в ширину окна: мусорка вылезала за правый край. Теперь каждый занимает
//  всю ширину, и вопрос «кто шире» исчез.
static void layout_build(Rectangle win, Rectangle *rects, Rectangle *money,
                         Rectangle *trash)
{
    float x0 = win.x + TINV_PAD;
    float inner_w = TINV_COLS*TINV_CELL + (TINV_COLS - 1)*TINV_GAP;

    // --- Деньги: полоса под заголовком ---
    money->x = x0;
    money->y = win.y + TINV_TITLE + TINV_PAD;
    money->width = inner_w;
    money->height = TINV_MONEY_H;

    // --- Сетка слотов ---
    float y0 = money->y + TINV_MONEY_H + TINV_GAP;

    for (int i = 0; i < TINV_SLOTS; i++)
    {
        int col = i / TINV_ROWS;          // сначала заполняем первый столбик
        int row = i % TINV_ROWS;

        rects[i].x = x0 + col*(TINV_CELL + TINV_GAP);
        rects[i].y = y0 + row*(TINV_CELL + TINV_GAP);
        rects[i].width = TINV_CELL;
        rects[i].height = TINV_CELL;
    }

    float grid_h = TINV_ROWS*TINV_CELL + (TINV_ROWS - 1)*TINV_GAP;

    // --- Мусорка: полоса в самом низу окна ---
    trash->x = x0;
    trash->y = y0 + grid_h + TINV_GAP;
    trash->width = inner_w;
    trash->height = TINV_TRASH_H;
}

// Размер окна выводим из сетки, чтобы ничего не задавать дважды.
static void window_size(float *w, float *h)
{
    float grid_w = TINV_COLS*TINV_CELL + (TINV_COLS - 1)*TINV_GAP;
    float grid_h = TINV_ROWS*TINV_CELL + (TINV_ROWS - 1)*TINV_GAP;

    *w = grid_w + TINV_PAD*2;
    *h = TINV_TITLE + TINV_PAD                       // верх
       + TINV_MONEY_H + TINV_GAP                     // деньги
       + grid_h + TINV_GAP                           // сетка
       + TINV_TRASH_H + TINV_PAD;                    // мусорка
}

void tinv_center_window(TInventory *inv)
{
    if (!inv) return;

    float w, h;
    window_size(&w, &h);

    inv->win_x = ((float)GetScreenWidth() - w)*0.5f;
    inv->win_y = ((float)GetScreenHeight() - h)*0.5f;

    if (inv->win_x < 4.0f) inv->win_x = 4.0f;
    if (inv->win_y < 4.0f) inv->win_y = 4.0f;
}

Rectangle tinv_window_rect(TInventory *inv)
{
    Rectangle r = { 0 };

    if (!inv) return r;

    // Ещё не ставили (или открыли впервые в этом запуске) — по центру.
    if (inv->win_x < 0.0f || inv->win_y < 0.0f) tinv_center_window(inv);

    float w, h;
    window_size(&w, &h);

    r.x = inv->win_x;
    r.y = inv->win_y;
    r.width = w;
    r.height = h;

    // Окно держим на экране ЦЕЛИКОМ.
    //
    // Раньше проверялось только «заголовок не ушёл», и окно можно было
    // утащить так, что на экране оставалась одна полоска.
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();

    // Экран может оказаться «нулевым» — например, в первый кадр, пока окно
    // ещё не получило размер, или когда его свернули в трей. Деление и
    // прижатие к нулю тогда дают мусор, который мы бы ЗАПОМНИЛИ и увезли
    // окно за край навсегда. В такой кадр ничего не трогаем.
    if (sw < 16.0f || sh < 16.0f) return r;

    if (r.width  > sw) r.width  = sw;     // окно шире экрана — прижимаем
    if (r.height > sh) r.height = sh;

    if (r.x + r.width  > sw) r.x = sw - r.width;
    if (r.y + r.height > sh) r.y = sh - r.height;
    if (r.x < 0.0f) r.x = 0.0f;
    if (r.y < 0.0f) r.y = 0.0f;

    // Запоминаем подправленное положение, иначе окно будет каждый кадр
    // прилипать к краю и «дрожать».
    inv->win_x = r.x;
    inv->win_y = r.y;

    return r;
}

// Окно вообще видно? Если нет — ставим по центру.
// Это последняя страховка: что бы ни случилось с сохранённой позицией
// (смена разрешения, свёрнутое окно, что-то ещё), сумка обязана найтись.
bool tinv_window_on_screen(TInventory *inv)
{
    if (!inv) return false;

    Rectangle r = tinv_window_rect(inv);
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();

    if (sw < 16.0f || sh < 16.0f) return true;   // не знаем размеров — не трогаем

    // Хотя бы кусок окна с заголовком должен быть виден
    return r.x < sw - 40.0f && r.y < sh - 30.0f &&
           r.x + r.width > 40.0f && r.y + r.height > 30.0f;
}

Rectangle tinv_title_rect(TInventory *inv)
{
    Rectangle w = tinv_window_rect(inv);

    Rectangle t = { w.x, w.y, w.width, TINV_TITLE };
    return t;
}

Rectangle tinv_close_rect(TInventory *inv)
{
    Rectangle w = tinv_window_rect(inv);

    Rectangle c = { w.x + w.width - 19.0f, w.y + 3.0f, 16.0f, 16.0f };
    return c;
}

Rectangle tinv_slot_rect(TInventory *inv, int slot)
{
    Rectangle rects[TINV_SLOTS], money, trash;
    layout_build(tinv_window_rect(inv), rects, &money, &trash);

    if (slot < 0 || slot >= TINV_SLOTS) return (Rectangle){ 0 };
    return rects[slot];
}

Rectangle tinv_money_rect(TInventory *inv)
{
    Rectangle rects[TINV_SLOTS], money, trash;
    layout_build(tinv_window_rect(inv), rects, &money, &trash);
    return money;
}

Rectangle tinv_trash_rect(TInventory *inv)
{
    Rectangle rects[TINV_SLOTS], money, trash;
    layout_build(tinv_window_rect(inv), rects, &money, &trash);
    return trash;
}

int tinv_hit_slot(TInventory *inv, Vector2 point)
{
    Rectangle rects[TINV_SLOTS], money, trash;
    layout_build(tinv_window_rect(inv), rects, &money, &trash);

    for (int i = 0; i < TINV_SLOTS; i++)
        if (CheckCollisionPointRec(point, rects[i])) return i;

    if (CheckCollisionPointRec(point, money)) return TINV_HIT_MONEY;
    if (CheckCollisionPointRec(point, trash)) return TINV_HIT_TRASH;

    return -1;
}

// -----------------------------------------------------------------------------
//  Перетаскивание предметов
// -----------------------------------------------------------------------------
bool tinv_swap_slots(TInventory *inv, int a, int b)
{
    if (!inv) return false;
    if (a < 0 || a >= TINV_SLOTS || b < 0 || b >= TINV_SLOTS) return false;
    if (a == b) return false;

    TInvSlot tmp = inv->slots[a];
    inv->slots[a] = inv->slots[b];
    inv->slots[b] = tmp;

    return true;
}

bool tinv_drop_slot(TInventory *inv, int slot)
{
    if (!inv) return false;
    if (slot < 0 || slot >= TINV_SLOTS) return false;
    if (inv->slots[slot].count <= 0) return false;

    inv->slots[slot].count--;

    // Слот опустел — чистим имя, иначе останется «призрак» предмета.
    if (inv->slots[slot].count <= 0)
    {
        inv->slots[slot].count = 0;
        inv->slots[slot].name[0] = '\0';
    }

    tinv_compact(inv);
    return true;
}

// Показ сообщения: строка внизу окна + жёлтая всплывающая надпись.
// Объявлена заранее: её зовут и окно вопроса, и само сумка.
static void say(TInventory *inv, const char *text);

// -----------------------------------------------------------------------------
//  Окно «сколько выбросить»
// -----------------------------------------------------------------------------
//  Стопка из 12 трав: тащишь в мусорку — и что, все 12? Молча выбрасывать
//  такое нельзя. Поэтому сначала маленькое окно с ползунком: сколько.
//
//  Окно модальное: пока оно на экране, сумка мышь не обрабатывает. Иначе
//  случайное движение под окном перетаскивало бы вещи.
#define TINV_ASK_W      260.0f
#define TINV_ASK_H      132.0f

// -----------------------------------------------------------------------------
//  Всплывающие надписи
// -----------------------------------------------------------------------------
void tinv_toast(TInventory *inv, const char *text)
{
    if (!inv || !text || !text[0]) return;

    // Ищем свободное место. Если все заняты — переиспользуем самое старое,
    // чтобы на экране не копилась очередь из двадцати строк.
    int slot = -1;

    for (int i = 0; i < TINV_TOAST_MAX; i++)
        if (inv->toasts[i].t <= 0.0f) { slot = i; break; }

    if (slot < 0)
    {
        float oldest = 2.0f;
        for (int i = 0; i < TINV_TOAST_MAX; i++)
            if (inv->toasts[i].t < oldest) { oldest = inv->toasts[i].t; slot = i; }
    }

    if (slot < 0) slot = 0;

    TInvToast *tt = &inv->toasts[slot];
    snprintf(tt->text, sizeof(tt->text), "%s", text);
    tt->t = 1.0f;
    tt->rise = 0.0f;

    // Наклон как в песочнице: каждая следующая строка под своим углом,
    // чтобы столбик надписей не выглядел линеечкой.
    static const float angles[TINV_TOAST_MAX] = { -12.0f, -9.0f, -15.0f, -11.0f };
    tt->angle = angles[slot % TINV_TOAST_MAX];

    // Появляемся у окна: справа, чуть выше середины. Если места нет — слева.
    Rectangle w = tinv_window_rect(inv);

    float tw = 0.0f;
    if (thud_font_ready()) tw = MeasureTextEx(thud_font(), tt->text, 14.0f, 1.0f).x;

    float x = w.x + w.width + 14.0f;
    float y = w.y + 40.0f + (float)slot*20.0f;

    if (x + tw > (float)GetScreenWidth() - 8.0f) x = w.x - tw - 14.0f;
    if (x < 6.0f) x = 6.0f;

    tt->pos = (Vector2){ x, y };
}

void tinv_toasts_update(TInventory *inv, float dt)
{
    if (!inv) return;

    for (int i = 0; i < TINV_TOAST_MAX; i++)
    {
        if (inv->toasts[i].t <= 0.0f) continue;

        inv->toasts[i].t -= dt/2.2f;
        if (inv->toasts[i].t < 0.0f) inv->toasts[i].t = 0.0f;

        // Улетает вверх, замедляясь: 22 точки за всю жизнь.
        inv->toasts[i].rise = (1.0f - inv->toasts[i].t) * 22.0f;
    }
}


bool tinv_ask_is_open(const TInventory *inv)
{
    return inv && inv->ask_open;
}

Rectangle tinv_ask_rect(TInventory *inv)
{
    Rectangle w = tinv_window_rect(inv);

    // По центру экрана: это вопрос, а не часть сумки.
    Rectangle r;
    r.width = TINV_ASK_W;
    r.height = TINV_ASK_H;
    r.x = ((float)GetScreenWidth() - r.width)*0.5f;
    r.y = ((float)GetScreenHeight() - r.height)*0.5f;

    // Но если сумка рядом — не перекрываем её середину
    if (r.x > w.x && r.x < w.x + w.width) r.x = w.x + w.width + 8.0f;
    if (r.x + r.width > (float)GetScreenWidth() - 4.0f)
        r.x = (float)GetScreenWidth() - r.width - 4.0f;
    if (r.x < 4.0f) r.x = 4.0f;

    return r;
}

Rectangle tinv_ask_track(TInventory *inv)
{
    Rectangle r = tinv_ask_rect(inv);

    Rectangle t;
    t.x = r.x + 14.0f;
    t.y = r.y + 62.0f;
    t.width = r.width - 28.0f;
    t.height = 14.0f;
    return t;
}

static Rectangle ask_button(TInventory *inv, bool ok)
{
    Rectangle r = tinv_ask_rect(inv);

    Rectangle b;
    b.width = 92.0f;
    b.height = 24.0f;
    b.y = r.y + r.height - 34.0f;
    b.x = ok ? (r.x + r.width - b.width - 12.0f)
             : (r.x + 12.0f);
    return b;
}

Rectangle tinv_ask_ok(TInventory *inv) { return ask_button(inv, true); }
Rectangle tinv_ask_cancel_btn(TInventory *inv) { return ask_button(inv, false); }

int tinv_ask_value_at(TInventory *inv, float mouse_x)
{
    if (!inv || inv->ask_slot < 0 || inv->ask_slot >= TINV_SLOTS) return 1;

    int max = inv->slots[inv->ask_slot].count;
    if (max <= 0) return 1;

    Rectangle t = tinv_ask_track(inv);

    float k = (mouse_x - t.x)/t.width;
    if (k < 0.0f) k = 0.0f;
    if (k > 1.0f) k = 1.0f;

    int v = 1 + (int)(k*(float)(max - 1) + 0.5f);
    if (v < 1) v = 1;
    if (v > max) v = max;

    return v;
}

void tinv_ask_set_value(TInventory *inv, int value)
{
    if (!inv || inv->ask_slot < 0 || inv->ask_slot >= TINV_SLOTS) return;

    int max = inv->slots[inv->ask_slot].count;

    if (value < 1) value = 1;
    if (value > max) value = max;

    if (value != inv->ask_value) want_sound(inv, TINV_SND_TICK, 110);

    inv->ask_value = value;
}

void tinv_ask_cancel(TInventory *inv)
{
    if (!inv) return;

    if (inv->ask_open) want_sound(inv, TINV_SND_CLOSE, 110);

    inv->ask_open = false;
    inv->ask_slot = -1;
    inv->ask_value = 1;
    inv->ask_dragging = false;
}

bool tinv_ask_confirm(TInventory *inv)
{
    if (!inv || !inv->ask_open) return false;

    int slot = inv->ask_slot;
    if (slot < 0 || slot >= TINV_SLOTS) { tinv_ask_cancel(inv); return false; }

    int want = inv->ask_value;
    int have = inv->slots[slot].count;

    if (want < 1) want = 1;
    if (want > have) want = have;

    char nm[TINV_NAME_MAX];
    snprintf(nm, sizeof(nm), "%s", inv->slots[slot].name);

    for (int i = 0; i < want; i++) tinv_drop_slot(inv, slot);

    inv->ask_open = false;
    inv->ask_slot = -1;
    inv->ask_value = 1;
    inv->ask_dragging = false;

    // Звук падения — как у настоящей вещи на пол. Чем больше выбросили,
    // тем ниже и тяжелее: 12 трав звучат не так, как одна.
    want_sound(inv, TINV_SND_DROP, want > 5 ? 88 : (want > 1 ? 96 : 104));

    {
        char msg[128];
        snprintf(msg, sizeof(msg), "выбросил: %s x%d", nm, want);
        say(inv, msg);
    }

    return true;
}

void tinv_ask_drop(TInventory *inv, int slot)
{
    if (!inv || slot < 0 || slot >= TINV_SLOTS) return;
    if (inv->slots[slot].count <= 0) return;

    // Один предмет — не о чем спрашивать: выбрасываем сразу.
    if (inv->slots[slot].count == 1)
    {
        char nm[TINV_NAME_MAX];
        snprintf(nm, sizeof(nm), "%s", inv->slots[slot].name);

        tinv_drop_slot(inv, slot);
        want_sound(inv, TINV_SND_DROP, 104);

        char msg[128];
        snprintf(msg, sizeof(msg), "выбросил: %s", nm);
        say(inv, msg);
        return;
    }

    inv->ask_open = true;
    inv->ask_slot = slot;
    inv->ask_value = 1;
    inv->ask_dragging = false;

    // Только тихий щелчок «окошко появилось». Никакого стука падения:
    // вещь ещё НЕ выброшена — её только собираются выбросить. Раньше здесь
    // играл звук открытия сумки (глухой удар), и он звучал ровно в момент
    // «бросил в мусорку», то есть опережал само выбрасывание.
    want_sound(inv, TINV_SND_TICK, 118);
}

// Ввод в модальном окне. Возвращает true, если событие съедено (сумка
// тогда ничего не делает).
static bool ask_input(TInventory *inv)
{
    if (!inv || !inv->ask_open) return false;

    Vector2 mouse = GetMousePosition();
    Rectangle r = tinv_ask_rect(inv);

    // Клик мимо окна — отмена: так ведут себя модальные окна в системе.
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(mouse, r))
    {
        tinv_ask_cancel(inv);
        return true;
    }

    if (IsKeyPressed(KEY_ESCAPE))
    {
        tinv_ask_cancel(inv);
        return true;
    }

    if (IsKeyPressed(KEY_ENTER))
    {
        tinv_ask_confirm(inv);
        return true;
    }

    // Крестик окна вопроса
    {
        Rectangle close = { r.x + r.width - 19.0f, r.y + 3.0f, 16.0f, 16.0f };
        if (CheckCollisionPointRec(mouse, close) && IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        {
            tinv_ask_cancel(inv);
            return true;
        }
    }

    // Кнопки
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (CheckCollisionPointRec(mouse, tinv_ask_ok(inv)))
        {
            tinv_ask_confirm(inv);
            return true;
        }

        if (CheckCollisionPointRec(mouse, tinv_ask_cancel_btn(inv)))
        {
            tinv_ask_cancel(inv);
            return true;
        }

        // Схватили ползунок или жёлоб
        Rectangle t = tinv_ask_track(inv);
        Rectangle grab = { t.x, t.y - 6.0f, t.width, t.height + 12.0f };

        if (CheckCollisionPointRec(mouse, grab))
        {
            inv->ask_dragging = true;
            tinv_ask_set_value(inv, tinv_ask_value_at(inv, mouse.x));
            return true;
        }
    }

    if (inv->ask_dragging)
    {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        {
            tinv_ask_set_value(inv, tinv_ask_value_at(inv, mouse.x));
        }
        else
        {
            inv->ask_dragging = false;
        }
        return true;
    }

    // Стрелки — по одному. Медленно, зато точно.
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_UP))
    {
        tinv_ask_set_value(inv, inv->ask_value + 1);
        return true;
    }

    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_DOWN))
    {
        tinv_ask_set_value(inv, inv->ask_value - 1);
        return true;
    }

    return true;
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

// -----------------------------------------------------------------------------
//  Сообщения
// -----------------------------------------------------------------------------
static void say(TInventory *inv, const char *text)
{
    // Только жёлтая надпись у окна. Раньше сообщение дублировалось: та же
    // строка висела ещё и внизу окна, и текст наезжал сам на себя.
    snprintf(inv->message, sizeof(inv->message), "%s", text);
    inv->message_timer = 0.0f;      // строка внизу окна больше не нужна

    tinv_toast(inv, text);
}

// true — предмет действительно подействовал (и был потрачен);
// false — ничего не произошло, предмет остался в сумке.
static bool use_item(TInventory *inv, int slot, THealth *health)
{
    if (slot < 0 || slot >= TINV_SLOTS) return false;

    TInvSlot *s = &inv->slots[slot];
    if (s->count <= 0) { say(inv, "пусто"); return false; }

    const TItemDef *def = tinv_def(s->name);

    // --- Бинт: это не «лечение», а остановка гноя -----------------------------
    if (!strcmp(s->name, "бинт"))
    {
        if (!health)
        {
            say(inv, "бинт нужно приложить к ране");
            return false;
        }

        if (!thealth_needs_bandage(health))
        {
            say(inv, thealth_has_wounds(health) ? "все раны уже перевязаны"
                                                : "ран нет — бинт не нужен");
            return false;
        }

        thealth_bandage(health);
        tinv_consume(inv, "бинт", 1);
        tinv_compact(inv);
        say(inv, "рана перевязана — гной остановлен");
        return true;
    }

    if (!def || !def->usable)
    {
        say(inv, "это использовать нельзя");
        return false;
    }

    // --- Настойки, травы, еда -------------------------------------------------
    //
    //  Почему «всё или ничего»: раньше проверка «пока не нужно» смотрела ТОЛЬКО
    //  на здоровье, и полынь с настойкой тратились впустую — здоровье полное,
    //  но раны есть, а предмет всё равно съедался (и наоборот: ран нет, а
    //  настойка расходовалась ради нуля). Теперь считаем, будет ли эффект
    //  вообще, и если нет — не тратим.
    if (health)
    {
        // Сколько гноя уберём: cure = 1 снимает 65% грязи с каждой раны.
        int curable = 0;
        if (def->cure > 0)
        {
            for (int i = 0; i < health->wounds; i++)
                if (health->dirt[i] > 0.05f) curable++;
        }

        bool will_heal  = (def->heal > 0.0f) && (health->hp < health->hp_max);
        bool will_cure  = (curable > 0);

        if (def->heal >= 0.0f && !will_cure && !will_heal)
        {
            say(inv, health->hp >= health->hp_max ? "пока не нужно" : "не подействует");
            return false;
        }

        // Вредное (белладонна, мухомор) есть можно всегда: это выбор игрока,
        // и проверка «пока не нужно» к нему не относится.
        if (def->heal < 0.0f)
        {
            // Ядовитые травы оставляют рану: порез на языке, ожог горла.
            // Без этого раны в игре было НЕОТКУДА взять — thealth_damage
            // вызывался только здесь и всегда с wounds_add = 0, поэтому
            // бинт и «гной» были мёртвым кодом.
            thealth_damage(health, -def->heal, 1);
        }
        else if (def->heal > 0.0f)
        {
            thealth_heal(health, def->heal);
        }

        if (will_cure)
            thealth_cure(health, 0.35f);
    }

    tinv_consume(inv, s->name, 1);
    tinv_compact(inv);

    say(inv, def->use_text[0] ? def->use_text : "использовано");
    return true;
}

// Использовать предмет из слота (то же, что E по выбранной клетке).
// Возвращает false, если предмета нет или он сейчас бесполезен: в этом
// случае он НЕ тратится.
bool tinv_use(TInventory *inv, int slot, THealth *health)
{
    if (!inv) return false;
    return use_item(inv, slot, health);
}

// Меню по правой кнопке: сколько в нём пунктов.
//
// «Выкинуть» отсюда убрано: в окне есть слот мусорки, и он делает то же
// самое нагляднее. Два пункта — «использовать» и «совместить»; у вещей,
// которые нельзя использовать, остаётся только «совместить».
static int menu_item_count(TInventory *inv)
{
    if (inv->menu_mode != TINV_MENU_ITEM) return 0;
    if (inv->menu_slot < 0 || inv->menu_slot >= TINV_SLOTS) return 0;
    if (inv->slots[inv->menu_slot].count <= 0) return 0;

    return item_actionable(inv->slots[inv->menu_slot].name) ? 2 : 1;
}

static Rectangle menu_rect(TInventory *inv, int index)
{
    Rectangle s = tinv_slot_rect(inv, inv->menu_slot);

    float mw = 150.0f, mh = 24.0f;

    Rectangle m;
    m.x = s.x + s.width + 6.0f;
    m.y = s.y + index*(mh + 2.0f);
    m.width = mw;
    m.height = mh;

    // У правого края экрана меню развернётся влево, чтобы не уехать за край
    if (m.x + mw > (float)GetScreenWidth() - 4.0f)
        m.x = s.x - mw - 6.0f;

    return m;
}

bool tinv_input(TInventory *inv, THealth *health)
{
    if (!inv || !inv->open) return false;

    Vector2 mouse = GetMousePosition();
    Rectangle win = tinv_window_rect(inv);

    // ---- Модальное окно «сколько выбросить» ----------------------------------
    //  Пока оно на экране, сумка не реагирует на мышь вообще: иначе
    //  случайное движение под окном перетаскивало бы вещи.
    if (inv->ask_open) return ask_input(inv);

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

    // ---- Крестик в заголовке -------------------------------------------------
    //  Жмём и отпускаем ВНУТРИ квадратика. Раньше хватало отпускания над
    //  ним, и окно закрывалось случайно: тащишь окно, оно упирается в край
    //  экрана, курсор уезжает относительно окна — и попадает на крестик.
    {
        bool over = CheckCollisionPointRec(mouse, tinv_close_rect(inv));

        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) inv->close_armed = true;

        if (inv->close_armed && IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        {
            inv->close_armed = false;

            if (over)
            {
                tinv_close(inv);
                return false;
            }
        }

        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !over) inv->close_armed = false;
    }

    if (inv->message_timer > 0.0f) inv->message_timer -= GetFrameTime();
    tinv_toasts_update(inv, GetFrameTime());

    // Сдвиг окна, если его тащат за заголовок
    inv->win_x = win.x;
    inv->win_y = win.y;

    // ---- Перетаскивание окна за заголовок ------------------------------------
    if (inv->dragging)
    {
        remember_position(inv, mouse.x - inv->drag_dx, mouse.y - inv->drag_dy);

        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        {
            inv->dragging = false;

            // Отпустили окно — сразу записали, где оно теперь.
            tuistate_save(tuistate(), inv->ui_state_path);
        }

        // Пока тащим окно, со слотами ничего не делаем
        return true;
    }

    if (CheckCollisionPointRec(mouse, tinv_title_rect(inv)) &&
        !CheckCollisionPointRec(mouse, tinv_close_rect(inv)) &&
        IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        inv->dragging = true;
        inv->drag_dx = mouse.x - inv->win_x;
        inv->drag_dy = mouse.y - inv->win_y;
        return true;
    }

    // ---- Наведение -----------------------------------------------------------
    int hit = tinv_hit_slot(inv, mouse);

    inv->hovered = (hit >= 0) ? hit : -1;
    inv->hover_trash = (hit == TINV_HIT_TRASH) ? 1 : 0;

    // ---- Меню по правой кнопке ----------------------------------------------
    if (inv->menu_mode == TINV_MENU_ITEM)
    {
        int items = menu_item_count(inv);

        for (int i = 0; i < items; i++)
        {
            if (!CheckCollisionPointRec(mouse, menu_rect(inv, i))) continue;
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
                bool can_use = item_actionable(inv->slots[slot].name);
                int kind = can_use ? choice : choice + 1;

                if (kind == 0)
                {
                    use_item(inv, slot, health);
                }
                else
                {
                    inv->holding = slot;
                    snprintf(inv->message, sizeof(inv->message),
                             "%s в руке — кликни второй предмет", inv->slots[slot].name);
                    inv->message_timer = 4.0f;
                }
            }
            return true;
        }

        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
        {
            inv->menu_mode = TINV_MENU_NONE;
            inv->menu_slot = -1;
        }
        return true;
    }

    // ---- ПКМ по слоту: открыть меню -----------------------------------------
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
    {
        if (inv->hovered >= 0 && inv->slots[inv->hovered].count > 0)
        {
            inv->menu_mode = TINV_MENU_ITEM;
            inv->menu_slot = inv->hovered;
            inv->menu_choice = 0;
        }
        return true;
    }

    // ---- Перетаскивание предмета --------------------------------------------
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        // Потащили предмет из слота
        if (inv->hovered >= 0 && inv->slots[inv->hovered].count > 0)
        {
            inv->drag_slot = inv->hovered;
            inv->drag_from = mouse;
            inv->selected = inv->hovered;
            return true;
        }

        if (hit == TINV_HIT_MONEY)
        {
            inv->selected = -1;
            say(inv, "это все твои деньги");
            return true;
        }

        // Клик по пустому месту окна — снять выбор
        if (CheckCollisionPointRec(mouse, win)) { inv->selected = -1; return true; }

        return true;
    }

    // ---- Отпустили кнопку: куда положили предмет ----------------------------
    if (inv->drag_slot >= 0 && IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
    {
        int from = inv->drag_slot;
        inv->drag_slot = -1;

        int to = tinv_hit_slot(inv, mouse);

        if (to == from) return true;          // щелчок без переноса

        if (to == TINV_HIT_TRASH)
        {
            // Больше одного — сначала спросим, сколько.
            tinv_ask_drop(inv, from);
            return true;
        }

        if (to >= 0 && to < TINV_SLOTS)
        {
            // На слот с тем же предметом и есть место в стопке — ссыпаем.
            const char *a = inv->slots[from].name;
            const char *b = inv->slots[to].name;

            if (b[0] && !strcmp(a, b) && inv->slots[to].count < TINV_STACK)
            {
                int room = TINV_STACK - inv->slots[to].count;
                int move = (inv->slots[from].count < room) ? inv->slots[from].count : room;

                inv->slots[to].count += move;
                inv->slots[from].count -= move;
                if (inv->slots[from].count <= 0)
                {
                    inv->slots[from].count = 0;
                    inv->slots[from].name[0] = '\0';
                }
                tinv_compact(inv);
                return true;
            }

            tinv_swap_slots(inv, from, to);
            return true;
        }

        // Отпустили мимо слотов — предмет остаётся, где был (не теряем вещи
        // от случайного движения мыши).
        return true;
    }

    // ---- E: использовать выбранное ------------------------------------------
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

// Значок предмета внутри прямоугольника: спрайт из атласа, иначе цветной
// прямоугольник. Одна функция на слоты и на «предмет под курсором».
static void draw_item_icon(const char *name, Rectangle box)
{
    if (!name || !name[0]) return;

    const TItemDef *def = tinv_def(name);

    Texture2D atlas = thud_item_atlas();
    int seg = thud_item_segment(name);

    if (atlas.id > 0 && seg >= 0)
    {
        // Иконка занимает 72% клетки, а не 92%: в тайле картинка уже
        // вписана по большей стороне, и у высоких предметов (настойка,
        // записка) верх упирался в рамку слота. Плюс 8% отступа —
        // и клетка читается как клетка, а не как сплошная картинка.
        float side = (box.width < box.height) ? box.width : box.height;
        side *= 0.72f;

        Rectangle dst = { box.x + (box.width - side)*0.5f,
                          box.y + (box.height - side)*0.5f,
                          side, side };

        DrawTexturePro(atlas, thud_atlas_tile(atlas, seg), dst,
                       (Vector2){ 0, 0 }, 0.0f, WHITE);
        return;
    }

    Rectangle ic = { box.x + 4.0f, box.y + 4.0f, box.width - 8.0f, box.height - 8.0f };
    DrawRectangleRec(ic, slot_icon_color(def));
    tui_border(ic, (Color){ 20, 18, 16, 220 });
}

// Высота панели описания и сколько строк текста реально влезает.
//
//  Считается ИЗ ТЕКСТА, а не берётся фиксированной: раньше панель была
//  250x170 и длинное описание обрезалось. Если описание не влезает в
//  экран, высота упирается в экран и *max_lines > 0 — тогда рисуется
//  многоточие.
//
//  Вынесено из tinv_draw ради автотеста: проверить «панель растёт от
//  текста» можно только по числам, а рисование в тестовой сборке
//  выключено.
TInvDescLayout tinv_desc_layout(const char *desc, const char *eff,
                                bool has_meta, float screen_h)
{
    const float pad     = 10.0f;
    const float dw      = 250.0f;
    const float text_w  = dw - pad*2.0f;
    const float size_nm = 17.0f;
    const float size_tx = 12.0f;
    const float gap     = 4.0f;

    TUiTextFit fit = tui_measure_wrapped(desc ? desc : "", size_tx, gap, text_w);

    float meta_h = has_meta ? 16.0f : 0.0f;
    float eff_h  = (eff && eff[0]) ? (size_tx + 8.0f) : 0.0f;

    // Заголовок окна (26) + название (size_nm+8) + meta + текст + эффект + отступы
    float fixed = 26.0f + pad + size_nm + 8.0f + meta_h + 6.0f + eff_h + pad;

    TInvDescLayout out;
    out.width     = dw;
    out.height    = fixed + fit.height;
    out.max_lines = 0;

    float max_dh = screen_h - 20.0f;

    if (out.height > max_dh)
    {
        float room = max_dh - fixed;
        out.max_lines = (int)(room/(size_tx + gap));
        if (out.max_lines < 1) out.max_lines = 1;
        out.height = max_dh;
    }

    return out;
}

void tinv_draw(TInventory *inv)
{
    if (!inv || !inv->open) return;
    if (!thud_font_ready()) return;

    const TUiTheme *t = tui_theme();

    Rectangle win = tinv_window_rect(inv);

    // ---- Окно ---------------------------------------------------------------
    TUiWindow W = tui_window(win, "СУМКА", true);
    tui_close_hover(W);

    Rectangle rects[TINV_SLOTS], money, trash;
    layout_build(win, rects, &money, &trash);

    // ---- Слоты ---------------------------------------------------------------
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        Rectangle r = rects[i];

        tui_sunken(r);

        bool hover = (i == inv->hovered);
        bool selected = (i == inv->selected);

        // Подсветка: выбранный слот горит янтарным, подсвеченный — тускло.
        if (selected)
            tui_border(r, t->accent);
        else if (hover)
            tui_border(r, (Color){ 120, 106, 78, 255 });

        const TInvSlot *s = &inv->slots[i];

        // Пока предмет тащат, в его слоте ничего не рисуем — он «в руке».
        if (s->count <= 0 || i == inv->drag_slot) continue;

        Rectangle box = { r.x + 4.0f, r.y + 4.0f, r.width - 8.0f, r.height - 18.0f };
        draw_item_icon(s->name, box);

        // Название в слоте НЕ пишем: его всё равно не прочитать в 48 точках,
        // а название и описание показывает панель рядом с окном.

        // Количество — в правом нижнем углу, как счётчик
        if (s->count > 1)
        {
            char cnt[16];
            snprintf(cnt, sizeof(cnt), "%d", s->count);
            Vector2 cm = MeasureTextEx(thud_font(), cnt, 12.0f, 1.0f);

            tui_text(cnt, (Vector2){ r.x + r.width - cm.x - 3.0f, r.y + 2.0f },
                     12.0f, (Color){ 240, 224, 168, 255 });
        }
    }

    // ---- Деньги: полоса под заголовком --------------------------------------
    tui_sunken(money);
    tui_border(money, (Color){ 96, 82, 46, 255 });

    draw_item_icon("монеты", (Rectangle){ money.x + 4.0f, money.y + 4.0f, 20.0f, 20.0f });

    tui_text("монеты", (Vector2){ money.x + 28.0f, money.y + 7.0f }, 12.0f,
             (Color){ 168, 158, 138, 255 });

    {
        char amount[32];
        snprintf(amount, sizeof(amount), "%d", inv->money);

        Vector2 am = MeasureTextEx(thud_font(), amount, 16.0f, 1.0f);
        tui_text(amount,
                 (Vector2){ money.x + money.width - am.x - 6.0f,
                            money.y + (money.height - am.y)*0.5f },
                 16.0f, (Color){ 236, 210, 132, 255 });
    }

    // ---- Мусорка: полоса в самом низу ---------------------------------------
    tui_sunken(trash);

    if (inv->hover_trash) tui_border(trash, (Color){ 168, 86, 64, 255 });

    {
        // Значок мусорки: три полоски и крышка. Рисуем кодом, чтобы не
        // тянуть ещё один PNG ради двадцати пикселей. Значок слева,
        // подпись справа — полоса во всю ширину окна, ничего не вылезает.
        Color c = inv->hover_trash ? (Color){ 196, 108, 80, 255 }
                                   : (Color){ 118, 110, 96, 255 };

        float bx = trash.x + 7.0f;
        float by = trash.y + 12.0f;

        DrawRectangle((int)bx, (int)(by - 3), 18, 2, c);        // крышка
        DrawRectangle((int)bx + 6, (int)(by - 6), 6, 2, c);     // ручка

        for (int i = 0; i < 3; i++)
            DrawRectangle((int)bx + 2 + i*6, (int)by, 3, 13, c);

        tui_text("мусорка", (Vector2){ trash.x + 32.0f, trash.y + 8.0f }, 12.0f,
                 inv->hover_trash ? (Color){ 208, 150, 120, 255 }
                                  : (Color){ 168, 158, 140, 255 });
    }

    // ---- Предмет под курсором (тащим) ---------------------------------------
    if (inv->drag_slot >= 0 && inv->drag_slot < TINV_SLOTS &&
        inv->slots[inv->drag_slot].count > 0)
    {
        Vector2 m = GetMousePosition();

        // Полупрозрачный значок — видно, что это «в руке», а не лежит в слоте
        Rectangle box = { m.x - 17.0f, m.y - 17.0f, 34.0f, 34.0f };
        draw_item_icon(inv->slots[inv->drag_slot].name, box);

        DrawRectangleLinesEx(box, 1.0f, (Color){ 220, 190, 120, 180 });
    }

    // ---- Описание предмета ---------------------------------------------------
    //  Заказчик: «у каждого предмета должно быть описание» + «не весь текст
    //  в подсказку влезает».
    //
    //  Раньше панель была фиксированного размера 250x170 и текст резался,
    //  не влезая. Теперь наоборот: сначала меряем текст, потом делаем панель
    //  нужной высоты. Панель подстраивается под описание, а не наоборот.
    {
        int show = (inv->drag_slot >= 0) ? inv->drag_slot
                 : (inv->hovered >= 0) ? inv->hovered : inv->selected;

        if (show >= 0 && show < TINV_SLOTS && inv->slots[show].count > 0)
        {
            const TInvSlot *s2 = &inv->slots[show];
            const TItemDef *def = tinv_def(s2->name);

            const float pad     = 10.0f;
            const float dw      = 250.0f;
            const float size_nm = 17.0f;
            const float size_tx = 12.0f;
            const float gap     = 4.0f;

            const char *desc = (def && def->desc[0]) ? def->desc
                                                     : "Обычный предмет. Ничего особенного.";

            // Строка про эффект — внизу панели, отдельной строкой
            char eff_buf[96];
            eff_buf[0] = '\0';

            if (def && def->usable)
            {
                if (def->heal > 0.0f)      snprintf(eff_buf, sizeof(eff_buf), "лечит +%.0f", def->heal);
                else if (def->heal < 0.0f) snprintf(eff_buf, sizeof(eff_buf), "вредит %.0f здоровья", def->heal);
                else                       snprintf(eff_buf, sizeof(eff_buf), "сразу не лечит");

                if (def->cure) strncat(eff_buf, ", снимает гной", sizeof(eff_buf) - strlen(eff_buf) - 1);
            }
            else if (!strcmp(s2->name, "бинт"))
            {
                snprintf(eff_buf, sizeof(eff_buf), "перевязывает раны, не лечит");
            }

            // Панель подстраивается под текст (см. tinv_desc_layout).
            TInvDescLayout lay = tinv_desc_layout(desc, eff_buf, def != NULL,
                                                  (float)GetScreenHeight());

            float dh        = lay.height;
            int   max_lines = lay.max_lines;

            // Мелочи для рисования ниже: есть ли строка «категория» и
            // ширина колонки текста внутри панели.
            float meta_h = def ? 16.0f : 0.0f;
            float text_w = dw - pad*2.0f;

            float dx = win.x - dw - 6.0f;
            float dy = win.y + 22.0f;

            // Слева не влезло — встаём справа от окна
            if (dx < 4.0f) dx = win.x + win.width + 6.0f;
            if (dx + dw > (float)GetScreenWidth() - 4.0f)
                dx = (float)GetScreenWidth() - dw - 4.0f;
            if (dx < 4.0f) dx = 4.0f;

            if (dy + dh > (float)GetScreenHeight() - 4.0f)
                dy = (float)GetScreenHeight() - dh - 4.0f;
            if (dy < 4.0f) dy = 4.0f;

            Rectangle pane = { dx, dy, dw, dh };
            tui_window(pane, "ОПИСАНИЕ", false);

            float ty = dy + 26.0f + pad;

            tui_text(s2->name, (Vector2){ dx + pad, ty }, size_nm,
                     (Color){ 236, 224, 186, 255 });
            ty += size_nm + 8.0f;

            if (def)
            {
                char meta[96];
                snprintf(meta, sizeof(meta), "%s, %d шт.", tinv_cat_name(def->cat), s2->count);

                tui_text(meta, (Vector2){ dx + pad, ty }, 12.0f,
                         (Color){ 164, 154, 132, 255 });
                ty += meta_h;
            }

            ty += 6.0f;

            // ВАЖНО: тот же размер, та же ширина, тот же gap, что мерили.
            tui_text_wrapped(desc, (Vector2){ dx + pad, ty }, size_tx, gap, text_w,
                             (Color){ 200, 192, 174, 255 }, max_lines);

            if (eff_buf[0])
                tui_text(eff_buf, (Vector2){ dx + pad, dy + dh - pad - size_tx }, size_tx,
                         (Color){ 206, 176, 112, 255 });
        }
    }

    // ---- Окно «сколько выбросить» -------------------------------------------
    if (inv->ask_open && inv->ask_slot >= 0 && inv->ask_slot < TINV_SLOTS)
    {
        Rectangle r = tinv_ask_rect(inv);

        // Затемняем игру под окном: это вопрос, на который нужно ответить.
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), (Color){ 0, 0, 0, 90 });

        TUiWindow Q = tui_window(r, "ВЫБРОСИТЬ", true);
        tui_close_hover(Q);

        const TInvSlot *s3 = &inv->slots[inv->ask_slot];
        int max = s3->count;

        // Что именно выбрасываем
        draw_item_icon(s3->name, (Rectangle){ r.x + 12.0f, r.y + 34.0f, 26.0f, 26.0f });

        {
            char title[96];
            snprintf(title, sizeof(title), "%s", s3->name);
            tui_text(title, (Vector2){ r.x + 46.0f, r.y + 34.0f }, 14.0f,
                     (Color){ 232, 220, 190, 255 });

            char sub[64];
            snprintf(sub, sizeof(sub), "в стопке %d", max);
            tui_text(sub, (Vector2){ r.x + 46.0f, r.y + 50.0f }, 11.0f,
                     (Color){ 160, 150, 130, 255 });
        }

        // Ползунок в 95-м стиле: жёлоб вдавлен, бегунок выпирает.
        Rectangle t = tinv_ask_track(inv);
        tui_sunken(t);

        {
            float k = (max > 1) ? (float)(inv->ask_value - 1)/(float)(max - 1) : 0.0f;
            if (k < 0.0f) k = 0.0f;
            if (k > 1.0f) k = 1.0f;

            // Заполнение слева — видно, сколько выбрано
            if (k > 0.0f)
                DrawRectangle((int)t.x + 2, (int)t.y + 2,
                              (int)((t.width - 4.0f)*k), (int)t.height - 4,
                              (Color){ 78, 70, 52, 255 });

            float knob_w = 10.0f;
            float knob_x = t.x + 1.0f + (t.width - knob_w - 2.0f)*k;

            Rectangle knob = { knob_x, t.y - 2.0f, knob_w, t.height + 4.0f };
            tui_raised(knob);
        }

        // Число справа от ползунка: «3 / 12» — сразу понятно
        {
            char amount[48];
            snprintf(amount, sizeof(amount), "%d / %d", inv->ask_value, max);

            Vector2 am = MeasureTextEx(thud_font(), amount, 13.0f, 1.0f);
            tui_text(amount,
                     (Vector2){ t.x + t.width - am.x, t.y + t.height + 3.0f },
                     13.0f, (Color){ 236, 210, 132, 255 });
        }

        // Кнопки
        {
            Rectangle ok = tinv_ask_ok(inv);
            Rectangle no = tinv_ask_cancel_btn(inv);

            tui_raised(ok);
            tui_text_center("выбросить", ok, 12.0f, (Color){ 226, 200, 150, 255 });

            tui_raised(no);
            tui_text_center("отмена", no, 12.0f, (Color){ 200, 192, 170, 255 });
        }
    }

    // ---- Меню по правой кнопке ----------------------------------------------
    if (inv->menu_mode == TINV_MENU_ITEM)
    {
        bool can_use = item_actionable(inv->slots[inv->menu_slot].name);
        const char *labels[2] = { "использовать", "совместить" };
        int items = menu_item_count(inv);

        for (int i = 0; i < items; i++)
        {
            const char *label = can_use ? labels[i] : labels[i + 1];
            Rectangle m = menu_rect(inv, i);

            tui_raised(m);

            if (i == inv->menu_choice)
                DrawRectangleRec((Rectangle){ m.x + 2, m.y + 2, m.width - 4, m.height - 4 },
                                 (Color){ 84, 70, 46, 255 });

            tui_text(label, (Vector2){ m.x + 8.0f, m.y + 4.0f }, 13.0f, t->text);
        }
    }

    // ---- Всплывающие надписи у окна ------------------------------------------
    //  Жёлтым, ПОД УГЛОМ, как в известной песочнице: строка выпрыгивает
    //  у окна сумки и улетает вверх, тая. DrawTextPro умеет поворот —
    //  обычный DrawTextEx рисует строго горизонтально.
    for (int i = 0; i < TINV_TOAST_MAX; i++)
    {
        const TInvToast *tt = &inv->toasts[i];
        if (tt->t <= 0.0f || !tt->text[0]) continue;

        // Сразу яркая, последнюю четверть гаснет
        float a = (tt->t < 0.28f) ? tt->t/0.28f : 1.0f;
        if (a < 0.0f) a = 0.0f;
        if (a > 1.0f) a = 1.0f;

        Font font = thud_font();

        // Вращаем вокруг левого нижнего угла строки — так надпись «стоит»
        // на месте, а не ездит по кругу.
        Vector2 pos  = { tt->pos.x, tt->pos.y - tt->rise };
        Vector2 orig = { 0.0f, MeasureTextEx(font, tt->text, 14.0f, 1.0f).y };

        // Тень в 1.5 точки — на светлом полу текст иначе теряется
        DrawTextPro(font, tt->text,
                    (Vector2){ pos.x + 1.5f, pos.y + 1.5f }, orig,
                    tt->angle, 14.0f, 1.0f,
                    (Color){ 16, 14, 12, (unsigned char)(190.0f*a) });

        DrawTextPro(font, tt->text, pos, orig, tt->angle, 14.0f, 1.0f,
                    (Color){ 236, 200, 92, (unsigned char)(255.0f*a) });
    }

    // ---- Сообщение внизу окна -----------------------------------------------
    if (inv->message_timer > 0.0f && inv->message[0])
    {
        Rectangle msg = { win.x + 4.0f, win.y + win.height - 18.0f, win.width - 8.0f, 14.0f };
        tui_text_center(inv->message, msg, 11.0f, (Color){ 214, 178, 110, 255 });
    }
}

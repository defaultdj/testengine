// =============================================================================
//  t_inventory.h — сумка: слоты справа, мышь, меню по правой кнопке, крафт
// =============================================================================
//  Дизайн взят из скриншотов заказчика и намеренно «примитивно-неудобный»:
//  вертикальные колонки слотов по краю экрана, без сетки, без перетаскивания.
//
//  Экран:
//     ┌───────────────────────────────────────────────┬────────┐
//     │                                               │ [.] [.] │  ← слоты
//     │              игра не закрывается              │ [.] [.] │
//     │                                               │ [.] [.] │
//     │                                               │ ┌──────┐│
//     │                                               │ │монеты││  ← отдельный
//     │                                               │ │  15  ││    слот денег
//     └───────────────────────────────────────────────┴────────┘
//
//  Управление:
//    I / Tab — открыть-закрыть
//    мышь по слоту — выбрать
//    ПКМ по предмету — меню: использовать / совместить / выкинуть
//    «совместить» — предмет становится «в руке», потом клик по второму
//                   предмету = попытка крафта (сосуд + травы + спирт и т.п.)
//
//  Настойки и бинт делаются именно так: в руке сосуд, кликаешь траву —
//  если есть рецепт и хватает ингредиентов, получается настойка.
// =============================================================================
#ifndef T_INVENTORY_H
#define T_INVENTORY_H

#include "t_common.h"

#define TINV_SLOTS       12          // сколько слотов под вещи
#define TINV_NAME_MAX    32
#define TINV_STACK       25          // стопка: 25, как просил заказчик

#define TINV_RECIPES     16
#define TINV_INGREDIENTS 3

// Категории: нужны для цвета значка и для крафта.
typedef enum {
    TINV_CAT_MISC = 0,
    TINV_CAT_HERB,
    TINV_CAT_FOOD,
    TINV_CAT_MED,
    TINV_CAT_TOOL,
    TINV_CAT_CURRENCY,
    TINV_CAT_WEAPON,
    TINV_CAT_MATERIAL,
    TINV_CAT_POTION,
    TINV_CAT_COUNT
} TInvCategory;

typedef struct TItemDef {
    char         name[TINV_NAME_MAX];
    TInvCategory cat;
    char         desc[160];
    char         use_text[96];
    float        heal;          // сколько лечит сразу (0 — не лечит)
    int          cure;          // снимает гной во всех ранах (1 — да)
    bool         usable;
    int          price;         // сколько монет стоит у торговца (0 — не продаётся)
} TItemDef;

typedef struct TInvSlot {
    char name[TINV_NAME_MAX];
    int  count;
} TInvSlot;

// Рецепт: что + что = что. Порядок не важен, поэтому проверяем в обе стороны.
typedef struct TRecipe {
    char a[TINV_NAME_MAX];
    char b[TINV_NAME_MAX];
    char result[TINV_NAME_MAX];
    int  result_count;
} TRecipe;

// Что открыто по правой кнопке.
typedef enum {
    TINV_MENU_NONE = 0,
    TINV_MENU_ITEM
} TInvMenuMode;

typedef struct TInventory {
    TInvSlot slots[TINV_SLOTS];
    int      money;              // отдельный счётчик, не занимает слот
    int      used;

    bool     open;
    int      selected;           // выбранный слот (-1 — ничего)
    int      hovered;            // под мышью

    // «В руке» — предмет, выбранный для совмещения
    int      holding;            // индекс слота или -1

    TInvMenuMode menu_mode;
    int      menu_slot;
    int      menu_choice;        // 0..2

    char     message[128];
    float    message_timer;
} TInventory;

// ---- Таблица предметов и рецептов -------------------------------------------
void tinv_init_defs(void);
const TItemDef *tinv_def(const char *name);

// Сколько за вещь дают при продаже. Обычно половина цены, минимум 1.
int tinv_sell_price(const char *name);

// Цена покупки у торговца (0 — он такое не продаёт).
int tinv_buy_price(const char *name);
const char *tinv_cat_name(TInvCategory cat);

int  tinv_recipe_count(void);
const TRecipe *tinv_recipe(int index);

// Что получится из пары. NULL — рецепта нет.
const TRecipe *tinv_find_recipe(const char *a, const char *b);

// ---- Сумка ------------------------------------------------------------------
void tinv_init(TInventory *inv);

int  tinv_count(const TInventory *inv, const char *name);

// Посчитать по имени ИЛИ по названию категории: «травы» просуммирует
// полынь, крапиву, мухомор. Нужно заданиям: «принеси любые травы».
int  tinv_count_group(const TInventory *inv, const char *name);

// Списать count штук из группы (сначала самые простые травы).
bool tinv_consume_group(TInventory *inv, const char *name, int count);

// «трава» в задании значит «любая трава»: полынь тоже подойдёт.
bool tinv_is_any_herb(const char *name);

// Совпадает ли то, что просят, с тем, что есть (с учётом «любой травы»).
bool tinv_name_matches(const char *wanted, const char *have);

// Категория по её русскому названию («травы» -> TINV_CAT_HERB), -1 если нет.
int  tinv_category_from_name(const char *name);
bool tinv_add(TInventory *inv, const char *name, int delta);

// Деньги живут отдельно: их не надо искать в слотах.
bool tinv_add_money(TInventory *inv, int delta);

bool tinv_consume(TInventory *inv, const char *name, int count);
void tinv_compact(TInventory *inv);
int  tinv_free_slots(const TInventory *inv);

// Крафт: попытаться совместить два предмета. При успехе оба тратятся,
// результат добавляется в сумку. Возвращает true и пишет название в out.
bool tinv_craft(TInventory *inv, const char *a, const char *b,
                char *out_result, int out_cap);

// ---- Экран ------------------------------------------------------------------
void tinv_open(TInventory *inv);
void tinv_close(TInventory *inv);

// Ввод в открытой сумке. Нужно здоровье, чтобы бинт/настойка работали.
// Возвращает false, если сумка закрылась.
struct THealth;
bool tinv_input(TInventory *inv, struct THealth *health);

void tinv_draw(TInventory *inv);

#endif // T_INVENTORY_H

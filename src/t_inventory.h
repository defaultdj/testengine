// =============================================================================
//  t_inventory.h — сумка: сетка предметов, описание, использование
// =============================================================================
//  Почему отдельный модуль, а не «панелька в t_interact»:
//  t_interact отвечает за «что лежит в мире», а сумка — это вещи ИГРОКА.
//  Их удобно держать отдельно: дальше сюда придёт крафт, и он будет
//  спрашивать «сколько у меня травы», не зная ничего про сундуки.
//
//  Предметы описываются таблицей (см. t_inventory.c). Таблица нужна, чтобы
//  вещь имела категорию («трава»), описание и эффект при использовании.
//  Неизвестная вещь всё равно берётся в сумку — просто без описания.
//
//  Клетки:
//    TINV_COLS x TINV_ROWS — сетка на экране, как во всех нормальных RPG.
//    Один предмет занимает одну клетку, количество пишется числом в углу.
//    Пока без «больших» предметов на 2 клетки — это следующий шаг.
// =============================================================================
#ifndef T_INVENTORY_H
#define T_INVENTORY_H

#include "t_common.h"

#define TINV_COLS        5
#define TINV_ROWS        4
#define TINV_SLOTS       (TINV_COLS*TINV_ROWS)
#define TINV_NAME_MAX    32
#define TINV_STACK       99

// Категории: нужны, чтобы травы не смешивались с железом в крафте.
typedef enum {
    TINV_CAT_MISC = 0,    // прочее
    TINV_CAT_HERB,        // травы, растения
    TINV_CAT_FOOD,        // еда
    TINV_CAT_MED,         // лекарства, бинты
    TINV_CAT_TOOL,        // инструменты, ключи
    TINV_CAT_CURRENCY,    // деньги
    TINV_CAT_WEAPON,      // оружие
    TINV_CAT_MATERIAL,    // материал для крафта
    TINV_CAT_COUNT
} TInvCategory;

typedef struct TItemDef {
    char         name[TINV_NAME_MAX];
    TInvCategory cat;
    char         desc[160];      // пояснение в инвентаре
    char         use_text[96];   // что написать при использовании
    int          heal;           // сколько лечит (0 — не лечит)
    bool         usable;         // можно ли «использовать» из инвентаря
} TItemDef;

typedef struct TInvSlot {
    char name[TINV_NAME_MAX];
    int  count;
} TInvSlot;

typedef struct TInventory {
    TInvSlot slots[TINV_SLOTS];
    int      used;               // сколько клеток занято

    // Состояние экрана
    bool open;
    int  cursor;                 // подсвеченная клетка
    char message[128];           // что показать про выбранную вещь
} TInventory;

// ---- Таблица предметов ------------------------------------------------------
// Вызывается один раз при запуске. Без неё предметы работают, но без
// описаний («серые» вещи).
void tinv_init_defs(void);

const TItemDef *tinv_def(const char *name);

// Описание категории словом — для экрана («травы», «деньги»).
const char *tinv_cat_name(TInvCategory cat);

// ---- Сумка ------------------------------------------------------------------
void tinv_init(TInventory *inv);

int  tinv_count(const TInventory *inv, const char *name);
bool tinv_add(TInventory *inv, const char *name, int delta);

// Взять целиком клетку (например «использовать бинт»).
bool tinv_consume(TInventory *inv, const char *name, int count);

// Убрать пустые клетки, чтобы вещи шли подряд.
void tinv_compact(TInventory *inv);

// Свободные клетки.
int  tinv_free_slots(const TInventory *inv);

// ---- Экран ------------------------------------------------------------------
void tinv_open(TInventory *inv);
void tinv_close(TInventory *inv);

// Клавиши: стрелки/WASD двигают курсор, E/Enter — использовать, 1..9 — сразу
// выбрать клетку, Esc/I — закрыть. Возвращает false, если сумка закрылась.
bool tinv_input(TInventory *inv, int *hp, int hp_max);

// Отрисовать. hp/hp_max нужны, чтобы показать здоровье рядом с сумкой.
void tinv_draw(const TInventory *inv, int hp, int hp_max);

#endif // T_INVENTORY_H

// =============================================================================
//  t_inventory.h — сумка: отдельное окно «как в Windows 95, но мрачное»
// =============================================================================
//  Как это выглядит:
//
//     ┌ СУМКА ──────────────────────── Σ ┐   <- заголовок, крестик справа
//     │ ┌──┐┌──┐                          │
//     │ │  ││  │   два столбика по 6 слотов
//     │ └──┘└──┘                          │
//     │ ┌──┐┌──┐                          │
//     │ ...                               │
//     │ ┌──────┐ ┌────┐                   │
//     │ │монеты│ │мусор│                  │   <- отдельные слоты внизу
//     │ └──────┘ └────┘                   │
//     └───────────────────────────────────┘
//
//  Управление:
//    I / Tab — открыть-закрыть, крестик — тоже закрыть
//    за заголовок окно таскается мышью, как настоящее
//    ЛКМ по предмету и перетащить на другой слот — поменять местами
//    перетащить на мусорку — выбросить
//    ПКМ по предмету — меню: использовать / совместить / выкинуть
//    «совместить» — предмет «в руке», клик по второму = крафт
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

// ---- Всплывающая надпись у окна ---------------------------------------------
//  Как в известной песочнице: «выбросил: полынь» жёлтым, ПОД УГЛОМ,
//  выпрыгивает у окна сумки и улетает вверх, тая. Не мешает смотреть
//  на слоты и не висит в центре экрана.
#define TINV_TOAST_MAX 4

typedef struct TInvToast {
    char  text[96];
    float t;            // 0..1: жизнь надписи, 2.2 секунды
    Vector2 pos;        // базовая точка (левый нижний угол строки)
    float angle;        // наклон в градусах (как в песочнице)
    float rise;         // насколько уже уехала вверх
} TInvToast;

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

    // ---- Окно --------------------------------------------------------------
    //  Положение окна храним В САМОЙ СУМКЕ, а не считаем от края экрана:
    //  иначе перетащенное окно каждый кадр прыгало бы назад. x<0 значит
    //  «ещё не ставили» — тогда окно встаёт по центру при первом открытии.
    float    win_x, win_y;
    bool     dragging;          // тащим окно за заголовок
    float    drag_dx, drag_dy;  // за какую точку схватили

    // ---- Перетаскивание предмета -------------------------------------------
    //  drag_slot — что тащим (-1 — ничего). Пока тащим, предмет рисуется
    //  под курсором, а в слоте остаётся «дырка».
    int      drag_slot;
    Vector2  drag_from;         // откуда потащили (для порога)

    int      hover_trash;       // курсор над мусоркой (для подсветки)

    // Крестик нажат: закроем только если отпустят над ним. Иначе окно
    // закрывается случайно, когда тащишь его и курсор уезжает.
    bool     close_armed;

    // Куда писать память о положении окна (saves/ui.json). Пустая строка —
    // не писать (так работают тесты).
    char     ui_state_path[1200];

    // ---- Окно «сколько выбросить -------------------------------------------
    //  Если предметов в стопке больше одного, простое перетаскивание в
    //  мусорку выбрасывало бы всю стопку молча — а вдруг игрок хотел один.
    //  Поэтому сначала спрашиваем: модальное окно с ползунком 1..все.
    bool     ask_open;        // окно вопроса на экране
    int      ask_slot;        // из какого слота выбрасываем
    int      ask_value;       // сколько выбрасываем (1..count)
    bool     ask_dragging;    // тащим ползунок
    int      ask_drag_dx;     // где схватили ползунок
    int      ask_pressed;     // какая кнопка зажата: 0 нет, 1 «выбросить», 2 «отмена»

    // Всплывающие надписи у окна («выбросил: трава»).
    TInvToast toasts[TINV_TOAST_MAX];

    // Звук: интерфейс сам просит его проиграть, а main.c его проигрывает.
    // Так модуль интерфейса не тащит за собой аудиосистему и остаётся
    // тестируемым без аудио.
    int     sound_request;    // 0 — ничего, иначе TSnd-ui код
    int     sound_pitch_pct;  // 100 — обычная высота
} TInventory;

// ---- Таблица предметов и рецептов -------------------------------------------
void tinv_init_defs(void);
const TItemDef *tinv_def(const char *name);

// Сколько предметов в таблице и как зовут i-й. Нужно загрузке иконок:
// каждый предмет должен получить свою картинку, а не общий пучок травы.
int tinv_def_count(void);
const TItemDef *tinv_def_at(int index);

// Латиницей, для имени файла: «полынь» -> «polyn».
// Возвращает false, если для названия нет готового латинского имени.
bool tinv_file_slug(const char *name, char *out, int out_cap);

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

// Использовать предмет из слота. false — предмета нет или он сейчас
// бесполезен (здоровье полное и ран нет): тогда он остаётся в сумке.
bool tinv_use(TInventory *inv, int slot, struct THealth *health);

bool tinv_input(TInventory *inv, struct THealth *health);

// Раскладка подсказки с описанием: ширина, высота (по тексту) и, если
// описание не влезло в экран, число строк, после которого ставится многоточие.
typedef struct TInvDescLayout {
    float width;
    float height;
    int   max_lines;    // 0 = влезает целиком
} TInvDescLayout;

TInvDescLayout tinv_desc_layout(const char *desc, const char *eff,
                                bool has_meta, float screen_h);

void tinv_draw(TInventory *inv);

// ---- Геометрия окна ---------------------------------------------------------
//  Клик и отрисовка считают положение окна ОДНОЙ функцией — иначе нажатия
//  уезжают от картинки, как только окно перетащили.
Rectangle tinv_window_rect(TInventory *inv);

// Крестик окна (правый верхний угол заголовка).
Rectangle tinv_close_rect(TInventory *inv);

// Заголовок окна — за него таскают.
Rectangle tinv_title_rect(TInventory *inv);

// Куда попал клик: индекс слота, TINV_HIT_MONEY, TINV_HIT_TRASH или -1.
#define TINV_HIT_MONEY (-2)
#define TINV_HIT_TRASH (-3)
// ---- Звуки интерфейса -------------------------------------------------------
// Модуль их только «просит» (sound_request), а играет main.c: t_inventory не
// должен зависеть от аудиосистемы и оставаться тестируемым без аудио.
typedef enum {
    TINV_SND_NONE = 0,
    TINV_SND_OPEN,        // сумка открылась
    TINV_SND_CLOSE,       // закрылась
    TINV_SND_PICK,        // взял предмет
    TINV_SND_DROP,        // выбросил
    TINV_SND_TICK,        // ползунок щёлкнул
    TINV_SND_CLICK        // нажал кнопку
} TInvSound;

int tinv_take_sound(TInventory *inv);      // забрать запрос (и обнулить)

// Показать всплывающую надпись у окна (жёлтым, как в старых играх).
void tinv_toast(TInventory *inv, const char *text);
// Обновить время жизни надписей (вызывается из tinv_input).
void tinv_toasts_update(TInventory *inv, float dt);

// ---- Окно «сколько выбросить» -----------------------------------------------
// Спросить, сколько выбрасывать. Если предмет один — выбрасывает сразу.
void tinv_ask_drop(TInventory *inv, int slot);

bool tinv_ask_is_open(const TInventory *inv);
// Подтвердить выбор (кнопка «выбросить»).
bool tinv_ask_confirm(TInventory *inv);
// Отменить (крестик / Esc).
void tinv_ask_cancel(TInventory *inv);

// Прямоугольники модального окна — для клика и для тестов.
Rectangle tinv_ask_rect(TInventory *inv);
Rectangle tinv_ask_track(TInventory *inv);     // жёлоб ползунка
Rectangle tinv_ask_ok(TInventory *inv);
Rectangle tinv_ask_cancel_btn(TInventory *inv);

// Сколько выбрасываем при таком положении ползунка (для тестов).
int tinv_ask_value_at(TInventory *inv, float mouse_x);
// Поставить ползунок на конкретное число (для тестов и клавиатуры).
void tinv_ask_set_value(TInventory *inv, int value);

int tinv_hit_slot(TInventory *inv, Vector2 point);

// Прямоугольник слота по индексу (для тестов и подсветки).
Rectangle tinv_slot_rect(TInventory *inv, int slot);
Rectangle tinv_money_rect(TInventory *inv);
Rectangle tinv_trash_rect(TInventory *inv);

// Положить окно по центру экрана (первое открытие).
void tinv_center_window(TInventory *inv);

// Видно ли окно на экране. Если нет (сменили разрешение, утащили за край
// в старой версии) — tinv_open вернёт его по центру.
bool tinv_window_on_screen(TInventory *inv);

// ---- Перетаскивание предметов -----------------------------------------------
// Поменять два слота местами (перетащили один на другой).
bool tinv_swap_slots(TInventory *inv, int a, int b);

// Выбросить ОДИН предмет из слота (перетащили на мусорку).
bool tinv_drop_slot(TInventory *inv, int slot);

#endif // T_INVENTORY_H

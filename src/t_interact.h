// =============================================================================
//  t_interact.h — объекты, с которыми можно взаимодействовать
// =============================================================================
//  Идея: в мире не «валяющиеся предметы», а ОСМЫСЛЕННЫЕ ТОЧКИ интереса.
//  Подошёл, посмотрел на объект — внизу появилась подсказка «[E] открыть
//  сундук», нажал — что-то произошло, и предмет попал в сумку.
//
//  Отсюда потом растут и квесты, и крафт: всё это просто «объект + действие».
//
//  Виды объектов:
//    сундук  — открыл, забрал содержимое, второй раз уже пусто
//    шкаф    — то же, но может пополняться
//    грядка  — растение, которое надо СОРВАТЬ; через время вырастает снова
//    дверь   — открыть/закрыть (заготовка)
//    записка — прочитать текст
//
//  Как это выглядит в игре, когда объектов много: в кадре ищется ближайший
//  объект в пределах вытянутой руки (2 метра) и в пределах ~35° от центра
//  экрана. Его и подсвечиваем.
// =============================================================================
#ifndef T_INTERACT_H
#define T_INTERACT_H

#include "t_common.h"
#include "t_inventory.h"

#define TINTER_MAX_OBJECTS 128
#define TINTER_MAX_ITEMS   64
#define TINTER_REACH       2.2f      // как далеко можно дотянуться, м
#define TINTER_MAX_ANGLE   0.62f     // ~35°: точность взгляда влево-вправо
#define TINTER_MAX_PITCH   0.90f     // ~52°: допуск вверх-вниз (всудук на полу)
#define TINTER_MAX_STACK   99

typedef enum {
    THING_CHEST = 0,     // сундук
    THING_CABINET,       // шкаф / полка
    THING_PLANT,         // растение (сорвать)
    THING_DOOR,          // дверь
    THING_NOTE,          // записка
    THING_NPC,           // человек, с которым можно поговорить
    THING_KIND_COUNT
} TThingKind;

typedef struct TInterObject {
    TThingKind kind;
    char   name[48];           // «сундук», «грядка с травой», «дверь»
    Vector3 position;          // центр объекта в мире
    Vector3 base;              // точка на полу: по ней ставится рамка
    Vector3 size;              // габариты для подсветки
    float  yaw;                // поворот (для отрисовки)

    char   title[48];          // «Полынь» — что написано на рамке

    bool   used;               // уже использован (сундук открыт, трава сорвана)
    float  regrow_timer;       // для растений: сколько ждать до нового урожая
    float  regrow_time;        // сколько всего ждать

    // Что лежит внутри / что даёт
    char   item[32];           // «трава», «ключ», «монеты»
    int    item_count;

    char   text[160];          // текст записки / сообщение при действии

    // Для NPC: чей это разговор и с какого шага начинать.
    // Пусто — значит это не NPC, а обычный предмет.
    char   dialog[48];

    // Если задано — вместо разговора открывается прилавок с этим названием.
    char   shop[48];
} TInterObject;

typedef struct TInteract {
    TInterObject objects[TINTER_MAX_OBJECTS];
    int          object_count;

    // Сумка игрока. Раньше лежала прямо здесь плоским списком, но у неё
    // появился свой экран и таблица предметов — вынесена в t_inventory.
    TInventory bag;

    // Что сейчас в прицеле (-1 — ничего)
    int  focused;
    char prompt[96];           // «[E] открыть сундук»

    // 2D-рамка: что показывали в прошлом кадре и что ответил мир.
    int   frame_index;         // -1 — рамки нет
    float frame_timer;         // сколько ещё держать после действия
    char  frame_message[128];  // «взял: полынь» — под рамкой
    float frame_msg_alpha;

    // Строка задания на экране: «Травница просит три пучка травы (2/3)».
    // Заполняется снаружи (main.c), чтобы взаимодействие не знало о заданиях.
    char quest_line[160];

    // Счётчики для отладки и тестов
    int  action_count;
    int  last_action;          // -1 нет, иначе индекс объекта
} TInteract;

void tinter_init(TInteract *in);

// Добавить объект. Возвращает индекс или -1.
int  tinter_add(TInteract *in, TThingKind kind, Vector3 position, const char *item, int count);

// Тип объекта в прицеле (-1 — ничего). Нужен, чтобы «поговорить» с NPC
// уходило в диалог, а сундук — в сумку.
TThingKind tinter_focused_kind(const TInteract *in);

// То же самое, но сам объект (NULL — ничего в прицеле).
const TInterObject *tinter_focused(const TInteract *in);

// Каждый кадр: какой объект в прицеле. cam — камера игрока.
// Результат кладётся в in->focused и in->prompt.
void tinter_update(TInteract *in, Camera3D cam, float dt);

// Нажали E. Что-то произошло? true — да (и сообщение в out_message).
bool tinter_use(TInteract *in, char *out_message, int cap);

// Что показать под 2D-рамкой после действия («сорвал: полынь»).
void tinter_set_frame_message(TInteract *in, const char *text);
const char *tinter_frame_message(const TInteract *in);

// Сколько чего в сумке (0 — нет)
int  tinter_count(const TInteract *in, const char *item);

// Прибавить/убавить предмет. Возвращает true, если получилось.
bool tinter_add_item(TInteract *in, const char *item, int count);

// Текст для HUD: «E — открыть сундук»
const char *tinter_prompt(const TInteract *in);

// Имя вида объекта по-русски («сундук»)
const char *tinter_kind_name(TThingKind kind);

// --- Отрисовка ---------------------------------------------------------------
// Объекты рисуются простыми блоками (заглушка вместо моделей): пока моделей
// нет, так лучше видно, что объект существует и где он стоит.
// Вызывать ВНУТРИ BeginMode3D, после мира.
void tinter_draw(const TInteract *in, Vector3 player_pos);

// Прицел + подсказка "[E] …". Вызывать ВНЕ BeginMode3D (в конце кадра).
void tinter_draw_hud(const TInteract *in);

// 2D-рамка вокруг объекта в прицеле (Deus Ex style) + подпись под ней.
// Рисовать в экранных координатах, ПОСЛЕ EndMode3D().
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam);

#endif // T_INTERACT_H

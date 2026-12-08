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
#include "t_textures.h"

#define TINTER_MAX_OBJECTS 128
#define TINTER_MAX_ITEMS   64
#define TINTER_REACH       2.2f      // как далеко можно дотянуться, м
// Допуск прицела теперь в ПИКСЕЛЯХ ЭКРАНА, а не в углах: смотрим, попал ли
// центр экрана в экранный прямоугольник объекта (плюс запас). Угловой конус
// не работал для низких объектов вроде сундука на полу.
#define TINTER_SNAP_PX     26.0f
// Насколько объект должен быть «перед нами»: cos угла между взглядом и
// направлением на объект. 0.72 — примерно 44° в сторону и вниз.
// Нужен, чтобы объект за спиной не цеплялся краем экранного прямоугольника.
#define TINTER_FOCUS_COS   0.72f
#define TINTER_MAX_STACK   99

// Анимации подбора: сколько одновременно летящих предметов и слайдеров.
#define TINTER_MAX_PICKUPS 8
#define TINTER_MAX_SLIDERS 4

// Летящий предмет: из открытого сундука или из сорванной травы в правый
// край экрана, по дуге. t идёт 0..1.
typedef struct TPickup {
    bool    active;
    float   t;             // 0..1
    float   arc;           // высота дуги
    Vector3 from;          // мировые координаты, откуда вылетело
    Vector3 to;            // экранные координаты, куда летит
    char    label[32];     // «полынь», «монеты»
    int     count;
    bool    money;
} TPickup;

// Слайдер: строка «трава +1» выезжает справа налево и уезжает.
typedef struct TSlider {
    float t;               // секунды с запуска
    char  text[64];
} TSlider;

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

    // Что лежит внутри. Пока не открыли — игрок этого не знает: на рамке
    // пишется «Сундук», а не «Монеты». Раскрывается при обыске.
    bool   hidden;             // true — содержимое ещё не показывали
    char   hidden_item[32];
    int    hidden_count;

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

    // Роль для модели: "herbalist", "merchant", "guard" — какая модель
    // рисуется на месте этого человека. Пусто — стражник по умолчанию.
    char   npc_role[24];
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
    // Анимации
    float    open_anim[TINTER_MAX_OBJECTS];   // 0 — закрыто, 1 — крышка открыта
    TPickup  pickups[TINTER_MAX_PICKUPS];
    TSlider  sliders[TINTER_MAX_SLIDERS];
    int      slider_count;
    float    box_toast_timer;                 // «в сундуке: монеты ×5»
    char     box_toast[128];

    int   frame_index;         // -1 — рамки нет
    float frame_appear;        // 0..1 — рамка «проявляется» углами

    // Пружина появления: 0 — сложена в точку, 1 — своё место, дальше —
    // небольшой перелёт (5-8%), который потом гасится. Линейный разгон
    // читается как «дёрнулось», пружина — как «раскрылось».
    float frame_spring;

    // Каскад: название и действия появляются не вместе с контуром, а с
    // задержкой 100-150 мс и 80 мс. Так читается «система сканирует».
    float frame_info;          // 0..1 — название проявилось
    float frame_actions;       // 0..1 — действия проявились

    // Морфинг при смене цели: рамка не гаснет и не щёлкает, а переезжает.
    // 0..1 — насколько мы уже на новом объекте. Позиция интерполируется.
    float frame_morph;
    Rectangle frame_from;      // где была рамка (экранные пиксели)
    Rectangle frame_prev;      // где была в прошлом кадре (для переезда)
    bool  frame_from_valid;
    int   frame_sound_lock;    // 1 — звук наведения уже сыгран на этот объект
    float frame_timer;         // сколько ещё держать после действия
    char  frame_message[128];  // «взял: полынь» — под рамкой
    float frame_msg_alpha;
    int   frame_msg_chars;     // сколько букв уже «напечатано»

    // Микроанимации. Без них интерфейс мертвый: нажатие не чувствуется,
    // успех и провал выглядят одинаково.
    //
    //  frame_press — рамка сжимается на 2-3% при нажатии и отпускает.
    //  frame_flash — короткая вспышка контура: успех (тёплая) или
    //                провал (красная, с дрожью).
    float frame_press;
    float frame_flash;
    bool  frame_flash_deny;    // true — это провал, а не успех
    float frame_shake;         // остаток дрожи, секунды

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

// То же, но наружу отдаются подробности: индекс объекта и «получилось ли».
// Нужно микроанимациям рамки (успех и отказ выглядят по-разному).
// Любой из выходных указателей может быть NULL.
int  tinter_use_ex(TInteract *in, char *out_message, int cap,
                   bool *out_ok, bool *out_deny);

// Запустить анимацию: предмет вылетает из объекта в сумку + слайдер.
void tinter_spawn_pickup(TInteract *in, const TInterObject *o, bool money);

// Насколько открыта крышка объекта (0..1) — для отрисовки.
float tinter_open_anim(const TInteract *in, int index);

// Что показать под 2D-рамкой после действия («сорвал: полынь»).
void tinter_set_frame_message(TInteract *in, const char *text);

// Обратная связь на действия: нажатие, успех, провал.
//
//  Звать из того места, где известно, ЧЕМ кончилось дело. tinter_use сам
//  знает только «получилось / нет», поэтому деликатные случаи (не хватает
//  места в сумке, пусто) зовут tinter_feedback явно.
void tinter_press(TInteract *in);                       // нажали E
void tinter_feedback(TInteract *in, bool success);      // чем кончилось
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

// Люди (THING_NPC) рисуются отдельно от коробок: им нужна модель.
// set — загруженные модели ролей, player_pos — чтобы человек повернулся
// лицом к тому, с кем говорит.
struct TNpcSet;
//
// cam нужен, чтобы пикселизация лица считала размер клетки от настоящего
// расстояния до камеры и её угла обзора (а не от «примерно 60 градусов»).
void tinter_draw_people(const TInteract *in, struct TNpcSet *set,
                        Vector3 player_pos, float dt, Camera3D cam);

// Текстура для травы (рисуется двумя плейнами крест-накрест).
// Вызывается один раз при загрузке: tinter_set_herb_texture(tsprite_get(...)).
void tinter_set_herb_texture(Texture2D tex, int segment);

// Состояние сетки травы — нужно автотесту: если сетка не создалась,
// трава нарисуется мусором.
bool tinter_herb_mesh_ready(void);
int  tinter_herb_mesh_triangles(void);

// Крест травы: сколько плоскостей и под каким углом. Должно быть 2 и 90°.
// Три плоскости через 60° читались как «звёздочка» — с этого и началось
// «трава стоит коряво».
int   tinter_herb_planes(void);
float tinter_herb_plane_angle(void);
float tinter_herb_plane_yaw(void);

// Матрица размещения куста (низ — в base, верх — над ним).
Matrix tinter_herb_matrix(Vector3 base, float w, float h, float sway_rad);

// Спрайты предметов для полёта: атлас, тайл травы, тайл монеты (-1 — нет).
void tinter_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment);
Texture2D tinter_item_texture(void);
int tinter_item_segment(const char *item);

// Сколько разных спрайтов травы загружено (тайлы атласа 0..N-1).
void tinter_set_herb_variants(int count);

// Таблица «название травы -> её картинка»: names[i] выглядит как
// sprite_herb_(i+1). Без неё трава выбирается по хешу и виды слипаются.
void tinter_set_herb_names(const char **names, int count);

// Номер картинки травы по названию (для автотеста и для отладки).
int tinter_herb_variant_of_name(const char *name);

// Яркость травы (обычно то же значение, что render.ambient из конфига).
void tinter_set_herb_lighting(float ambient);

// Отдельный проход отрисовки травы: внутри BeginMode3D, после мешей мира.
// time — секунды с начала игры (для покачивания на ветру).
void tinter_draw_plants(const TInteract *in, Camera3D cam, float time);

// Прицел + подсказка "[E] …". Вызывать ВНЕ BeginMode3D (в конце кадра).
void tinter_draw_hud(const TInteract *in);

// 2D-рамка вокруг объекта в прицеле (Deus Ex style) + подпись под ней.
// Рисовать в экранных координатах, ПОСЛЕ EndMode3D().
//
//  Для человека рамка считается по ГОЛОВЕ, а не по габариту: габарит — это
//  цилиндр 1.75 м, рамка выходила выше роста и подпись ложилась на шляпу.
//  Голова живёт в модели роли, поэтому нужен tnpc_set (можно NULL: тогда
//  рамка снова по габариту, игра работает).
void tinter_set_npc_set(const struct TNpcSet *set);
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam);

// Летящие в сумку предметы (нужна камера: старт задан в мире).
void tinter_draw_pickup_fx(const TInteract *in, Camera3D cam);

// Слайдеры «трава +1» справа.
void tinter_draw_sliders(const TInteract *in);

#endif // T_INTERACT_H

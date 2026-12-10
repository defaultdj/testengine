// =============================================================================
//  t_dialog.h — диалоги с NPC
// =============================================================================
//  Диалог — это разговор по шагам. Реплики лежат в текстовом файле
//  assets/dialogs/npc.txt, поэтому текст правится БЕЗ программирования
//  и без пересборки движка. Формат описан в t_dialog.c.
//
//  Экран диалога:
//      ┌───────────────────────────────────────────┐
//      │ Травница                                  │
//      │ Ну что, принёс траву?                     │
//      │                                           │
//      │  1. Вот, держи                             │
//      │  2. Что за трава?                          │
//      │  3. Уйти                                   │
//      └───────────────────────────────────────────┘
//  Клавиши: 1..9 — выбрать ответ, Esc — выйти из разговора.
// =============================================================================
#ifndef T_DIALOG_H
#define T_DIALOG_H

#include "t_common.h"
#include "t_quest.h"
#include "t_ui.h"

#define TDLG_MAX_FILES   24
#define TDLG_MAX_PAGES   96
#define TDLG_MAX_CHOICES 4
#define TDLG_ID_MAX      48
#define TDLG_MAX_ACTIONS 3      // сколько «действие» можно повесить на один ответ
#define TDLG_TEXT_MAX    240
#define TDLG_CMD_MAX     192

// Что делает ответ. Важно: действие — это ОДНА строка после текста ответа,
// например "взять задание травница" или "сдать травница".
typedef enum {
    TDLG_ACT_NONE = 0,
    TDLG_ACT_START,      // начать задание
    TDLG_ACT_TURN_IN,    // сдать задание
    TDLG_ACT_GOTO,       // перейти на другой шаг
    TDLG_ACT_EXIT,       // закрыть диалог
    TDLG_ACT_CHECK,      // выбор показывать, только если условие выполнено
    TDLG_ACT_TRADE,      // открыть прилавок этого говорящего
} TDialogActionKind;

typedef struct TDialogChoice {
    char text[TDLG_TEXT_MAX];

    // Действия выполняются по порядку, сверху вниз. Поэтому можно написать
    // «взять задание» и сразу «перейти на шаг», не заводя лишний шаг.
    TDialogActionKind actions[TDLG_MAX_ACTIONS];
    char action_args[TDLG_MAX_ACTIONS][TDLG_ID_MAX];   // id задания или шага
    int  action_count;

    // Условие показа: пусто — показывать всегда.
    bool has_cond;
    TDialogActionKind cond_action;
    char cond_arg[TDLG_ID_MAX];
    int  cond_value;
} TDialogChoice;

typedef struct TDialogPage {
    // КТО это говорит. Раньше сюда писался id шага, и все шаги были
    // глобальными: «шаг начать» у торговца подменял «начать» у травницы.
    char          owner[TDLG_ID_MAX];      // id говорящего: «травница», «торговец»
    char          page_id[TDLG_ID_MAX];    // id шага: «начать», «собрал»

    char          speaker[TDLG_ID_MAX];    // = page_id (оставлено для совместимости)
    char          text[TDLG_TEXT_MAX];

    // Куда идти, если выборов нет (нажали E/Enter)
    char          next[TDLG_ID_MAX];

    // Что сделать, если выборов нет (например «действие сдать травница»)
    TDialogActionKind actions[TDLG_MAX_ACTIONS];
    char          action_args[TDLG_MAX_ACTIONS][TDLG_ID_MAX];
    int           action_count;

    TDialogChoice choices[TDLG_MAX_CHOICES];
    int           choice_count;
} TDialogPage;

#define TDLG_MAX_NPCS 16

typedef struct TDialogBank {
    TDialogPage pages[TDLG_MAX_PAGES];
    int         page_count;

    // Имена говорящих: id -> как звать в окне («травница» -> «Травница»)
    char        npc_id[TDLG_MAX_NPCS][TDLG_ID_MAX];
    char        npc_name[TDLG_MAX_NPCS][48];
    int         npc_count;
} TDialogBank;

// Активный разговор на экране.
typedef struct TDialogState {
    bool        open;
    const TDialogBank *bank;
    int         page;        // индекс открытой реплики
    char        owner[TDLG_ID_MAX];   // с кем говорим: «травница», «торговец»

    // Разговор попросил открыть прилавок («действие торговать»). Диалог
    // сам торговлю не знает; флаг читает main.c сразу после ответа.
    bool        want_trade;
    int         selected;    // подсвеченный ВИДИМЫЙ ответ (1..N, 0 — нет)
    char        npc_name[48];
} TDialogState;

void tdialog_init(TDialogState *st);

// ---- Файл диалогов ---------------------------------------------------------
// Формат (tab-отступов нет, только ключевые слова):
//
//   # комментарий
//   npc травница "Травница"          -- имя говорящего, как его звать в окне
//
//   шаг начать
//   текст Ну что тебе надо?
//   ответ 1 Вот, держи траву
//   действие сдать травница
//   ответ 2 Что за трава?
//   действие переход поподробнее
//   ответ 3 Уйти
//   действие выход
//
//   шаг поподробнее
//   текст Мне нужна трава с грядок. Принеси три пучка.
//   действие переход начать
//
//  Конец шага — следующий «шаг ...» или конец файла.
//  Строка «дальше <шаг>» задаёт куда идти, если ответов нет.
//  Строка «нужно задание <id>» над «ответ»/«шаг» — условие показа.
// ---------------------------------------------------------------------------
bool tdialog_load(TDialogBank *bank, const char *path, char *err, int errcap);

// Открыть разговор с NPC, первым шагом с этим именем (например "начать").
bool tdialog_open(TDialogState *st, const TDialogBank *bank,
                  const char *npc_name, const char *first_page);
// Открыть разговор КОНКРЕТНОГО говорящего: owner — id («травница»),
// first_page — шаг внутри его разговора. Если owner пуст — ищем шаг
// среди всех (старое поведение).
bool tdialog_open_for(TDialogState *st, const TDialogBank *bank,
                      const char *owner, const char *npc_name, const char *first_page);

// Нажали цифру: выбрать ответ 1..9 (0 — очистить подсветку).
// Выполняет действие ответа. Возвращает true, если диалог ещё открыт.
bool tdialog_choose(TDialogState *st, int number,
                    TQuests *quests, TInteract *bag, char *msg, int msgcap);

// Нажали E/Enter: перейти по «дальше» или выбрать подсвеченный ответ.
bool tdialog_advance(TDialogState *st, TQuests *quests, TInteract *bag,
                     char *msg, int msgcap);

void tdialog_close(TDialogState *st);

// Сколько ответов реально видно (часть скрыта условиями).
int tdialog_visible_choices(const TDialogState *st, const TQuests *quests);

// Как звать говорящего по его id из файла («травница» -> «Травница»).
const char *tdialog_npc_display(const TDialogBank *bank, const char *id);

//  Что человек скажет ПЕРВЫМ, если к нему подойти и нажать E.
//
//  Нужно панели у рамки: до нажатия она показывает одну строку его реплики,
//  и это должна быть настоящая первая фраза из файла диалогов, а не
//  выдумка. Раньше строка на панели была бы украшением; с этим — обещанием,
//  которое разговор тут же выполнит.
//
//  Возвращает текст или NULL, если шага нет (тогда панель молчит, а не врёт).
//  max_len обрезает по ГРАНИЦЕ UTF-8: полусрезанная кириллица на экране
//  выглядит как мусор из памяти.
const char *tdialog_greeting(const TDialogBank *bank, const char *owner,
                             const char *first_page, char *out, int out_cap);

// ---- Экран -----------------------------------------------------------------
// quests нужен, чтобы скрыть ответы с невыполненным условием,
// tracked — строка текущего задания над окном (можно NULL).
void tdialog_draw(const TDialogState *st, const TQuests *quests, const TQuest *tracked);

//  Геометрия окна разговора — ЧИСТАЯ функция без рисования. Раньше высота
//  окна считалась «сколько строк влезет по 60 символов», а ширина букв
//  разная: длинная реплика обрезалась или окно оказывалось выше экрана.
//  Теперь высота выводится из настоящего переноса t_ui, а тест держит
//  «текст и ответы внутри тела окна» без GPU.
typedef struct TDialogLayout {
    TUiWindow win;
    Rectangle text;                          // область реплики
    Rectangle choices[TDLG_MAX_CHOICES];     // строки видимых ответов
    int       choice_count;
} TDialogLayout;

void tdialog_layout(int sw, int sh, const char *text, int visible_choices,
                    TDialogLayout *out);

//  Какая строка ответа под курсором. Возвращает ВИДИМЫЙ номер с нуля
//  (0 — первый показанный ответ) или -1. Чистая функция: тем же
//  прямоугольникам, что и отрисовка, но без GPU.
int tdialog_choice_at(const TDialogLayout *L, Vector2 mouse);

//  То же, но по всему состоянию разговора: сам считает геометрию по
//  текущей реплике и видимым ответам. Нужно вводу, чтобы не повторять
//  расчёт окна второй раз в другом файле.
int tdialog_hit(const TDialogState *st, const TQuests *quests,
                int sw, int sh, Vector2 mouse);

#endif // T_DIALOG_H

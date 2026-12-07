// =============================================================================
//  t_quest.h — задания («принеси три пучка травы»)
// =============================================================================
//  Задание — это очень простая вещь, и специально не усложняется:
//
//    id      — короткое имя для файлов и реплик: «травница»
//    title   — как задание называется на экране
//    item    — что надо принести («трава»)
//    need    — сколько штук
//    reward  — что дадут в награду, и сколько
//
//  Состояния:
//    НЕТ       — игрок ещё не брал задание
//    ВЗЯТО     — взял, но вещей пока мало
//    ГОТОВО    — вещей хватает, можно сдавать
//    СДАНО     — сдал, задание закрыто
//
//  Переход ВЗЯТО -> ГОТОВО не требует действий от игрока: движок каждый кадр
//  сверяет сумку со списком заданий. Сдаёт задание диалог с NPC.
// =============================================================================
#ifndef T_QUEST_H
#define T_QUEST_H

#include "t_common.h"
#include "t_interact.h"

#define TQUEST_MAX      16
#define TQUEST_ID_MAX   32
#define TQUEST_TEXT_MAX 80
#define TQUEST_ITEM_MAX 32

typedef enum {
    TQUEST_NONE = 0,     // не взят
    TQUEST_ACTIVE,       // взят, собираем
    TQUEST_READY,        // всё собрано, можно сдавать
    TQUEST_DONE          // сдан
} TQuestState;

typedef struct TQuest {
    char id[TQUEST_ID_MAX];
    char title[TQUEST_TEXT_MAX];
    char item[TQUEST_ITEM_MAX];
    int  need;

    char reward[TQUEST_ITEM_MAX];
    int  reward_count;

    TQuestState state;
} TQuest;

typedef struct TQuests {
    TQuest list[TQUEST_MAX];
    int    count;
} TQuests;

void tquests_init(TQuests *q);

// Завести задание (или найти уже заведённое) и запомнить условия.
// Возвращает указатель или NULL, если задания кончились.
TQuest *tquests_add(TQuests *q, const char *id, const char *title,
                    const char *item, int need,
                    const char *reward, int reward_count);

TQuest *tquests_find(TQuests *q, const char *id);

// Тот же поиск, но без права менять: нужен там, где задание только
// СПРАШИВАЮТ (например, «какой шаг разговора открыть»). Так компилятор
// сам следит, чтобы чтение не превращалось в правку.
const TQuest *tquests_find_const(const TQuests *q, const char *id);
const char *tquests_state_name(TQuestState s);

// Сколько нужных вещей у игрока.
int tquests_have(const TQuest *quest, const TInteract *bag);

// Взять задание. false — задания нет или оно уже сдано.
bool tquests_start(TQuests *q, const char *id);

// Каждый кадр: обновить состояния ВЗЯТО <-> ГОТОВО по содержимому сумки.
// Возвращает число заданий, у которых состояние только что изменилось.
int tquests_refresh(TQuests *q, const TInteract *bag);

// Сдать задание: забрать вещи, выдать награду. false — сдавать нечего.
bool tquests_turn_in(TQuests *q, const char *id, TInteract *bag);

// Первое незакрытое задание — для строки на экране. NULL — таких нет.
const TQuest *tquests_tracked(const TQuests *q);

#endif // T_QUEST_H

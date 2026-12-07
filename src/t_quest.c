// =============================================================================
//  t_quest.c — задания: счётчики, выдача награды
// =============================================================================
#include "t_quest.h"
#include "t_log.h"

void tquests_init(TQuests *q)
{
    if (!q) return;
    memset(q, 0, sizeof(*q));
}

TQuest *tquests_find(TQuests *q, const char *id)
{
    if (!q || !id) return NULL;
    for (int i = 0; i < q->count; i++)
        if (!strcmp(q->list[i].id, id)) return &q->list[i];
    return NULL;
}

const TQuest *tquests_find_const(const TQuests *q, const char *id)
{
    if (!q || !id) return NULL;
    for (int i = 0; i < q->count; i++)
        if (!strcmp(q->list[i].id, id)) return &q->list[i];
    return NULL;
}

TQuest *tquests_add(TQuests *q, const char *id, const char *title,
                    const char *item, int need,
                    const char *reward, int reward_count)
{
    if (!q || !id || !id[0]) return NULL;

    // Повторный вызов не создаёт дубль — так можно спокойно перезагружать
    // описания заданий из файла.
    TQuest *existing = tquests_find(q, id);
    if (existing) return existing;

    if (q->count >= TQUEST_MAX)
    {
        TLOG_WARN("заданий уже %d, больше не вмещается", TQUEST_MAX);
        return NULL;
    }

    TQuest *quest = &q->list[q->count++];
    memset(quest, 0, sizeof(*quest));

    snprintf(quest->id, sizeof(quest->id), "%s", id);
    snprintf(quest->title, sizeof(quest->title), "%s", title ? title : id);
    snprintf(quest->item, sizeof(quest->item), "%s", item ? item : "");
    snprintf(quest->reward, sizeof(quest->reward), "%s", reward ? reward : "");

    quest->need = (need > 0) ? need : 1;
    quest->reward_count = (reward_count > 0) ? reward_count : 0;
    quest->state = TQUEST_NONE;

    return quest;
}

const char *tquests_state_name(TQuestState s)
{
    switch (s)
    {
        case TQUEST_NONE:   return "не взято";
        case TQUEST_ACTIVE: return "в работе";
        case TQUEST_READY:  return "готово к сдаче";
        case TQUEST_DONE:   return "сдано";
        default:            return "?";
    }
}

int tquests_have(const TQuest *quest, const TInteract *bag)
{
    if (!quest || !bag) return 0;

    // Считаем по группе: если в задании написано «травы», подойдёт любая
    // трава — полынь, крапива, мухомор. Иначе задание ломается, как только
    // в игре появляется второй вид травы.
    return tinv_count_group(&bag->bag, quest->item);
}

bool tquests_start(TQuests *q, const char *id)
{
    TQuest *quest = tquests_find(q, id);
    if (!quest) return false;
    if (quest->state == TQUEST_DONE) return false;
    if (quest->state != TQUEST_NONE) return true;    // уже взято — не страшно

    quest->state = TQUEST_ACTIVE;
    TLOG_INFO("взято задание «%s»: принести %s ×%d",
              quest->title, quest->item, quest->need);
    return true;
}

int tquests_refresh(TQuests *q, const TInteract *bag)
{
    if (!q) return 0;

    int changed = 0;
    for (int i = 0; i < q->count; i++)
    {
        TQuest *quest = &q->list[i];
        if (quest->state == TQUEST_NONE || quest->state == TQUEST_DONE) continue;

        int have = tquests_have(quest, bag);
        TQuestState want = (have >= quest->need) ? TQUEST_READY : TQUEST_ACTIVE;

        if (quest->state != want)
        {
            quest->state = want;
            changed++;
            TLOG_INFO("задание «%s»: %s (%d/%d)",
                      quest->title, tquests_state_name(want), have, quest->need);
        }
    }
    return changed;
}

bool tquests_turn_in(TQuests *q, const char *id, TInteract *bag)
{
    TQuest *quest = tquests_find(q, id);
    if (!quest || !bag) return false;
    if (quest->state == TQUEST_DONE || quest->state == TQUEST_NONE) return false;

    int have = tquests_have(quest, bag);
    if (have < quest->need) return false;

    // Забираем вещи...

    // ...и выдаём награду. Порядок важен: сначала забрали, потом дали,
    // иначе награда может «попасть» в сдаваемое.
    tinv_consume_group(&bag->bag, quest->item, quest->need);

    if (quest->reward[0] && quest->reward_count > 0)
    {
        // Деньги — в кошелёк, всё остальное — в слоты.
        if (!strcmp(quest->reward, "монеты")) tinv_add_money(&bag->bag, quest->reward_count);
        else tinter_add_item(bag, quest->reward, quest->reward_count);
    }

    quest->state = TQUEST_DONE;

    TLOG_INFO("сдано задание «%s»: забрали %s ×%d, дали %s ×%d",
              quest->title, quest->item, quest->need,
              quest->reward, quest->reward_count);
    return true;
}

const TQuest *tquests_tracked(const TQuests *q)
{
    if (!q) return NULL;

    // Сначала показываем то, что можно сдать — это самое полезное.
    for (int i = 0; i < q->count; i++)
        if (q->list[i].state == TQUEST_READY) return &q->list[i];

    for (int i = 0; i < q->count; i++)
        if (q->list[i].state == TQUEST_ACTIVE) return &q->list[i];

    return NULL;
}

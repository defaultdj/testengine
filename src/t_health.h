// =============================================================================
//  t_health.h — здоровье, раны и заражение
// =============================================================================
//  Правила намеренно не «шутерные», а как в старых survival-играх:
//
//  1. Урон оставляет РАНУ. Рана не лечится сама по себе мгновенно.
//  2. Незабинтованная рана ГНОИТСЯ: «грязь» растёт, и здоровье потихоньку
//     утекает. Это и есть «бинты не восстанавливают урон, а останавливают
//     ухудшение» — перевязал, грязь перестала расти.
//  3. Само здоровье восстанавливается СО ВРЕМЕНЕМ, но только если нет
//     открытых грязных ран и с последнего урона прошло достаточно времени.
//  4. Зелья/настойки лечат сразу — это отдельный, «магический» путь.
//
//  Зачем так: игрок не может «заспамить» бинты и стать бессмертным.
//  Он должен перевязаться, отойти и подождать. Это создаёт напряжение.
// =============================================================================
#ifndef T_HEALTH_H
#define T_HEALTH_H

#include "t_common.h"

#define THEALTH_MAX_WOUNDS    6
#define THEALTH_DIRT_MAX      1.0f

// Сколько секунд без урона до начала восстановления
#define THEALTH_REGEN_DELAY   6.0f
// Сколько здоровья в секунду восстанавливается (медленно, по-честному)
#define THEALTH_REGEN_RATE    1.6f
// Как быстро грязь в ране растёт, если не перевязать (в секунду на рану)
#define THEALTH_DIRT_RATE     0.055f
// Сколько здоровья в секунду съедает полностью грязная рана
#define THEALTH_FESTER_RATE   0.55f
// Через сколько секунд чистая (перевязанная) рана заживает
#define THEALTH_WOUND_HEAL    40.0f

// Что произошло — по этому HUD решает, показывать ли полоску.
typedef enum {
    THEALTH_EV_NONE = 0,
    THEALTH_EV_DAMAGE,      // получил урон
    THEALTH_EV_HEAL,        // подлечился зельем
    THEALTH_EV_BANDAGE,     // перевязался
    THEALTH_EV_FESTER,      // рана гноится, здоровье утекает
    THEALTH_EV_REGEN,       // здоровье восстанавливается само
    THEALTH_EV_WOUND_HEALED // рана зажила
} THealthEvent;

typedef struct THealth {
    float hp;
    float hp_max;

    int   wounds;              // сколько открытых ран
    float dirt[THEALTH_MAX_WOUNDS];   // грязь в каждой ране: 0 чисто, 1 гной
    bool  bandaged[THEALTH_MAX_WOUNDS];
    float age[THEALTH_MAX_WOUNDS];    // сколько секунд ране (для заживления)

    float since_damage;        // секунд с последнего урона
    float regen_total;         // сколько всего восстановлено (для статистики)

    // Для HUD: что случилось и когда. bar_timer > 0 — полоска видна.
    THealthEvent last_event;
    float        last_event_time;
    float        bar_timer;
    float        flash_timer;  // вспышка красным по краям экрана

    // Репутация — second показатель в HUD по референсу.
    // Пока меняется только от сюжета (задания), но полоска уже живёт.
    float        reputation;      // -100..100
} THealth;

void thealth_init(THealth *h, float hp_max);

// Получить урон. wounds_add — сколько ран добавить (0 урон без раны).
void thealth_damage(THealth *h, float amount, int wounds_add);

// Лечение зельем: сразу, независимо от ран.
// Снять гной: каждая рана сохраняет keep_fraction своей грязи
// (полынь и настойка оставляют 0.35). Взводит полоску здоровья.
void thealth_cure(THealth *h, float keep_fraction);

void thealth_heal(THealth *h, float amount);

// Перевязать одну самую грязную рану. Бинт НЕ лечит здоровье.
// Возвращает индекс перевязанной раны или -1, если перевязывать нечего.
int thealth_bandage(THealth *h);

// Есть ли что перевязывать.
bool thealth_needs_bandage(const THealth *h);

// Есть ли открытые раны вообще.
bool thealth_has_wounds(const THealth *h);

// Каждый кадр: грязь растёт, здоровье утекает или восстанавливается.
void thealth_update(THealth *h, float dt);

// Для HUD и полоски.
float thealth_fraction(const THealth *h);
float thealth_dirt_total(const THealth *h);   // 0..wounds — суммарная грязь
const char *thealth_state_text(const THealth *h);

// ── Значок и полоска ────────────────────────────────────────────────────────
// Полоска появляется после изменения состояния и медленно исчезает.
void thealth_draw_bar(const THealth *h);

// Изменить репутацию (награда за добрые/злые дела).
void thealth_reputation(THealth *h, float delta);

#endif // T_HEALTH_H

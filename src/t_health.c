// =============================================================================
//  t_health.c — раны, гной, медленное восстановление
// =============================================================================
#include "t_health.h"
#include "t_hud.h"
#include "t_log.h"

void thealth_init(THealth *h, float hp_max)
{
    if (!h) return;
    memset(h, 0, sizeof(*h));
    h->hp_max = (hp_max > 1.0f) ? hp_max : 100.0f;
    h->hp = h->hp_max;
    h->last_event = THEALTH_EV_NONE;
    h->last_event_time = 999.0f;
}

// -----------------------------------------------------------------------------
//  Урон
// -----------------------------------------------------------------------------
void thealth_damage(THealth *h, float amount, int wounds_add)
{
    if (!h) return;

    if (amount > 0.0f)
    {
        h->hp -= amount;
        if (h->hp < 0.0f) h->hp = 0.0f;

        h->since_damage = 0.0f;
        h->bar_timer = 4.0f;
        h->flash_timer = 0.45f;
        h->last_event = THEALTH_EV_DAMAGE;
        h->last_event_time = 0.0f;
    }

    // Добавляем раны: каждая открытая рана начинает гноиться.
    for (int i = 0; i < wounds_add && h->wounds < THEALTH_MAX_WOUNDS; i++)
    {
        int slot = h->wounds++;
        h->dirt[slot] = 0.12f;      // только что — уже не стерильно
        h->bandaged[slot] = false;
        h->age[slot] = 0.0f;
    }

    TLOG_INFO("урон %.0f: здоровье %.0f/%.0f, ран %d",
              amount, h->hp, h->hp_max, h->wounds);
}

void thealth_heal(THealth *h, float amount)
{
    if (!h || amount <= 0.0f) return;

    float before = h->hp;
    h->hp += amount;
    if (h->hp > h->hp_max) h->hp = h->hp_max;

    if (h->hp > before)
    {
        h->bar_timer = 3.0f;
        h->last_event = THEALTH_EV_HEAL;
        h->last_event_time = 0.0f;
    }
}

// -----------------------------------------------------------------------------
//  Бинтование
// -----------------------------------------------------------------------------
bool thealth_has_wounds(const THealth *h)
{
    return h && h->wounds > 0;
}

bool thealth_needs_bandage(const THealth *h)
{
    if (!h) return false;
    for (int i = 0; i < h->wounds; i++)
        if (!h->bandaged[i]) return true;
    return false;
}

int thealth_bandage(THealth *h)
{
    if (!h) return -1;

    // Перевязываем самую грязную и незабинтованную рану.
    int pick = -1;
    float worst = -1.0f;

    for (int i = 0; i < h->wounds; i++)
    {
        if (h->bandaged[i]) continue;
        if (h->dirt[i] > worst) { worst = h->dirt[i]; pick = i; }
    }

    if (pick < 0) return -1;

    h->bandaged[pick] = true;
    h->bar_timer = 3.0f;
    h->last_event = THEALTH_EV_BANDAGE;
    h->last_event_time = 0.0f;

    TLOG_INFO("рана %d перевязана (грязь была %.2f)", pick, h->dirt[pick]);
    return pick;
}

// -----------------------------------------------------------------------------
//  Каждый кадр
// -----------------------------------------------------------------------------
void thealth_update(THealth *h, float dt)
{
    if (!h || dt <= 0.0f) return;

    h->since_damage += dt;
    h->last_event_time += dt;

    if (h->bar_timer > 0.0f) h->bar_timer -= dt;
    if (h->flash_timer > 0.0f) h->flash_timer -= dt;

    // ---- Раны: грязь и заживление -------------------------------------------
    bool any_fester = false;
    bool dirty_open  = false;

    for (int i = 0; i < h->wounds; i++)
    {
        h->age[i] += dt;

        if (!h->bandaged[i])
        {
            // Пока рана открыта, грязь растёт — и тем быстрее, чем она грязнее
            h->dirt[i] += THEALTH_DIRT_RATE*dt*(1.0f + h->dirt[i]*1.5f);
            if (h->dirt[i] > THEALTH_DIRT_MAX) h->dirt[i] = THEALTH_DIRT_MAX;

            if (h->dirt[i] > 0.55f) any_fester = true;
            if (h->dirt[i] > 0.25f) dirty_open = true;
        }
        else
        {
            // Перевязанная рана потихоньку очищается и через время закрывается
            h->dirt[i] -= THEALTH_DIRT_RATE*0.55f*dt;
            if (h->dirt[i] < 0.0f) h->dirt[i] = 0.0f;
        }
    }

    // Заживление: чистая перевязанная рана через THEALTH_WOUND_HEAL секунд
    // исчезает совсем (при условии, что она не гноится).
    for (int i = 0; i < h->wounds; i++)
    {
        if (!h->bandaged[i]) continue;
        if (h->dirt[i] > 0.20f) continue;
        if (h->age[i] < THEALTH_WOUND_HEAL) continue;

        // Убираем рану, сдвигая остальные
        for (int k = i; k < h->wounds - 1; k++)
        {
            h->dirt[k] = h->dirt[k + 1];
            h->bandaged[k] = h->bandaged[k + 1];
            h->age[k] = h->age[k + 1];
        }
        h->wounds--;

        h->bar_timer = 3.0f;
        h->last_event = THEALTH_EV_WOUND_HEALED;
        h->last_event_time = 0.0f;

        TLOG_INFO("рана зажила, осталось ран: %d", h->wounds);
        i--;
    }

    // ---- Гной съедает здоровье ----------------------------------------------
    if (any_fester && h->hp > 0.0f)
    {
        float leak = 0.0f;
        for (int i = 0; i < h->wounds; i++)
            if (!h->bandaged[i] && h->dirt[i] > 0.5f)
                leak += THEALTH_FESTER_RATE*(h->dirt[i] - 0.5f)*2.0f;

        if (leak > 0.0f)
        {
            h->hp -= leak*dt;
            if (h->hp < 0.0f) h->hp = 0.0f;

            h->bar_timer = 2.5f;
            if (h->last_event != THEALTH_EV_DAMAGE)
            {
                h->last_event = THEALTH_EV_FESTER;
                h->last_event_time = 0.0f;
            }
        }
    }

    // ---- Восстановление ------------------------------------------------------
    // Только если: давно не били, нет открытых грязных ран, и мы живы.
    bool can_regen = (h->since_damage > THEALTH_REGEN_DELAY)
                   && !dirty_open
                   && !any_fester
                   && h->hp > 0.0f
                   && h->hp < h->hp_max;

    if (can_regen)
    {
        h->hp += THEALTH_REGEN_RATE*dt;
        if (h->hp > h->hp_max) h->hp = h->hp_max;
        h->regen_total += THEALTH_REGEN_RATE*dt;

        // Полоску не дёргаем каждый кадр — только когда дело идёт заметно
        if (h->last_event != THEALTH_EV_REGEN)
        {
            h->bar_timer = 2.5f;
            h->last_event = THEALTH_EV_REGEN;
            h->last_event_time = 0.0f;
        }
    }
}

// -----------------------------------------------------------------------------
//  Что показать словами
// -----------------------------------------------------------------------------
float thealth_fraction(const THealth *h)
{
    if (!h || h->hp_max <= 0.0f) return 0.0f;
    float f = h->hp/h->hp_max;
    return (f < 0.0f) ? 0.0f : (f > 1.0f ? 1.0f : f);
}

float thealth_dirt_total(const THealth *h)
{
    if (!h) return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < h->wounds; i++) sum += h->dirt[i];
    return sum;
}

const char *thealth_state_text(const THealth *h)
{
    if (!h) return "";
    if (h->hp <= 0.0f) return "мёртв";

    for (int i = 0; i < h->wounds; i++)
        if (!h->bandaged[i] && h->dirt[i] > 0.55f) return "рана гноится";

    for (int i = 0; i < h->wounds; i++)
        if (!h->bandaged[i]) return "рана открыта";

    if (h->wounds > 0) return "перевязано";

    if (thealth_fraction(h) < 0.999f) return "заживает";
    return "";
}

// -----------------------------------------------------------------------------
//  Полоска здоровья
// -----------------------------------------------------------------------------
//  Появляется при изменении состояния (урон, лечение, гной, заживление) и
//  плавно тает. Постоянно на экране не висит — так просил заказчик: полоска
//  нужна как «событие», а не как вечная цифра.
//
//  Вид: слева слово «Здоровье», справа от него узкая шкала с рваным краем
//  (как на скриншотах референса): тёмная подложка, красная заливка,
//  серая «грязь» поверх — видно, сколько здоровья сейчас съедает гной.
void thealth_draw_bar(const THealth *h)
{
    if (!h) return;
    if (h->bar_timer <= 0.0f) return;
    if (!thud_font_ready()) return;

    const int sw = GetScreenWidth();
    const int sh = GetScreenHeight();

    // Прозрачность: последние 1.2 секунды таем
    float alpha = (h->bar_timer > 1.2f) ? 1.0f : (h->bar_timer/1.2f);
    if (alpha < 0.02f) return;

    const float bar_w = 210.0f;
    const float bar_h = 11.0f;
    const float x = 28.0f;
    const float y = (float)sh - 120.0f;

    unsigned char a = (unsigned char)(alpha*255.0f);

    // Название
    thud_draw_text("Здоровье", (Vector2){ x, y - 20.0f }, 17.0f,
                   (Color){ 226, 214, 186, a });

    // Подложка
    DrawRectangle((int)x, (int)y, (int)bar_w, (int)bar_h,
                  (Color){ 16, 14, 16, (unsigned char)(a*200/255) });

    // Сколько осталось
    float frac = thealth_fraction(h);
    int fill = (int)(bar_w*frac);

    // Цвет: зелёный -> жёлтый -> красный по мере потери
    Color fill_color;
    if (frac > 0.6f)      fill_color = (Color){ 150, 176, 96, a };
    else if (frac > 0.3f) fill_color = (Color){ 200, 160, 70, a };
    else                  fill_color = (Color){ 190, 70, 60, a };

    DrawRectangle((int)x, (int)y, fill, (int)bar_h, fill_color);

    // Гной: серая полоса поверх, показывает, сколько ещё будет съедено
    float dirt = thealth_dirt_total(h);
    if (dirt > 0.01f)
    {
        float dirt_frac = dirt/(float)THEALTH_MAX_WOUNDS;
        if (dirt_frac > 1.0f) dirt_frac = 1.0f;
        int dw = (int)(bar_w*dirt_frac);
        DrawRectangle((int)x, (int)y + (int)bar_h - 4, dw, 4,
                      (Color){ 120, 116, 108, (unsigned char)(a*220/255) });
    }

    // Рваный край, как на референсе: короткие штрихи по краю заполнения
    for (int i = 0; i < 5; i++)
    {
        int n = (i*37) % (fill > 4 ? fill - 2 : 1);
        DrawRectangle((int)x + n, (int)y - 2, 1, (int)bar_h + 4,
                      (Color){ 12, 11, 12, (unsigned char)(a*180/255) });
    }

    // Рамка
    DrawRectangleLines((int)x, (int)y, (int)bar_w, (int)bar_h,
                       (Color){ 120, 110, 90, a });

    // Слова о состоянии
    const char *state = thealth_state_text(h);
    if (state[0])
    {
        Color c = (Color){ 210, 190, 150, a };
        if (!strcmp(state, "рана гноится")) c = (Color){ 200, 110, 90, a };

        thud_draw_text(state, (Vector2){ x, y + 16.0f }, 16.0f, c);
    }

    // Вспышка красным по краям при уроне
    if (h->flash_timer > 0.0f)
    {
        unsigned char fa = (unsigned char)(h->flash_timer/0.45f*90.0f);
        DrawRectangle(0, 0, sw, 6, (Color){ 150, 20, 20, fa });
        DrawRectangle(0, sh - 6, sw, 6, (Color){ 150, 20, 20, fa });
        DrawRectangle(0, 0, 6, sh, (Color){ 150, 20, 20, fa });
        DrawRectangle(sw - 6, 0, 6, sh, (Color){ 150, 20, 20, fa });
    }
}

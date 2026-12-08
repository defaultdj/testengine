// =============================================================================
//  t_health.c — раны, гной, медленное восстановление
// =============================================================================
#include "t_health.h"
#include "t_hud.h"
#include "t_log.h"

void thealth_reputation(THealth *h, float delta)
{
    if (!h) return;
    h->reputation += delta;
    if (h->reputation > 100.0f) h->reputation = 100.0f;
    if (h->reputation < -100.0f) h->reputation = -100.0f;

    h->bar_timer = 4.0f;
    h->last_event = (delta >= 0.0f) ? THEALTH_EV_HEAL : THEALTH_EV_DAMAGE;
    h->last_event_time = 0.0f;
}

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

// Снять гной с открытых ран (полынь, настойка). Возвращает, сколько ран
// очищено и насколько упал суммарный гной (0..1 на каждую рану).
//
//  Зачем отдельная функция: раньше это делалось прямо в t_inventory.c, и
//  полоска здоровья не появлялась — bar_timer никто не взводил, потому что
//  thealth_heal(0.0f) выходит сразу. Игрок лечил гной и не видел никакого
//  подтверждения, кроме строчки текста в сумке.
void thealth_cure(THealth *h, float keep_fraction)
{
    if (!h) return;

    if (keep_fraction < 0.0f) keep_fraction = 0.0f;
    if (keep_fraction > 1.0f) keep_fraction = 1.0f;

    int cured = 0;

    for (int i = 0; i < h->wounds; i++)
    {
        if (h->dirt[i] <= 0.05f) continue;
        h->dirt[i] *= keep_fraction;
        cured++;
    }

    if (cured > 0)
    {
        // Полоска должна показаться: иначе непонятно, подействовало ли.
        h->bar_timer = 3.0f;
        h->last_event = THEALTH_EV_HEAL;
        h->last_event_time = 0.0f;

        TLOG_INFO("гной снят с ран: %d, осталось %.2f", cured, (double)thealth_dirt_total(h));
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
//  По референсу заказчика: слева мелкая подпись, справа от неё длинная
//  шкала. Появляется при изменении состояния (урон, лечение, гной,
//  заживление) и плавно тает. Репутация висит чуть выше и появляется, когда
//  её меняют.
//
//  Шкала выглядит «рваной»: заливка не сплошная, а с неровным краем —
//  как на скриншотах. Делается дешёво: несколько коротких полосок поверх.
// -----------------------------------------------------------------------------
static void draw_ragged_bar(float x, float y, float w, float h,
                            float frac, Color fill, unsigned char a)
{
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;

    // Подложка
    DrawRectangle((int)x, (int)y, (int)w, (int)h,
                  (Color){ 14, 12, 14, (unsigned char)(a*190/255) });

    int filled = (int)(w*frac);

    // Заливка
    if (filled > 0)
        DrawRectangle((int)x, (int)y, filled, (int)h, fill);

    // «Рваный» верхний край: тёмные штрихи, всегда одни и те же
    // (без случайности, чтобы не мерцало между кадрами)
    if (filled > 3)
    {
        const int step = 11;
        for (int i = 0; i < filled; i += step)
        {
            int h2 = 1 + ((i*7) % 3);
            DrawRectangle((int)x + i, (int)y, 2, h2,
                          (Color){ 12, 11, 12, (unsigned char)(a*150/255) });
            DrawRectangle((int)x + i + 4, (int)y + (int)h - h2, 2, h2,
                          (Color){ 12, 11, 12, (unsigned char)(a*120/255) });
        }
    }

    // Тёмный край в конце заливки — «обрыв»
    if (filled > 2 && filled < (int)w)
        DrawRectangle((int)x + filled - 1, (int)y, 2, (int)h,
                      (Color){ 10, 9, 10, (unsigned char)(a*200/255) });

    // Рамка
    DrawRectangleLines((int)x, (int)y, (int)w, (int)h,
                       (Color){ 110, 100, 82, a });
}

void thealth_draw_bar(const THealth *h)
{
    if (!h) return;
    if (!thud_font_ready()) return;
    if (h->bar_timer <= 0.0f) return;

    const int sh = GetScreenHeight();

    // Прозрачность: последние 1.2 секунды таем
    float alpha = (h->bar_timer > 1.2f) ? 1.0f : (h->bar_timer/1.2f);
    if (alpha < 0.02f) return;

    unsigned char a = (unsigned char)(alpha*255.0f);

    const float bar_w = 232.0f;
    const float bar_h = 9.0f;
    const float x = 30.0f;
    const float label_x = x;
    const float bar_x = x + 108.0f;
    const float base_y = (float)sh - 116.0f;

    // ---- Репутация (выше) ----------------------------------------------------
    {
        float ry = base_y - 26.0f;

        thud_draw_text("Репутация", (Vector2){ label_x, ry - 2.0f }, 15.0f,
                       (Color){ 214, 196, 160, a });

        // Двухцветная: плохая — красная от центра влево, хорошая — светлая
        float f = (h->reputation + 100.0f)*0.5f;      // 0..1
        Color rc = (h->reputation >= 0.0f) ? (Color){ 206, 196, 176, a }
                                           : (Color){ 176, 74, 60, a };
        draw_ragged_bar(bar_x, ry, bar_w, 7.0f, f, rc, a);
    }

    // ---- Здоровье ------------------------------------------------------------
    thud_draw_text("Здоровье", (Vector2){ label_x, base_y - 2.0f }, 15.0f,
                   (Color){ 226, 214, 186, a });

    float frac = thealth_fraction(h);

    Color fill;
    if (frac > 0.6f)      fill = (Color){ 148, 170, 96, a };
    else if (frac > 0.3f) fill = (Color){ 198, 158, 72, a };
    else                  fill = (Color){ 186, 68, 58, a };

    draw_ragged_bar(bar_x, base_y, bar_w, bar_h, frac, fill, a);

    // Гной — серая полоса снизу шкалы: показывает, сколько здоровья ещё утечёт
    float dirt = thealth_dirt_total(h);
    if (dirt > 0.01f)
    {
        float dirt_frac = dirt/(float)THEALTH_MAX_WOUNDS;
        if (dirt_frac > 1.0f) dirt_frac = 1.0f;

        int dw = (int)(bar_w*dirt_frac);
        DrawRectangle((int)bar_x, (int)base_y + (int)bar_h - 3, dw, 3,
                      (Color){ 126, 120, 110, (unsigned char)(a*220/255) });
    }

    // Слова о состоянии — под шкалой здоровья
    const char *state = thealth_state_text(h);
    if (state[0])
    {
        Color c = (Color){ 200, 186, 152, a };
        if (!strcmp(state, "рана гноится")) c = (Color){ 198, 104, 88, a };

        thud_draw_text(state, (Vector2){ bar_x, base_y + 14.0f }, 14.0f, c);
    }

    // Вспышка красным по краям при уроне
    if (h->flash_timer > 0.0f)
    {
        int sw = GetScreenWidth();
        unsigned char fa = (unsigned char)(h->flash_timer/0.45f*90.0f);

        DrawRectangle(0, 0, sw, 6, (Color){ 150, 20, 20, fa });
        DrawRectangle(0, sh - 6, sw, 6, (Color){ 150, 20, 20, fa });
        DrawRectangle(0, 0, 6, sh, (Color){ 150, 20, 20, fa });
        DrawRectangle(sw - 6, 0, 6, sh, (Color){ 150, 20, 20, fa });
    }
}

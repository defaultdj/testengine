// =============================================================================
//  t_mine.c — добыча руды: кирка, удары, что выпадает
// =============================================================================
//  Правила и числа — в заголовке. Здесь только их исполнение.
//
//  Почему ни одной картинки и ни одного звука: это то, что можно проверить
//  числами. «Стук кирки» и «блёстки руды» рисуются/играются в main.c, а
//  «сколько осталось и что выпало» — здесь, и это ловится тестами.
// =============================================================================
#include "t_mine.h"

#include <stdio.h>

void tmine_init(TMine *m)
{
    if (!m) return;

    m->vein_hp = TMINE_VEIN_HP;
    m->vein_spent = false;
}

void tpick_init(TPick *p)
{
    if (!p) return;
    p->hp = TMINE_PICK_HP;
}

bool tmine_can_mine(const TPick *pick)
{
    return pick && pick->hp > 0;
}

int tmine_vein_left(const TMine *m)
{
    if (!m || m->vein_spent) return 0;
    return m->vein_hp > 0 ? m->vein_hp : 0;
}

TMineResult tmine_strike(TMine *m, TPick *pick)
{
    if (!m || !pick) return TMINE_HIT_NOTHING;

    // 1) Жила выработана: бить не по чему. Это не ошибка игрока — он просто
    //    ткнул в пустую породу, и молчать об этом нельзя (рамка скажет).
    if (m->vein_spent) return TMINE_HIT_NOTHING;

    // 2) Кирки нет. Отдельная ветка, а не «удар в минус»: сломанная кирка не
    //    должна ломаться ещё раз и не должна отдавать руду.
    if (pick->hp <= 0) return TMINE_HIT_NOTHING;

    // 3) Удар проходит. Кирка тупится ВСЕГДА, даже если жила ещё цела:
    //    иначе можно было бы «добить» жилу бесплатной киркой.
    m->vein_hp--;
    pick->hp--;

    // 4) Кирка кончилась — она сломалась, и руда не падает. Именно в этом
    //    порядке, а не «сперва руда, потом проверка»: иначе последний удар
    //    сломанной киркой всё равно приносил бы добычу.
    if (pick->hp <= 0) return TMINE_HIT_PICK_BROKE;

    // 5) Жила кончилась — вот теперь руда. Проверка ПОСЛЕ кирки нарочно:
    //    если удар сломал кирку и добил жилу одновременно, игрок остаётся
    //    ни с чем (см. пункт 4 в заголовке). Жила при этом всё равно
    //    считается выработанной — руда в ней была, её просто не добыть.
    if (m->vein_hp <= 0)
    {
        m->vein_spent = true;
        return TMINE_HIT_VEIN_EMPTY;
    }

    return TMINE_HIT_ORE;
}

int tmine_vein_text(const TMine *m, char *buf, int cap)
{
    if (!buf || cap <= 0) return 0;

    if (!m || m->vein_spent || m->vein_hp <= 0)
    {
        // «выработано», а не «пусто»: у сундука «пусто» значит «ничего не
        // было», а жила была и кончилась. Это разные вещи, и путать их
        // нельзя — так же, как у грядки «сорвано» и «не выросло».
        return snprintf(buf, (size_t)cap, "выработано");
    }

    return snprintf(buf, (size_t)cap, "жила %d/%d", m->vein_hp, TMINE_VEIN_HP);
}

int tmine_pick_text(const TPick *pick, char *buf, int cap)
{
    if (!buf || cap <= 0) return 0;

    if (!pick || pick->hp <= 0) return snprintf(buf, (size_t)cap, "кирка сломана");

    return snprintf(buf, (size_t)cap, "кирка %d/%d", pick->hp, TMINE_PICK_HP);
}

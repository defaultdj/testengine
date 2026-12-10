// =============================================================================
//  t_intertext.c — что написать на рамке и в панели: подписи, причины, тон
// =============================================================================
//  Вынесено из t_interact.c: это чистые строки и цвета, им не нужны ни мир,
//  ни модели, ни GL. Держать их рядом с поиском в прицеле было дорого —
//  файл перевалил за 2500 строк.
//
//  Зачем отдельно от отрисовки: пока строка действия собиралась внутри
//  tinter_draw_focus_frame, ни один тест не замечал, что причина
//  недоступности перестала выводиться. Теперь её можно позвать без окна.
// =============================================================================
#include "t_interact.h"


// Строка действия на рамке: «[E] сорвать», «[E] поговорить» и т.д.
//
//  Вынесено из отрисовки, чтобы это можно было ПРОВЕРИТЬ: пока строка
//  собиралась внутри tinter_draw_focus_frame, ни один тест не замечал,
//  что причина недоступности перестала выводиться — ровно так же, как
//  раньше не замечалось решение «рисовать ли рамку вообще».
void tinter_frame_action_text_pick(const TInterObject *o, const TPick *pick,
                                   char *out, int cap)
{
    if (!out || cap <= 0) return;

    out[0] = '\0';
    if (!o) return;

    // Недоступно — на рамке ПРИЧИНА, а не обещание нажать.
    char deny[48];

    if (tinter_unavailable_reason_pick(o, pick, deny, sizeof(deny)))
    {
        snprintf(out, cap, "%s", deny);
        return;
    }

    if (o->kind == THING_PLANT)
        snprintf(out, cap, "[E] сорвать");
    else if (o->kind == THING_CHEST)
        snprintf(out, cap, "[E] открыть");
    else if (o->kind == THING_CABINET)
        snprintf(out, cap, "[E] обыскать");
    else if (o->kind == THING_NOTE)
        snprintf(out, cap, "[E] прочитать");
    else if (o->kind == THING_DOOR)
        snprintf(out, cap, "[E] дверь");
    else if (o->kind == THING_NPC)
        snprintf(out, cap, o->shop[0] ? "[E] торговать" : "[E] поговорить");
    else if (o->kind == THING_ORE)
        //  «держать» в подсказке не для красоты: один удар — это 1.1 с
        //  удержания, и игрок должен знать об этом ДО, а не удивляться,
        //  что E «не работает».
        snprintf(out, cap, "[E] держать — бить киркой");
}

//  Совместимость: у остальных видов кирка не нужна, и старые вызовы
//  остаются как были. Жила обязана звать версию с _pick — иначе на рамке
//  «кирка сломана» не появится.
void tinter_frame_action_text(const TInterObject *o, char *out, int cap)
{
    tinter_frame_action_text_pick(o, NULL, out, cap);
}

// ---- Слой данных ------------------------------------------------------------
//
//  Строка состояния — это то, чего раньше не было вовсе: рамка показывала
//  ЧТО можно сделать, но не говорила, В КАКОМ СОСТОЯНИИ цель. Из-за этого
//  игрок читал «[E] открыть» на уже открытом сундуке и жал E, чтобы узнать
//  «пусто». Deus Ex говорил состояние сразу.
void tinter_status_text_pick(const TInterObject *o, TInterCover cover,
                             const TPick *pick, char *out, int cap)
{
    if (!out || cap <= 0) return;

    out[0] = '\0';
    if (!o) return;

    //  Перекрытое важнее всего остального: если игрок не видит предмет, то
    //  «пусто» — знание, которого у него быть не может. Прибор честно
    //  говорит «нет сигнала», а не пересказывает содержимое.
    if (cover == TINTER_COVER_HIDDEN)
    {
        snprintf(out, cap, "НЕТ СИГНАЛА");
        return;
    }

    if (cover == TINTER_COVER_PARTIAL)
    {
        snprintf(out, cap, "ПЕРЕКРЫТО");
        return;
    }

    //  Дальше — состояние самого объекта. Слова короткие: панель узкая, а
    //  игрок читает её на ходу.
    switch (o->kind)
    {
        case THING_PLANT:
            if (o->used)
                snprintf(out, cap, "РАСТЁТ ЗАНОВО");
            else if (o->regrow_grow < 1.0f)
                //  Процент, а не «ещё не выросло»: видно, что рост идёт, и
                //  видно, сколько ждать. Разница между «через секунду» и
                //  «никогда» — это разница между ожиданием и уходом.
                snprintf(out, cap, "РАСТЁТ %d%%", (int)(o->regrow_grow*100.0f + 0.5f));
            else
                snprintf(out, cap, "ГОТОВО");
            break;

        case THING_ORE:
        {
            //  На панели — состояние ЖИЛЫ и остаток кирки. Одно без другого
            //  бесполезно: «жила 4/6» без «кирка 2/20» обещает добычу, которой
            //  не будет через два удара.
            char vein[32], pick_s[32];
            tmine_vein_text(&o->mine, vein, sizeof(vein));
            tmine_pick_text(pick, pick_s, sizeof(pick_s));
            snprintf(out, cap, "%s, %s", vein, pick_s);
            break;
        }

        case THING_CHEST:   snprintf(out, cap, o->used ? "ПУСТО" : "ЗАКРЫТО"); break;
        case THING_CABINET: snprintf(out, cap, o->used ? "ОБЫСКАНО" : "ЗАКРЫТО"); break;
        case THING_DOOR:    snprintf(out, cap, o->used ? "ОТКРЫТА" : "ЗАКРЫТА"); break;
        case THING_NOTE:    snprintf(out, cap, "ТЕКСТ"); break;

        case THING_NPC:
            //  «Молчит» — не пустая строка, а честное состояние: с человеком
            //  без разговора взаимодействия нет, и это надо узнать ДО E.
            if (!o->dialog[0]) snprintf(out, cap, "МОЛЧИТ");
            else if (o->shop[0]) snprintf(out, cap, "ТОРГОВЕЦ");
            else snprintf(out, cap, "ЧЕЛОВЕК");
            break;

        default: snprintf(out, cap, "—"); break;
    }
}

//  Совместимость для всех, кому кирка не нужна (и для старых тестов):
//  у жилы без инструмента остаток кирки не показывается, и это честнее,
//  чем показать чужой.
void tinter_status_text(const TInterObject *o, TInterCover cover, char *out, int cap)
{
    tinter_status_text_pick(o, cover, NULL, out, cap);
}


Color tinter_status_color(TInterCover cover, const TInterObject *o)
{
    //  Палитра намеренно скупая: прибор не раскрашивает мир в светофор.
    //  Красный — только отказ, зелёный — только «можно брать».
    if (cover == TINTER_COVER_HIDDEN)  return (Color){ 120, 122, 118, 255 };
    if (cover == TINTER_COVER_PARTIAL) return (Color){ 176, 150, 96, 255 };

    if (!o) return (Color){ 150, 146, 136, 255 };

    if (tinter_unavailable_reason(o, NULL, 0)) return (Color){ 176, 96, 76, 255 };

    if (o->kind == THING_PLANT && o->regrow_grow < 1.0f)
        return (Color){ 176, 150, 96, 255 };     // ещё растёт — не отказ, а ожидание

    return (Color){ 158, 190, 132, 255 };        // спокойный зелёный «доступно»
}

int tinter_panel_lines(const TInteract *in, const TInterObject *o, TInterCover cover,
                       char out[TINTER_PANEL_MAX][TINTER_PANEL_TEXT],
                       Color cols[TINTER_PANEL_MAX], int max)
{
    if (!in || !o || !out || max <= 0) return 0;

    if (max > TINTER_PANEL_MAX) max = TINTER_PANEL_MAX;

    int n = 0;

    //  Собираем строку в запасной буфер и режем по границе UTF-8:
    //  snprintf режет по БАЙТУ, а кириллица — два байта. Иначе последняя
    //  строка панели заканчивалась половинкой буквы (известный долг).
    #define PANEL_ROW(COLOR, ...) do { \
        if (n < max) { \
            char _tmp[256]; \
            snprintf(_tmp, sizeof(_tmp), __VA_ARGS__); \
            tstr_utf8_copy(out[n], TINTER_PANEL_TEXT, _tmp); \
            if (cols) cols[n] = (COLOR); \
            n++; \
        } \
    } while (0)

    const Color c_head  = { 226, 220, 200, 255 };
    const Color c_dim   = { 150, 146, 130, 255 };
    const Color c_ready = tinter_status_color(cover, o);

    //  Строка 1 — НАЗВАНИЕ. Не «что это по виду», а имя конкретной вещи:
    //  игрок уже понял, что это сундук, ему нужно «сундук у лестницы».
    PANEL_ROW(c_head, "%s", o->title[0] ? o->title : o->name);

    //  Строка 2 — вид и дистанция. Дистанция нужна не для красоты: по ней
    //  игрок понимает, дотянется ли он, НЕ подходя. Это та экономия шагов,
    //  за которую Deus Ex и любили.
    {
        char dist[24];
        float m = tinter_reach_to_box(o, in->frame_eye);
        tinter_distance_text(m, dist, sizeof(dist));

        PANEL_ROW(c_dim, "%s · %s", tinter_kind_name(o->kind), dist);
    }

    //  Строка 3 — СОСТОЯНИЕ. Самое важное: именно её раньше не было.
    {
        char st[48];
        tinter_status_text_pick(o, cover, &in->pick, st, sizeof(st));
        PANEL_ROW(c_ready, "%s", st);
    }

    //  Строка 4 — ЧЕЛОВЕК: отношение, если его знает main.c. У предметов
    //  строки нет вовсе, а не пустая строка: пустая строка на панели — это
    //  дырка, которая сбивает высоту.
    if (o->kind == THING_NPC && in->npc_mood[0])
        PANEL_ROW(c_dim, "%s", in->npc_mood);

    //  Строка 5 — что человек говорит прямо сейчас. Одна строка, не больше:
    //  панель рядом с рамкой, а не диалоговое окно.
    if (o->kind == THING_NPC && in->npc_line[0])
        PANEL_ROW(c_dim, "«%.40s»", in->npc_line);

    #undef PANEL_ROW

    return n;
}

void tinter_distance_text(float meters, char *out, int cap)
{
    if (!out || cap <= 0) return;

    if (meters < 0.0f) meters = 0.0f;

    //  До 10 м — с десятыми: на вытянутой руке разница между 0.6 и 0.9 м
    //  читается. Дальше десятые — шум, и они только мешают схватить число.
    if (meters < 10.0f) snprintf(out, cap, "%.1f м", (double)meters);
    else                snprintf(out, cap, "%d м", (int)(meters + 0.5f));
}

//  Отношение человека — из репутации, но словами. Число «+12» игрок не
//  переводит в чувство, а «насторожен» — понимает сразу.
static const char *mood_word(float reputation)
{
    if (reputation >=  60.0f) return "СВОЙ";
    if (reputation >=  20.0f) return "ДРУЖЕЛЮБЕН";
    if (reputation >  -20.0f) return "НАСТОРОЖЕН";
    if (reputation >  -60.0f) return "НЕДОВЕРЧИВ";
    return "ВРАГ";
}
const char *tinter_mood_word(float reputation)
{
    return mood_word(reputation);
}

void tinter_set_npc_mood(TInteract *in, const char *text)
{
    if (!in) return;
    snprintf(in->npc_mood, sizeof(in->npc_mood), "%s", text ? text : "");
}

void tinter_set_npc_line(TInteract *in, const char *text)
{
    if (!in) return;
    snprintf(in->npc_line, sizeof(in->npc_line), "%s", text ? text : "");
}

// Почему объект сейчас недоступен. Пусто — доступен.
//
//  Раньше «нельзя» показывалось ТОЛЬКО после нажатия: игрок жал E, получал
//  «пусто» и шёл дальше. Теперь причина видна ДО нажатия, прямо на рамке:
//  приглушённый контур + строка вместо действия. Это тот же принцип, что
//  с подсказкой у торговца: текст обязан называть то, что произойдёт.
bool tinter_unavailable_reason(const TInterObject *o, char *out, int cap)
{
    // out может быть NULL (рамке иногда нужен только ответ «да/нет») —
    // писать в него нельзя, но ответ вернуть обязаны.
    if (out && cap > 0) out[0] = '\0';
    if (!o) return false;

    const char *why = NULL;

    switch (o->kind)
    {
        case THING_PLANT:
            //  Сорвано — значит «растёт заново»: грядка не «пустая», она
            //  ждёт следующего дня. Слово «сорвано» игрок читал как
            //  «здесь больше ничего не будет», а это неправда.
            if (o->used) why = "растёт заново";
            //  Только что выросший куст ещё выходит из земли: сорвать его
            //  нельзя, и сказать об этом надо честно, а не молча отказать.
            else if (o->regrow_grow < 1.0f) why = "ещё не выросло";
            break;

        case THING_CHEST:
            if (o->used) why = "пусто";
            break;

        case THING_CABINET:
            if (o->used) why = "уже обыскано";
            break;

        case THING_ORE:
            //  Две разные причины, и обе нужны игроку по-разному:
            //  «выработано» — идти дальше, «нужна кирка» — идти за киркой.
            //  Слить их в одно «нельзя» значило бы отправить за инструментом
            //  на пустую жилу, а это ложь.
            //  Про кирку здесь ничего: у функции нет доступа к игроку.
            //  См. tinter_unavailable_reason_pick ниже — она добавляет
            //  «кирка сломана» и зовётся из tinter_use_ex.
            if (o->mine.vein_spent) why = "выработано";
            break;

        //  Дверь СЮДА не попадает намеренно: в этом движке она открывается
        //  и закрывается по нажатию (см. tinter_use, THING_DOOR), и
        //  объявлять её «запертой» значило бы соврать в подсказке. Первая
        //  версия этой функции так и делала — поймал тест.


        case THING_NPC:
            if (!o->dialog[0]) why = "молчит";
            break;

        default: break;
    }

    if (!why) return false;

    if (out && cap > 0) snprintf(out, cap, "%s", why);

    return true;
}

bool tinter_unavailable_reason_pick(const TInterObject *o, const TPick *pick,
                                   char *out, int cap)
{
    if (out && cap > 0) out[0] = '\0';
    if (!o) return false;

    //  Сперва общие причины (выработано / растение не выросло), потом своя:
    //  порядок важен. «Жила выработана» остаётся правдой и при сломанной
    //  кирке, и отправлять игрока за инструментом на пустую жилу нельзя.
    if (tinter_unavailable_reason(o, out, cap)) return true;

    if (o->kind == THING_ORE && !tmine_can_mine(pick))
    {
        if (out && cap > 0) snprintf(out, cap, "кирка сломана");
        return true;
    }

    return false;
}

const char *tinter_kind_name(TThingKind kind)
{
    switch (kind)
    {
        case THING_CHEST:   return "сундук";
        case THING_CABINET: return "шкаф";
        case THING_PLANT:   return "растение";
        case THING_DOOR:    return "дверь";
        case THING_NOTE:    return "записка";
        case THING_NPC:     return "человек";
        case THING_ORE:     return "руда";
        default:            return "предмет";
    }
}

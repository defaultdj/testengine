// =============================================================================
//  t_interact.c — объекты взаимодействия: поиск в прицеле, действие по E
// =============================================================================
#include "t_interact.h"
#include "t_npc.h"
#include "t_math.h"
#include "t_log.h"
#include "t_hud.h"
#include "t_herb.h"
#include "rlgl.h"

// -----------------------------------------------------------------------------
//  Мир и «за укрытием»
// -----------------------------------------------------------------------------
//  Указатель на карту ставит main.c один раз (tinter_set_level). Живёт
//  указатель, а не копия: копия карты — 9 КБ × TINTER_MAX_OBJECTS в копиях
//  структур, и они разъедутся при первом же изменении уровня.
static const TLevel *G_level = NULL;

//  Браши карты из TrenchBroom. Если заданы — сетка клеток НЕ используется:
//  в этом формате её никто не заполняет, и tlevel_cell отвечает WALL на
//  любую точку (см. комментарий у tinter_set_world в заголовке).
static const TWorld *G_world = NULL;

void tinter_set_level(const TLevel *lvl)
{
    G_level = lvl;
}

void tinter_set_world(const TWorld *world)
{
    G_world = world;
}

bool tinter_los_blocked(Vector3 eye, Vector3 target, const TLevel *lvl)
{
    //  Карта из TrenchBroom: стены — браши, сетки нет. Это ветка, которой
    //  не хватало (см. историю в заголовке).
    if (G_world) return tworld_segment_blocked(G_world, eye, target);

    if (!lvl) return false;

    Vector3 d = { target.x - eye.x, target.y - eye.y, target.z - eye.z };
    float len = sqrtf(d.x*d.x + d.y*d.y + d.z*d.z);

    if (len < 0.05f) return false;                 // мы уже внутри объекта

    //  Шаг мелкий, но не бесконечный: 2.2 м вытянутой руки дают 5 проб,
    //  дальний предмет — до сотни. Этого достаточно и стоит копейки.
    int steps = (int)(len/TINTER_LOS_STEP) + 1;
    if (steps > 256) steps = 256;

    for (int i = 1; i < steps; i++)
    {
        float t = (float)i/(float)steps;
        int cx, cy;
        tlevel_world_to_cell((Vector3){ eye.x + d.x*t, eye.y + d.y*t, eye.z + d.z*t },
                             &cx, &cy);
        if (!tlevel_is_walkable(lvl, cx, cy)) return true;
    }

    return false;
}

float tinter_visible_fraction(Vector3 eye, Vector3 base, Vector3 target_v,
                              const TLevel *lvl)
{
    const float hx = target_v.x*0.5f;
    const float hz = target_v.z*0.5f;
    const float hy = target_v.y;

    //  8 углов + центр. Центр обязателен: он отвечает на вопрос «смотрю ли я
    //  в предмет или в стену ПЕРЕД предметом» — углы могут быть видны через
    //  щель, пока сама середина закрыта.
    Vector3 probes[9] = {
        { base.x - hx, base.y,        base.z - hz },
        { base.x + hx, base.y,        base.z - hz },
        { base.x - hx, base.y,        base.z + hz },
        { base.x + hx, base.y,        base.z + hz },
        { base.x - hx, base.y + hy,   base.z - hz },
        { base.x + hx, base.y + hy,   base.z - hz },
        { base.x - hx, base.y + hy,   base.z + hz },
        { base.x + hx, base.y + hy,   base.z + hz },
        { base.x,      base.y + hy*0.5f, base.z },
    };

    int seen = 0;

    for (int i = 0; i < 9; i++)
        if (!tinter_los_blocked(eye, probes[i], lvl)) seen++;

    return (float)seen/9.0f;
}

TInterCover tinter_cover_of(float visible)
{
    if (visible <= 0.001f) return TINTER_COVER_HIDDEN;
    if (visible < TINTER_COVER_MIN_VISIBLE) return TINTER_COVER_HIDDEN;
    if (visible < 0.999f) return TINTER_COVER_PARTIAL;

    return TINTER_COVER_NONE;
}

// ---- Занятие человека -------------------------------------------------------
//
//  Каждый человек живёт в своём ритме: длительность одна (иначе поведение
//  непредсказуемо для тестов и для сохранения), а СДВИГ ФАЗЫ свой. Сдвиг —
//  от индекса, поэтому он воспроизводим: повтор кадра и загрузка сохранения
//  дают ту же картину.
//
//  Раньше в проекте на такое место ставили rand() — и получали «на глаз
//  похоже», но невоспроизводимо. Здесь случайность не нужна: нужна разность.
bool tinter_npc_is_busy(int index, float time)
{
    if (index < 0) return false;

    const float cycle = TINTER_WORK_SECONDS + TINTER_REST_SECONDS;
    if (cycle <= 0.0f) return false;

    //  Сдвиг: 1.7 с на человека — не кратно циклу (10 с), поэтому два соседа
    //  никогда не работают синхронно. Именно этого не хватало «живости»:
    //  зал, где все возятся в такт, читается как автомат.
    float t = time + (float)index*1.7f;

    //  Отрицательное время (до первого кадра) не должно давать мусор.
    while (t < 0.0f) t += cycle;

    float phase = fmodf(t, cycle);

    return phase < TINTER_WORK_SECONDS;
}

TInterCover tinter_cover_at(const TInteract *in, int index, Camera3D cam)
{
    if (!in) return TINTER_COVER_NONE;
    if (index < 0 || index >= in->object_count) return TINTER_COVER_NONE;
    if (!G_level) return TINTER_COVER_NONE;

    const TInterObject *o = &in->objects[index];

    return tinter_cover_of(tinter_visible_fraction(cam.position, o->base,
                                                   o->size, G_level));
}

static bool same_word(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

// «полынь» -> «Полынь». Мелочь, но на рамке в Deus Ex слова были с заглавной.
// Осторожно с UTF-8: буквы кириллицы — два байта, трогаем только первый.
static const char *tinter_title_case(const char *src)
{
    static char buf[48];
    snprintf(buf, sizeof(buf), "%s", src ? src : "");

    unsigned char c = (unsigned char)buf[0];

    if (c >= 0xD0 && c <= 0xD1 && buf[1])
    {
        // Кириллица: А-Я = D0 90..AF, а-я = D0 B0..BF и D1 80..8F
        unsigned char lo = (unsigned char)buf[1];
        if (c == 0xD0 && lo >= 0xB0 && lo <= 0xBF) buf[1] = (char)(lo - 0x20);
        else if (c == 0xD1 && lo >= 0x80 && lo <= 0x8F) { buf[0] = (char)0xD0; buf[1] = (char)(lo + 0x10); }
    }
    else if (c >= 'a' && c <= 'z')
    {
        buf[0] = (char)(c - 32);
    }

    return buf;
}

// Плавный доворот: текущий угол на игрока для каждого человека.
// Вынесен из отрисовки в обновление, чтобы за кадр он считался ОДИН раз.
//
//  face_ready — «угол уже известен». Без этого массив начинался с нулей,
//  и в первые полсекунды после запуска все головы синхронно доворачивались
//  от 0° к своему месту, как по команде. Стартовать надо с o->yaw.
//
//  ГРАБЛИ: это статика модуля, а не поля TInteract, поэтому её надо явно
//  сбрасывать в tinter_init. Без сброса второй tinter_init в одном
//  процессе (перезагрузка уровня, серия тестов) оставлял face_ready = true
//  от прошлых объектов, и новые люди доворачивались от ЧУЖОГО угла.
static float face[TINTER_MAX_OBJECTS];
static bool  face_ready[TINTER_MAX_OBJECTS];

// Насколько ТЕЛО уже довернулось к игроку (радианы, от o->yaw). Отдельно от
// face: голова может смотреть на игрока, а тело ещё стоять, и наоборот.
static float body_face[TINTER_MAX_OBJECTS];

void tinter_init(TInteract *in)
{
    if (!in) return;

    // Сброс состояния доворота головы (см. комментарий у face/face_ready).
    // Это единственное, что живёт в модуле между объектами.
    for (int i = 0; i < TINTER_MAX_OBJECTS; i++)
    {
        face[i] = 0.0f;
        body_face[i] = 0.0f;
        face_ready[i] = false;
        in->npc_act[i] = TNPC_ACT_IDLE;
    }

    memset(in, 0, sizeof(*in));
    in->focused = -1;
    in->last_action = -1;
    in->frame_index = -1;
    in->frame_ghost = -1;      // «последней цели» ещё не было: уходить нечему
    in->last_mine_hit = -1;    // удара ещё не было
    tpick_init(&in->pick);     // кирка игрока целая
    in->hold_index = -1;       // и держать пока нечего
    in->pluck_index = -1;
    in->day = 1;
    in->day_time = 0.0f;
    in->hold_creaks = 0;      // и срывать нечего
    tinv_init(&in->bag);
    in->bag.ui_state_path[0] = '\0';   // тесты и «без файлов» — не пишем
}

void tinter_start_pluck(TInteract *in, int idx)
{
    if (!in) return;
    if (idx < 0 || idx >= in->object_count) return;
    if (in->objects[idx].kind != THING_PLANT) return;

    in->pluck_index = idx;
    in->pluck_t = 0.0f;
    in->pluck_count++;
}

int tinter_pluck_index(const TInteract *in)
{
    return in ? in->pluck_index : -1;
}

float tinter_pluck_progress(const TInteract *in)
{
    if (!in || in->pluck_index < 0) return 0.0f;
    return in->pluck_t;
}

// Сколько секунд надо держать E на объекте этого вида (0 — не надо держать).
//
//  Записка и дверь удержания не требуют: читать и открывать — мгновенно.
//  Человек тоже: разговор начинается по нажатию, а не по нажатию с нажимом.
float tinter_hold_time(TThingKind kind, bool used)
{
    // Уже пустой/сорванный объект держать незачем: это отказ, он должен
    // щёлкнуть сразу, а не заставлять игрока ждать секунду ради «пусто».
    if (used) return 0.0f;

    switch (kind)
    {
        case THING_PLANT:   return TINTER_HOLD_PLANT;
        case THING_CHEST:   return TINTER_HOLD_CHEST;
        case THING_CABINET: return TINTER_HOLD_CABINET;
        case THING_ORE:     return TINTER_HOLD_ORE;
        default:            return 0.0f;
    }
}

//  Мир сообщает, какой сейчас день. Без этого «на следующий день» значило
//  бы «посчитать день ещё раз внутри грядки» — и однажды эти два счёта
//  разъехались бы (с длиной игрового дня так уже было).
void tinter_set_day(TInteract *in, int day, float day_time)
{
    if (!in) return;

    if (day < 1) day = 1;
    in->day = day;
    in->day_time = (day_time < 0.0f) ? 0.0f : day_time;
}

//  Сколько осталось видно вырванную землю: 0.45 в первую секунду и дальше
//  вниз до нуля. Именно «еле-еле»: заметить можно, если знать, куда смотреть,
//  но пустой двор не выглядит одинаковым.
float tinter_scar_alpha(const TInterObject *o)
{
    if (!o) return 0.0f;
    if (o->kind != THING_PLANT) return 0.0f;

    float s = o->pluck_scar;
    if (s <= 0.0f) return 0.0f;
    if (s > 1.0f) s = 1.0f;

    return 0.45f*s*s;      // гаснет не линейно: сначала чуть видно, потом нет
}

//  Насколько куст отрос заново: 0 — только показался, 1 — взрослый.
//  Молодой куст нельзя ни увидеть нормально, ни сорвать: рвать то, что
//  ещё не вышло из земли, — это не «сбор», а баг.
float tinter_regrow_grow(const TInterObject *o)
{
    if (!o) return 0.0f;
    if (o->kind != THING_PLANT) return 1.0f;      // не про растения — не мешаем

    return o->regrow_grow;
}

//  Насколько куст уже вытянут из земли за время удержания.
//
//  Кривая не линейная: в начале трава сидит крепко и почти не идёт, к концу
//  сдаётся и выходит быстро. Так нажатие ощущается как «тяну, тяну — поддалось»,
//  а не как «полоска заполнилась». Степень 2.5 подобрана по ощущению:
//  на середине прохождения видно примерно шестую часть подъёма, и именно
//  поэтому последний рывок читается как «поддалось».
float tinter_hold_pull(const TInteract *in)
{
    if (!in) return 0.0f;
    if (in->hold_index < 0 || in->hold <= 0.0f) return 0.0f;

    if (in->hold_index >= in->object_count) return 0.0f;

    const TInterObject *o = &in->objects[in->hold_index];
    if (o->kind != THING_PLANT) return 0.0f;      // у сундука нечего тянуть

    float p = in->hold;
    if (p > 1.0f) p = 1.0f;

    return p*p*sqrtf(p);          // p^2.5 без powf: корень уже есть в math.h
}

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

    #define PANEL_ROW(COLOR, ...) do { \
        if (n < max) { \
            snprintf(out[n], TINTER_PANEL_TEXT, __VA_ARGS__); \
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

int tinter_add(TInteract *in, TThingKind kind, Vector3 position, const char *item, int count)
{
    if (!in) return -1;
    if (in->object_count >= TINTER_MAX_OBJECTS)
    {
        TLOG_WARN("объектов уже %d, больше не добавляю", TINTER_MAX_OBJECTS);
        return -1;
    }

    TInterObject *o = &in->objects[in->object_count];
    memset(o, 0, sizeof(*o));

    o->kind = kind;
    o->position = position;
    o->base = position;          // на полу: по ней ставим рамку и подпись
    o->item_count = (count > 0) ? count : 0;
    o->yaw = 0.0f;

    //  Жила руды приходит с нулевой памятью, а значит с vein_hp = 0:
    //  без инициализации она выглядела бы «выработанной» сразу.
    if (kind == THING_ORE) tmine_init(&o->mine);

    snprintf(o->name, sizeof(o->name), "%s", tinter_kind_name(kind));
    if (item && item[0]) snprintf(o->item, sizeof(o->item), "%s", item);

    // У человека title — его имя, а не «человек» (main.c перепишет, если в
    // карте указано "name"). Делается ДО расчёта title, иначе имя,
    // дописанное позже, на рамку уже не попадёт.
    if (kind == THING_NPC && item && item[0])
    {
        snprintf(o->name, sizeof(o->name), "%s", item);
        snprintf(o->title, sizeof(o->title), "%s", item);
    }

    // Что напишем на 2D-рамке.
    //  ВАЖНО: для сундука и шкафа заголовок — ЭТО СУНДУК, а не то, что в нём
    //  лежит. Раньше на рамке писалось «Монеты» и «Бинт», и игрок заранее
    //  знал добычу — вся интрига пропадала. Содержимое теперь скрыто
    //  (см. hidden_item) и открывается только при обыске.
    if (kind == THING_CHEST)       snprintf(o->title, sizeof(o->title), "Сундук");
    else if (kind == THING_CABINET) snprintf(o->title, sizeof(o->title), "Шкаф");
    else if (kind == THING_DOOR)   snprintf(o->title, sizeof(o->title), "Дверь");
    else if (kind == THING_NOTE)   snprintf(o->title, sizeof(o->title), "Записка");
    else if (kind == THING_NPC)
    {
        // Имя человека пишем в отдельный буфер: snprintf с пересечением
        // буферов одного и того же struct формально UB и ругается в -Wrestrict.
        // Если имени в карте нет — останется «человек».
        char who[48];
        snprintf(who, sizeof(who), "%s", o->name);
        snprintf(o->title, sizeof(o->title), "%s", who);
    }
    else if (kind == THING_PLANT && item && item[0])
        snprintf(o->title, sizeof(o->title), "%s", tinter_title_case(item));
    else if (kind == THING_PLANT)  snprintf(o->title, sizeof(o->title), "Трава");
    else if (item && item[0])      snprintf(o->title, sizeof(o->title), "%s", tinter_title_case(item));
    else
    {
        char nm[48];
        snprintf(nm, sizeof(nm), "%s", o->name);
        snprintf(o->title, sizeof(o->title), "%s", nm);
    }

    // Содержимое сундука/шкафа скрыто, пока не открыли.
    if (kind == THING_CHEST || kind == THING_CABINET)
    {
        snprintf(o->hidden_item, sizeof(o->hidden_item), "%s", item ? item : "");
        o->hidden_count = o->item_count;
        o->hidden = true;
    }

    // Габариты по умолчанию — по виду объекта

    switch (kind)
    {
        case THING_CHEST:   o->size = (Vector3){ 0.9f, 0.6f, 0.6f };  break;
        case THING_CABINET: o->size = (Vector3){ 1.1f, 1.9f, 0.5f };  break;
        case THING_PLANT:   o->size = (Vector3){ 0.6f, 0.5f, 0.6f };  break;
        case THING_DOOR:    o->size = (Vector3){ 1.1f, 2.1f, 0.15f }; break;
        case THING_NOTE:    o->size = (Vector3){ 0.3f, 0.2f, 0.05f }; break;
        case THING_NPC:     o->size = (Vector3){ 0.55f, 1.75f, 0.4f }; break;
        case THING_ORE:     o->size = (Vector3){ 1.0f, 1.2f, 0.9f };  break;
        default:            o->size = (Vector3){ 0.5f, 0.5f, 0.5f };  break;
    }

    // Растения отрастают заново — это и есть «сбор трав».
    //
    //  Время одно и то же в одном месте: раньше выше стояло 60 с, а здесь
    //  перезаписывалось на 25 — в коде жили два разных ответа на вопрос
    //  «через сколько», и документация разъезжалась с игрой (в README и
    //  docs было и 25, и 40, и 60 секунд).
    if (kind == THING_PLANT)
    {
        // Сколько дней ждать — вопрос не к объекту: он запомнит день срыва,
        // а «вырос или нет» решится сравнением с текущим днём.
        o->regrow_day = in->day;
        o->pluck_scar = 0.0f;
        o->regrow_grow = 1.0f;     // посаженный на карте куст — сразу взрослый
    }

    return in->object_count++;
}

int tinter_count(const TInteract *in, const char *item)
{
    if (!in || !item) return 0;

    // Считаем по точному имени: «трава» и «Трава» — разные вещи,
    // иначе в крафте начнётся путаница. Заодно ищем без учёта регистра.
    int total = 0;
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        const TInvSlot *s = &in->bag.slots[i];
        if (s->count <= 0) continue;
        if (same_word(s->name, item)) total += s->count;
    }
    return total;
}

bool tinter_add_item(TInteract *in, const char *item, int count)
{
    if (!in || !item || !item[0] || count == 0) return false;

    //  Кирка — вещь в сумке И инструмент в руках одновременно: в сумке она
    //  видна (иначе игрок не понимает, чем бьёт), а прочность считается в
    //  in->pick, потому что чинится/ломается она от работы.
    //
    //  Подобрал кирку — она целая, если прежней не было. Запасную при этом
    //  не тратим: начатая кирка продолжает тупиться, новая ждёт в сумке.
    if (!strcmp(item, "кирка") && count > 0 && in->pick.hp <= 0)
        tpick_init(&in->pick);

    //  Снимать кирки из сумки (count < 0) здесь нельзя мимо прочности:
    //  выбросил последнюю — бить нечем. Прочность живёт в pick и
    //  сбрасывается только когда кирок не осталось.
    bool ok = tinv_add(&in->bag, item, count);

    if (!strcmp(item, "кирка") && tinter_count(in, "кирка") <= 0)
        in->pick.hp = 0;

    return ok;
}


// -----------------------------------------------------------------------------
//  Анимации взаимодействия
// -----------------------------------------------------------------------------
//  Три штуки, все короткие и намеренно «дешёвые», как в играх 2004 года:
//
//   1. открытие сундука — крышка откидывается вверх за 0.35 с
//      (open_anim 0..1), оттуда вылетает предмет;
//   2. вылет предмета — TPickup летит по дуге из объекта в правый край
//      экрана (туда, где сумка), и там гаснет;
//   3. слайдер «трава +1» — строка выезжает слева и уезжает обратно.
//
//  Всё это чистая математика по времени: ни частиц, ни физики.
// -----------------------------------------------------------------------------
void tinter_spawn_pickup(TInteract *in, const TInterObject *o, bool money)
{
    if (!in || !o) return;

    TPickup *p = NULL;

    for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
    {
        if (!in->pickups[i].active) { p = &in->pickups[i]; break; }
    }

    if (!p)
    {
        // Все слоты заняты — переиспользуем самый старый.
        p = &in->pickups[0];
        for (int i = 1; i < TINTER_MAX_PICKUPS; i++)
            if (in->pickups[i].t > p->t) p = &in->pickups[i];
    }

    p->active = true;
    p->t = 0.0f;
    p->money = money;

    snprintf(p->label, sizeof(p->label), "%s",
             money ? "монеты" : (o->item[0] ? o->item : "предмет"));

    p->count = o->item_count > 0 ? o->item_count : 1;

    // Старт — там, где объект: чуть выше середины, чтобы было видно, как
    // вещь «выпрыгивает» из открытого сундука.
    float hx = (rand() % 100 - 50) / 900.0f;
    float hz = (rand() % 100 - 50) / 900.0f;

    p->from = (Vector3){ o->base.x + hx, o->base.y + o->size.y*0.75f, o->base.z + hz };
    p->from.y += 0.10f;

    // Конец — правый край экрана, примерно туда, где сумка и счётчики.
    p->to = (Vector3){ (float)GetScreenWidth() - 96.0f,
                       (float)GetScreenHeight() - 120.0f, 0.0f };

    p->arc = 0.35f + 0.10f*(float)(rand() % 5);

    // И сразу слайдер: «трава +1»
    if (in->slider_count < TINTER_MAX_SLIDERS)
    {
        TSlider *sl = &in->sliders[in->slider_count++];
        sl->t = 0.0f;
        if (money)
            snprintf(sl->text, sizeof(sl->text), "монеты +%d", p->count);
        else
            snprintf(sl->text, sizeof(sl->text), "%s +%d", p->label, p->count);
    }
    else
    {
        // Место кончилось — сдвигаем очередь влево, самый старый пропадает.
        for (int i = 1; i < TINTER_MAX_SLIDERS; i++) in->sliders[i - 1] = in->sliders[i];
        TSlider *sl = &in->sliders[TINTER_MAX_SLIDERS - 1];
        sl->t = 0.0f;
        snprintf(sl->text, sizeof(sl->text), "%s +%d", p->label, p->count);
    }

    // Крышка сундука: запускаем анимацию открытия.
    if (o->kind == THING_CHEST || o->kind == THING_CABINET)
    {
        int idx = (int)(o - in->objects);
        if (idx >= 0 && idx < in->object_count) in->open_anim[idx] = 0.001f;
    }
}

static void update_animations(TInteract *in, float dt)
{
    // Крышки сундуков
    for (int i = 0; i < in->object_count; i++)
    {
        if (in->open_anim[i] <= 0.0f) continue;

        in->open_anim[i] += dt*3.0f;      // открывается за ~0.35 с
        if (in->open_anim[i] > 1.0f) in->open_anim[i] = 1.0f;
    }

    // Летящие предметы
    for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
    {
        TPickup *p = &in->pickups[i];
        if (!p->active) continue;

        p->t += dt*0.85f;                  // полёт ~1.2 с
        if (p->t >= 1.0f) p->active = false;
    }

    // Слайдеры «трава +1»
    int w = 0;
    for (int i = 0; i < in->slider_count; i++)
    {
        TSlider *sl = &in->sliders[i];
        sl->t += dt;

        if (sl->t < 2.2f)              in->sliders[w++] = *sl;   // жив
    }
    in->slider_count = w;
}

float tinter_open_anim(const TInteract *in, int index)
{
    if (!in || index < 0 || index >= in->object_count) return 0.0f;
    return in->open_anim[index];
}

// -----------------------------------------------------------------------------
//  Что в прицеле
// -----------------------------------------------------------------------------
//  Правило простое и предсказуемое: объект должен быть близко (не дальше
//  вытянутой руки) и примерно по центру экрана. Из подходящих берём тот,
//  у которого угол до взгляда меньше всего.
// -----------------------------------------------------------------------------
// Насколько далеко рука от объекта: расстояние от точки до ближайшей точки
// габаритной коробки (не до центра внутри неё).
//
//  Точка внутри коробки даёт 0 — «стою в сундуке, значит дотянулся».
//  Отдельная функция, чтобы автотест проверял её, а не свою копию.
float tinter_reach_to_box(const TInterObject *o, Vector3 from)
{
    if (!o) return 1e9f;

    float hx = o->size.x*0.5f;
    float hz = o->size.z*0.5f;

    // Габарит по трём осям (по Y — от пола до верха, а не «половина вниз»:
    // предметы стоят на полу, а не подвешены).
    float minx = o->base.x - hx, maxx = o->base.x + hx;
    float miny = o->base.y,      maxy = o->base.y + o->size.y;
    float minz = o->base.z - hz, maxz = o->base.z + hz;

    // Ближайшая точка коробки к «from» — прижатие по каждой оси.
    float cx = from.x < minx ? minx : (from.x > maxx ? maxx : from.x);
    float cy = from.y < miny ? miny : (from.y > maxy ? maxy : from.y);
    float cz = from.z < minz ? minz : (from.z > maxz ? maxz : from.z);

    float dx = from.x - cx;
    float dy = from.y - cy;
    float dz = from.z - cz;

    return sqrtf(dx*dx + dy*dy + dz*dz);
}

void tinter_update(TInteract *in, Camera3D cam, float dt)
{
    if (!in) return;

    // Растения отрастают — но не «через N секунд», а на следующий день.
    //
    //  Раньше здесь тикал таймер на 25 секунд: на восьмиминутном дне трава
    //  успевала вырасти трижды за день, и «сбор трав» был бесконечным
    //  автоматом — стоило постоять на грядке. Теперь грядка помнит ДЕНЬ,
    //  в который её сорвали, и ждёт смены дня. День приходит снаружи
    //  (tinter_set_day), потому что его считает мир, а не грядка.
    for (int i = 0; i < in->object_count; i++)
    {
        TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT) continue;

        // Земля после срыва гаснет со временем и без внимания игрока:
        // вырванное место живёт минуты, а не до перезапуска.
        if (o->pluck_scar > 0.0f)
        {
            o->pluck_scar -= dt/TINTER_PLUCK_SCAR_SECONDS;
            if (o->pluck_scar < 0.0f) o->pluck_scar = 0.0f;
        }

        //  Молодой куст набирает рост. Именно ЗДЕСЬ, до всяких continue:
        //  раньше этот блок стоял ниже, после `if (!o->used) continue`, и
        //  куст, выросший вчера, застревал молодым навсегда — рвать его
        //  было нельзя, а причина «ещё не выросло» висела вечно. Тест
        //  поймал именно это (полдня роста = 0.00).
        if (!o->used && o->regrow_grow < 1.0f)
        {
            o->regrow_grow += dt/TINTER_REGROW_GROW_SECONDS;
            if (o->regrow_grow > 1.0f) o->regrow_grow = 1.0f;
        }

        if (!o->used) continue;

        if (in->day != o->regrow_day)
        {
            // День сменился (считаем «не тот день», а не «больше дня»:
            // неделя замыкается, и «сегодня меньше, чем вчера» — норма).
            o->used = false;
            o->regrow_grow = 0.0f;     // выйдет из земли за пару секунд
            TLOG_INFO("выросло заново: %s (день %d)", o->name, in->day);
        }

    }

    update_animations(in, dt);

    // ---- Анимация рамки -----------------------------------------------------
    //
    //  Появление рамки — ПРУЖИНА, а не линейный рост. Пружина (позиция +
    //  скорость, гасимая затуханием) даёт перелёт в 5-8%, и именно он
    //  читается как «раскрылось», а не «дёрнулось».
    //
    //  Вход быстрый (~0.12 с), выход медленнее (~0.25 с): быстрый вход
    //  ощущается отзывчивым, медленный выход — аккуратным.
    {
        static float spring_vel = 0.0f;

        float target = (in->frame_index >= 0) ? 1.0f : 0.0f;

        if (in->frame_index >= 0) in->frame_ghost = in->frame_index;

        // Вход — быстрая пружина с перелётом ~6% (120-180 мс).
        // Выход — почти критическое затухание, без перелёта: ~250 мс.
        const bool  opening = (target > 0.5f);
        const float k = opening ? 260.0f : 250.0f;
        const float c = opening ?  26.0f :  32.0f;

        float acc = (target - in->frame_spring)*k - spring_vel*c;

        spring_vel += acc*dt;
        in->frame_spring += spring_vel*dt;

        if (in->frame_spring < 0.0f) { in->frame_spring = 0.0f; spring_vel = 0.0f; }
        if (in->frame_spring > 1.25f) in->frame_spring = 1.25f;

        if (!opening && in->frame_spring < 0.01f)
        {
            in->frame_spring = 0.0f;
            spring_vel = 0.0f;
        }

        in->frame_appear = in->frame_spring > 1.0f ? 1.0f : in->frame_spring;

        // Каскад. Это «сырые» 0..1; задержки накладываются при отрисовке:
        //   название: ждёт 0.12 с, потом проявляется ~0.16 с
        //   действия: ждут 0.20 с, потом проявляются ~0.20 с
        if (in->frame_index >= 0)
        {
            in->frame_info    += dt/0.28f;
            in->frame_actions += dt/0.40f;

            if (in->frame_info    > 1.0f) in->frame_info    = 1.0f;
            if (in->frame_actions > 1.0f) in->frame_actions = 1.0f;
        }
        else if (in->frame_spring <= 0.0f)
        {
            // Обнуляем только когда рамка уже ушла: на выходе текст гаснет
            // вместе с ней, а не пропадает раньше.
            in->frame_info    = 0.0f;
            in->frame_actions = 0.0f;
        }

        in->frame_morph += dt/0.16f;
        if (in->frame_morph > 1.0f) in->frame_morph = 1.0f;
    }

    // ---- Удержание ---------------------------------------------------------
    //
    //  Зарядка набирается, пока клавиша держится (in->hold_pressed выставляет
    //  main.c), и выдыхается, когда её отпустили. Всё состояние — на объекте,
    //  где зарядка началась: сменил цель — заряд обнулился.
    //
    //  Почему не таймером в main.c: тогда «отпустил», «сменил цель» и
    //  «объект изменился» пришлось бы ловить в трёх местах, и одно из них
    //  забылось бы.
    {
        const TInterObject *foc = tinter_focused(in);
        int target = foc ? in->focused : -1;

        if (in->hold_index >= 0 &&
            (target != in->hold_index || in->frame_timer > 0.0f))
        {
            // Ушли с объекта или действие уже случилось — зарядка в ноль.
            if (in->hold > 0.0f) in->hold_aborts++;
            in->hold = 0.0f;
            in->hold_index = -1;
            in->hold_creaks = 0;
        }
        else if (in->hold_index >= 0 && target < 0)
        {
            // Смотрим в пустоту — держать нечего.
            if (in->hold > 0.0f) in->hold_aborts++;
            in->hold = 0.0f;
            in->hold_index = -1;
            in->hold_creaks = 0;
        }

        if (in->hold_pressed && target >= 0 && in->hold_time > 0.0f)
        {
            if (in->hold_index != target)
            {
                in->hold_index = target;
                in->hold = 0.0f;
                in->hold_creaks = 0;
            }

            in->hold += dt/in->hold_time;

            if (in->hold >= 1.0f)
            {
                in->hold = 1.0f;
                in->hold_full = true;      // main.c выполнит действие и сбросит
            }
        }
        else if (!in->hold_pressed && in->hold_index >= 0)
        {
            in->hold -= dt*TINTER_HOLD_RELEASE;

            if (in->hold <= 0.0f)
            {
                in->hold = 0.0f;
                in->hold_index = -1;
                in->hold_aborts++;
            }
        }
    }

    // ---- Эффект срыва травы ------------------------------------------------
    //  Пока идёт, t_herb.c рисует травинку выдёргиваемой. Здесь только время
    //  и «когда закончилось»: само рисование — не дело взаимодействия.
    if (in->pluck_index >= 0)
    {
        in->pluck_t += dt/TINTER_PLUCK_SECONDS;

        if (in->pluck_t >= 1.0f)
        {
            in->pluck_t = 0.0f;
            in->pluck_index = -1;
        }
    }

    // Микроанимации затухают сами: нажатие — 120 мс, вспышка — 180 мс,
    // дрожь — 60 мс. Ни одно из этих чисел не должно остаться на экране:
    // «застывшая» реакция читается как поломка.
    //  Пружина отклика: жёсткость 900, демпфирование 34. Пара подобрана так,
    //  чтобы перелёт был заметен (пара процентов), но рамка не «звенела»:
    //  при меньшем демпфировании нажатие читается как вибрация телефона.
    {
        const float k = 900.0f;
        const float c = 34.0f;

        float acc = -in->press_scale*k - in->press_vel*c;

        in->press_vel  += acc*dt;
        in->press_scale += in->press_vel*dt;

        if (in->press_scale >  0.06f) { in->press_scale =  0.06f; in->press_vel = 0.0f; }
        if (in->press_scale < -0.06f) { in->press_scale = -0.06f; in->press_vel = 0.0f; }

        //  Отдых: без порога пружина «шепчет» бесконечно и рамка дрожит на
        //  доли пикселя всё время.
        if (fabsf(in->press_scale) < 0.0004f && fabsf(in->press_vel) < 0.004f)
        {
            in->press_scale = 0.0f;
            in->press_vel   = 0.0f;
        }
    }

    if (in->frame_press > 0.0f)
    {
        in->frame_press -= dt/0.12f;
        if (in->frame_press < 0.0f) in->frame_press = 0.0f;
    }

    if (in->frame_flash > 0.0f)
    {
        in->frame_flash -= dt/0.18f;
        if (in->frame_flash < 0.0f) in->frame_flash = 0.0f;
    }

    if (in->frame_shake > 0.0f)
    {
        in->frame_shake -= dt;
        if (in->frame_shake < 0.0f) in->frame_shake = 0.0f;

        //  Фаза тряски крутится, пока она жива. 14 Гц — три «переброса» за
        //  0.05 с: на глаз читается как короткий тычок, а не как вибрация.
        in->shake_phase += dt;
        if (in->shake_phase > 1.0f) in->shake_phase -= 1.0f;
    }
    else
    {
        in->shake_amp = 0.0f;
        in->shake_phase = 0.0f;
    }

    // «в сундуке: монеты ×5» — отдельная всплывающая строка, чтобы игрок
    // успел прочитать добычу, даже если слайдер уже уехал.
    if (in->box_toast_timer > 0.0f)
    {
        in->box_toast_timer -= dt;
        if (in->box_toast_timer <= 0.0f) in->box_toast[0] = '\0';
    }

    // Рамка живёт ещё немного после действия: игрок нажал E, объект уже
    // «сорван», но подпись «сорвал: полынь» должна быть под той же рамкой,
    // а не прыгать в центр экрана.
    if (in->frame_timer > 0.0f)
    {
        in->frame_timer -= dt;
        if (in->frame_timer <= 0.0f)
        {
            in->frame_timer = 0.0f;
            in->frame_index = -1;
            in->frame_message[0] = '\0';
        }
    }

    // Текстовая анимация: сообщение под рамкой печатается по букве,
    // а не появляется целиком. Так глаз успевает заметить, что что-то
    // произошло, — и это ровно тот приём, что в играх 2000-х.
    {
        int msg_len = (int)strlen(in->frame_message);
        if (in->frame_msg_chars < msg_len)
        {
            in->frame_msg_chars += (int)(dt*34.0f);
            if (in->frame_msg_chars > msg_len) in->frame_msg_chars = msg_len;
        }
    }

    if (in->frame_msg_alpha > 0.0f)
    {
        in->frame_msg_alpha -= dt*0.55f;      // гаснет примерно за 2 секунды
        if (in->frame_msg_alpha < 0.0f) in->frame_msg_alpha = 0.0f;
    }

    in->focused = -1;
    in->prompt[0] = '\0';

    // ------------------------------------------------------------------
    //  Как выбираем объект под прицелом
    // ------------------------------------------------------------------
    //  Раньше сравнивали угол до ЦЕНТРА объекта в мире. Это плохо работало:
    //  сундук на полу ниже уровня глаз, и чтобы «взять» его, приходилось
    //  смотреть почти в пол; а с другого ракурса тот же сундук в упор
    //  не ловился вовсе. Отсюда «то срабатывает очень близко, то не
    //  срабатывает».
    //
    //  Теперь честно: проецируем габарит объекта на ЭКРАН и смотрим, попал
    //  ли прицел (центр экрана) в его прямоугольник. Так это и выглядит для
    //  игрока — «рамка там, куда я смотрю». Плюс допуск: 26 px вокруг, чтобы
    //  мелкие предметы не приходилось ловить пикселем.
    // ------------------------------------------------------------------
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();

    float best_score = 1e9f;
    const float snap_px = 26.0f;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];

        //  Сорванная грядка НЕ ЛОВИТСЯ прицелом: трава сорвана, смотреть не
        //  на что. Раньше рамка цеплялась за крошечный пенёк (grow = 0.2),
        //  и на пустом месте висела подпись «растёт заново». Выросла —
        //  снова ловится. У остальных объектов (сундук, шкаф) габарит
        //  рисуется всегда, поэтому это правило только для грядки.
        if (o->kind == THING_PLANT && o->used) continue;

        // Дальность — до БЛИЖАЙШЕЙ точки габарита, а не до его центра.
        //
        //  Раньше мерили до центра: у человека центр на 0.85 м, у сундука —
        //  у пола, а глаза на 1.62 м. Разница высот прибавлялась к
        //  расстоянию по теореме Пифагора, и стоящий вплотную человек
        //  оказывался «в 2.3 м», за пределами TINTER_REACH: рамка мигала,
        //  а E не срабатывал. Игрок этого не понимает — он же стоит рядом.
        //
        //  Теперь мерим до ближней грани коробки: тянуться к ней честнее,
        //  чем «внутрь» предмета. Для широкого прилавка это ещё и значит
        //  «дотронулся до края», а не «дошёл до середины».
        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        float dist = tinter_reach_to_box(o, cam.position);
        if (dist > TINTER_REACH) continue;

        // Нулевая дистанция — это НЕ ошибка: игрок стоит вплотную (или
        // внутри габарита), значит дотянулся. Раньше здесь стоял
        // `continue` от старого кода, где dist шёл в знаменатель; он же
        // противоречил комментарию «внутри коробки — ноль, значит достал».
        // Деление на ноль ниже страхует отдельная проверка olen.

        // Взгляд и направление на объект
        Vector3 view = { cam.target.x - cam.position.x,
                         cam.target.y - cam.position.y,
                         cam.target.z - cam.position.z };
        float vlen = sqrtf(view.x*view.x + view.y*view.y + view.z*view.z);
        if (vlen < 0.0001f) continue;

        Vector3 to_obj = { center.x - cam.position.x,
                           center.y - cam.position.y,
                           center.z - cam.position.z };
        float olen = sqrtf(to_obj.x*to_obj.x + to_obj.y*to_obj.y + to_obj.z*to_obj.z);
        if (olen < 0.0001f) continue;

        float facing = (view.x*to_obj.x + view.y*to_obj.y + view.z*to_obj.z)/(vlen*olen);

        // Объект почти за спиной: краем экрана он «задевает» прицел, но это
        // не то, на что мы смотрим.
        if (facing < TINTER_FOCUS_COS) continue;

        // Восемь углов коробки на экран
        float hx = o->size.x*0.5f, hz = o->size.z*0.5f;

        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        int visible = 0;

        for (int c = 0; c < 8; c++)
        {
            Vector3 corner = {
                o->base.x + ((c & 1) ? hx : -hx),
                o->base.y + ((c & 2) ? o->size.y : 0.0f),
                o->base.z + ((c & 4) ? hz : -hz)
            };

            Vector2 sp = GetWorldToScreen(corner, cam);

            // Точка за камерой даёт мусор — отбрасываем
            if (!isfinite(sp.x) || !isfinite(sp.y)) continue;
            if (sp.x < -5000.0f || sp.x > 5000.0f) continue;
            if (sp.y < -5000.0f || sp.y > 5000.0f) continue;

            if (sp.x < minx) minx = sp.x;
            if (sp.y < miny) miny = sp.y;
            if (sp.x > maxx) maxx = sp.x;
            if (sp.y > maxy) maxy = sp.y;
            visible++;
        }

        // Хотя бы половина углов должна быть перед камерой
        if (visible < 4) continue;

        float rect_cx = (minx + maxx)*0.5f;
        float rect_cy = (miny + maxy)*0.5f;

        float half_w = (maxx - minx)*0.5f + snap_px;
        float half_h = (maxy - miny)*0.5f + snap_px;

        float dx = fabsf(sw*0.5f - rect_cx);
        float dy = fabsf(sh*0.5f - rect_cy);

        // Не попали даже с запасом — не наш объект
        if (dx > half_w || dy > half_h) continue;

        //  ---- СКВОЗЬ СТЕНУ НЕ ЦЕПЛЯЕМСЯ ------------------------------------
        //
        //  Найденная здесь дыра: прицел ловил объект ЧЕРЕЗ стену. Игрок стоял
        //  в коридоре, смотрел в стену, а рамка обводила сундук в соседней
        //  комнате и E его открывал. Это не «мелкий баг»: мир переставал
        //  быть препятствием, а Deus Ex держится именно на том, что стена —
        //  это стена.
        //
        //  Проверяем ДО выбора цели и пропускаем полностью скрытое: висящая
        //  рамка на невидимом предмете хуже, чем её отсутствие. Полностью
        //  перекрытым объект считается, когда видно меньше четверти опорных
        //  точек габарита (см. TINTER_COVER_MIN_VISIBLE).
        //
        //  Считаем только для реального кандидата: луч по карте — не
        //  бесплатный, а кандидатов на экране обычно один-два.
        float score = 0.0f;

        // Чем ближе прицел к центру объекта и чем ближе сам объект — тем лучше
        float norm = (dx/half_w)*(dx/half_w) + (dy/half_h)*(dy/half_h);
        score += norm*10.0f + dist*0.05f;

        if (G_level)
        {
            float vis = tinter_visible_fraction(cam.position, o->base, o->size, G_level);

            if (vis < TINTER_COVER_MIN_VISIBLE) continue;

            //  Чем хуже видно — тем ниже приоритет при равном прицеливании:
            //  иначе полускрытый предмет у края перебивал бы тот, на который
            //  игрок смотрит прямо.
            score += (1.0f - vis)*2.0f;
        }

        if (score < best_score)
        {
            best_score = score;
            in->focused = i;
        }
    }

    // ---- Укрытие выбранной цели -------------------------------------------
    //  Считаем ещё раз, уже для итоговой цели: при выборе мы только отсеивали
    //  полностью скрытые, а панели нужна точная доля («ПЕРЕКРЫТО» против
    //  «видно»). Повторный расчёт для одного объекта — дешевле, чем хранить
    //  видимость по всем 128 объектам каждый кадр.
    {
        in->visible = 1.0f;
        in->cover   = TINTER_COVER_NONE;
        in->frame_eye = cam.position;

        if (in->focused >= 0)
        {
            const TInterObject *fo = &in->objects[in->focused];

            if (G_level)
                in->visible = tinter_visible_fraction(cam.position, fo->base,
                                                      fo->size, G_level);

            in->cover = tinter_cover_of(in->visible);
        }
    }

    // ---- Каскад панели, «печать» и помеха ---------------------------------
    //
    //  Панель раскрывается СВОИМ ходом, медленнее уголков: если всё
    //  появляется одновременно, глаз не знает, куда смотреть первым.
    //  reveal — скорость печати состояния; flow — бегущая строка. Всё трое
    //  живут в структуре, а не в static: static внутри функции уже подводил
    //  тесты (два мира в одном процессе делили одно состояние).
    {
        float want = (in->focused >= 0) ? 1.0f : 0.0f;

        //  Вход ~0.18 с, выход ~0.22 с. Разница маленькая и намеренная: на
        //  выходе панель не должна «успевать исчезнуть» раньше, чем игрок
        //  дочитает последнюю строку.
        float rate = want/0.18f;
        if (want < 0.5f) rate = -1.0f/0.22f;

        in->panel += rate*dt;
        if (in->panel < 0.0f) in->panel = 0.0f;
        if (in->panel > 1.0f) in->panel = 1.0f;

        if (in->focused >= 0)
        {
            in->reveal += dt/1.4f;                 // строка дочитывается за 1.4 с
            if (in->reveal > 1.0f) in->reveal = 1.0f;
        }
        else
        {
            in->reveal = 0.0f;
        }

        in->flow += dt*0.55f;
        if (in->flow > 1.0f) in->flow -= 1.0f;

        //  Помеха: раз в 2-5 секунд, на 0.08 с. Период меняется, иначе шум
        //  становится метрономом, а метроном перестаёт читаться как сбой.
        in->glitch_next -= dt;

        if (in->glitch_next <= 0.0f)
        {
            in->glitch = 0.08f;
            in->glitch_next = 2.0f + (float)((in->object_count*37 + in->focused*11) % 30)*0.1f;
        }

        if (in->glitch > 0.0f)
        {
            in->glitch -= dt;
            if (in->glitch < 0.0f) in->glitch = 0.0f;
        }
    }

    // Рамка: пока смотрим на что-то — она на этом объекте. Если только что
    // нажали E, а объект из прицела ушёл (сорвали траву — она исчезла),
    // держим рамку на нём ещё пару секунд.
    if (in->focused >= 0)
    {
        if (in->frame_index != in->focused)
        {
            // Новая цель: НЕ гаснем, а переезжаем из старого места.
            // Позиция прошлого кадра уже посчитана и лежит в frame_prev.
            in->frame_from = in->frame_prev;
            in->frame_from_valid = (in->frame_prev.width > 1.0f);
            in->frame_morph = 0.0f;

            // Если переезжать неоткуда (первый раз) — раскрываемся пружиной
            // из точки, как и раньше.
            if (!in->frame_from_valid) in->frame_spring = 0.0f;

            in->frame_sound_lock = 0;
        }

        in->frame_index = in->focused;
        in->frame_timer = 0.0f;
    }
    else if (in->frame_timer <= 0.0f)
    {
        in->frame_index = -1;
    }

    // Текст подсказки
    if (in->focused >= 0)
    {
        const TInterObject *o = &in->objects[in->focused];

        const char *verb = "использовать";
        switch (o->kind)
        {
            case THING_CHEST:   verb = o->used ? "открыть (пусто)" : "открыть сундук"; break;
            case THING_CABINET: verb = o->used ? "обыскать (пусто)" : "обыскать шкаф"; break;
            case THING_PLANT:   verb = o->used ? "ещё растёт" : "сорвать"; break;
            case THING_DOOR:    verb = "открыть дверь"; break;
            case THING_NOTE:    verb = "прочитать"; break;
            case THING_ORE:
                verb = o->mine.vein_spent ? "выработано" : "бить киркой";
                break;
            case THING_NPC:
                // У человека всегда одно действие — «поговорить». Даже у
                // торговца: полки открываются из разговора (шаг
                // «торговать» ставит want_trade), а не отдельной клавишей.
                //
                //  Раньше здесь обещалось «торговать (Q — поговорить)», и
                //  это было враньё в двух местах сразу: Q открывал как раз
                //  разговор, а прилавок — E. Подсказка должна называть то,
                //  что произойдёт.
                (void)o->shop;
                verb = "поговорить";
                break;
            default: break;
        }

        //  Если действие требует удержания — так и пишем. «[E] сорвать» и
        //  «[E] держать — сорвать» — разные обещания, и второе не даёт
        //  игроку щёлкнуть и удивиться, почему ничего не вышло.
        if (tinter_hold_time(o->kind, o->used) > 0.0f)
            snprintf(in->prompt, sizeof(in->prompt), "[E] держать — %s", verb);
        else
            snprintf(in->prompt, sizeof(in->prompt), "[E] %s", verb);
    }
}

TThingKind tinter_focused_kind(const TInteract *in)
{
    const TInterObject *o = tinter_focused(in);
    return o ? o->kind : THING_KIND_COUNT;
}

const TInterObject *tinter_focused(const TInteract *in)
{
    if (!in || in->focused < 0) return NULL;
    return &in->objects[in->focused];
}

const char *tinter_prompt(const TInteract *in)
{
    if (!in || in->focused < 0) return "";
    return in->prompt;
}

// -----------------------------------------------------------------------------
//  Действие по E
// -----------------------------------------------------------------------------
// Действие по E. Возвращает индекс объекта, на который оно подействовало
// (-1 — ничего), и заодно сообщает, удалось ли.
//
//  Разделение нужно для микроанимаций: «сработало» и «не сработало» должны
//  выглядеть по-разному (вспышка и дрожь против тёплой вспышки), а по
//  одному тексту сообщения это из bool не достать.
int tinter_use_ex(TInteract *in, char *out_message, int cap, bool *out_ok, bool *out_deny);

bool tinter_use(TInteract *in, char *out_message, int cap)
{
    bool ok = false, deny = false;

    int idx = tinter_use_ex(in, out_message, cap, &ok, &deny);

    if (idx >= 0)
    {
        // Рамка отзывается на КАЖДОЕ нажатие: успех — тёплой вспышкой,
        // отказ («пусто», «ещё не выросло») — красной и короткой дрожью.
        tinter_feedback(in, !deny);
    }

    return idx >= 0;
}

int tinter_use_ex(TInteract *in, char *out_message, int cap, bool *out_ok, bool *out_deny)
{
    if (out_ok)   *out_ok = false;
    if (out_deny) *out_deny = false;

    if (out_message && cap > 0) out_message[0] = '\0';
    if (!in || in->focused < 0) return -1;

    // Сжатие рамки — сразу, до всякого результата: нажатие должно
    // отзываться мгновенно, даже если действие длинное.
    tinter_press(in);

    int acted = in->focused;

    // Всё, что делает действие, — в одном месте, с одной точкой выхода
    // ниже. Так микроанимации не приходится вставлять в каждый case.

    // Действие случилось — рамка должна остаться на объекте, даже если он
    // сразу «изменился» (трава сорвана). Иначе подпись некуда вешать.
    in->frame_index = in->focused;
    in->frame_timer = 1.8f;

    TInterObject *o = &in->objects[in->focused];

    in->action_count++;
    in->last_action = in->focused;

    bool result = false;

    switch (o->kind)
    {
        case THING_CHEST:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "сундук пуст");
                if (out_deny) *out_deny = true;
                result = false;
                break;
            }

            o->used = true;
            o->hidden = false;

            if (o->item[0] && o->item_count > 0)
            {
                // Деньги не занимают слот — они лежат отдельным счётчиком.
                if (same_word(o->item, "монеты")) tinv_add_money(&in->bag, o->item_count);
                else tinter_add_item(in, o->item, o->item_count);

                tinter_spawn_pickup(in, o, same_word(o->item, "монеты"));
                if (out_message) snprintf(out_message, cap, "взял: %s ×%d", o->item, o->item_count);
            }
            else
            {
                if (out_message) snprintf(out_message, cap, "сундук пуст");
            }

            TLOG_INFO("сундук открыт в (%.1f %.1f %.1f): %s ×%d",
                      o->position.x, o->position.y, o->position.z,
                      o->item[0] ? o->item : "ничего", o->item_count);
            result = true;
            break;
        }

        case THING_CABINET:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "в шкафу больше ничего нет");
                if (out_deny) *out_deny = true;
                result = false;
                break;
            }

            o->used = true;
            o->hidden = false;

            if (o->item[0] && o->item_count > 0)
            {
                // Деньги не занимают слот — они лежат отдельным счётчиком.
                if (same_word(o->item, "монеты")) tinv_add_money(&in->bag, o->item_count);
                else tinter_add_item(in, o->item, o->item_count);

                tinter_spawn_pickup(in, o, same_word(o->item, "монеты"));
                if (out_message) snprintf(out_message, cap, "взял: %s ×%d", o->item, o->item_count);
            }
            else if (out_message) snprintf(out_message, cap, "пусто");

            result = true;
            break;
        }

        case THING_PLANT:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "ещё не выросло");
                if (out_deny) *out_deny = true;
                result = false;
                break;
            }

            o->used = true;
            o->regrow_day = in->day;
            o->pluck_scar = 1.0f;      // земля только что вырвана

            const char *what = o->item[0] ? o->item : "трава";

            tinter_add_item(in, what, o->item_count > 0 ? o->item_count : 1);

            // Из сорванной травы вылетает пучок и улетает в сумку.
            tinter_spawn_pickup(in, o, false);

            if (out_message) snprintf(out_message, cap, "сорвал: %s", what);
            TLOG_INFO("растение: %s", what);

            // Эффект: травинка «выходит» из земли. Запускаем ДО того, как
            // объект станет used — рисованию важно знать, что это именно
            // срыв, а не просто «куст уменьшился».
            tinter_start_pluck(in, in->focused);

            TLOG_INFO("растение сорвано в (%.1f %.1f %.1f), вырастет снова",
                      o->position.x, o->position.y, o->position.z);
            result = true;
            break;
        }

        case THING_DOOR:
        {
            o->used = !o->used;
            if (out_message) snprintf(out_message, cap, o->used ? "дверь открыта" : "дверь закрыта");
            result = true;
            break;
        }

        case THING_NOTE:
        {
            if (out_message) snprintf(out_message, cap, "%s", o->text[0] ? o->text : "...");
            result = true;
            break;
        }

        case THING_ORE:
        {
            //  Один удар киркой. Всё «сколько осталось и что выпало» решает
            //  t_mine.c: здесь только перевод результата в слова и в сумку.
            TMineResult r = tmine_strike(&o->mine, &in->pick);

            if (r == TMINE_HIT_NOTHING)
            {
                if (out_message)
                    snprintf(out_message, cap, "%s",
                             o->mine.vein_spent ? "жила выработана" : "нечем бить");

                if (out_deny) *out_deny = true;
                result = false;
                break;
            }

            //  Удар прошёл — значит звук удара и искры. Это делает main.c по
            //  флагу ниже: у t_interact нет ни звука, ни картинки.
            in->last_mine_hit = (int)r;
            in->mine_count++;          // умение растёт от работы, а не от покупки

            if (r == TMINE_HIT_PICK_BROKE)
            {
                //  Кирка сломалась, руда НЕ падает. Это не «успех»: игрок
                //  потратил инструмент и остался ни с чем, и рамка должна
                //  ответить отказом, а не тёплой вспышкой.
                //
                //  Ломается НЕ «счётчик в кирке», а вещь в сумке: кирки
                //  больше нет. Иначе можно было бы махать сломанной.
                tinv_add(&in->bag, "кирка", -1);

                //  Была запасная — она и встаёт в руки, тоже целая.
                if (tinter_count(in, "кирка") > 0) tpick_init(&in->pick);

                if (out_message) snprintf(out_message, cap, "кирка сломалась");
                if (out_deny) *out_deny = true;
                result = false;
                break;
            }

            if (r == TMINE_HIT_VEIN_EMPTY)
            {
                //  Жила кончилась: вот теперь руда. Её может не хватить в
                //  сумке места — тогда честно говорим об этом, а не молчим.
                int got = tinter_add_item(in, "железо", TMINE_ORE_PER_VEIN);
                o->used = true;
                o->hidden = false;

                if (got > 0) tinter_spawn_pickup(in, o, false);

                if (out_message)
                    snprintf(out_message, cap, "руда: железо ×%d", TMINE_ORE_PER_VEIN);

                TLOG_INFO("жила выработана в (%.1f %.1f %.1f): железо ×%d (взято %d)",
                          o->position.x, o->position.y, o->position.z,
                          TMINE_ORE_PER_VEIN, got);
                result = true;
                break;
            }

            //  Обычный удар: жила ещё цела.
            if (out_message)
            {
                char vein[32];
                tmine_vein_text(&o->mine, vein, sizeof(vein));
                snprintf(out_message, cap, "удар — %s", vein);
            }

            result = true;
            break;
        }

        case THING_NPC:
        {
            // С человеком не «взаимодействуем», а начинаем разговор: это
            // всегда успех, даже если у него нет ни одной реплики.

            // Саму беседу ведёт main.c: здесь только сообщаем «это человек»,
            // чтобы наружу пошёл его разговор (o->dialog).
            if (out_message) snprintf(out_message, cap, "%s", o->name);
            result = true;
            break;
        }

        default:
            break;
    }

    if (out_ok) *out_ok = result;

    return acted;
}

// Запомнить, что написать под рамкой после действия.
void tinter_set_frame_message(TInteract *in, const char *text)
{
    if (!in) return;

    snprintf(in->frame_message, sizeof(in->frame_message), "%s", text ? text : "");
    in->frame_msg_chars = 0;                       // печатаем с нуля
    in->frame_msg_alpha = (in->frame_message[0]) ? 1.0f : 0.0f;
    if (in->frame_message[0]) in->frame_timer = 2.2f;
}

// Нажали E: рамка на 2-3% сжимается к центру. Лёгкое движение руки —
// так интерфейс подтверждает, что нажатие дошло, ещё до результата.
void tinter_press(TInteract *in)
{
    if (!in) return;

    in->frame_press = 1.0f;

    //  Скачок ВНУТРЬ, не разгон. Раньше здесь была скорость, и рамка
    //  сжималась плавно — на глаз это читалось как задержка ответа. Теперь
    //  смещение ставится сразу, а упругость даёт ПРУЖИНА на возврате.
    in->press_scale -= TINTER_PULSE_PRESS;
}

// Чем кончилось дело.
//
//  Успех: контур вспыхивает тёплым и расходится — «сделано».
//  Провал: красная вспышка и дрожь 40-60 мс — «нельзя, но я тебя услышал».
//  Цвет дублируется ФОРМОЙ (дрожь), поэтому читается и без цвета.
void tinter_feedback(TInteract *in, bool success)
{
    if (!in) return;

    in->frame_flash = 1.0f;
    in->frame_flash_deny = !success;

    if (!success)
    {
        in->frame_shake = TINTER_SHAKE_SECONDS;

        //  Отказ вжимает сильнее нажатия: разница нужна, чтобы «нельзя»
        //  чувствовалось даже когда игрок не смотрит на цвет.
        in->press_scale -= TINTER_PULSE_DENY;
        in->shake_amp  = 1.0f;
    }
    else
    {
        //  Успех — скачок НАРУЖУ: рамка «отпускает».
        in->frame_shake = 0.0f;
        in->press_scale += TINTER_PULSE_GRANT;
        in->shake_amp  = 0.0f;
    }
}

//  Отклик рамки: масштаб и сдвиг. Живёт здесь, а не в отрисовке, потому что
//  отрисовку тестами не проверить, а ФОРМУ отклика — можно.
void tinter_response(const TInteract *in, float *out_scale, float *out_shift)
{
    if (out_scale) *out_scale = 1.0f;
    if (out_shift) *out_shift = 0.0f;

    if (!in) return;

    float scale = 1.0f + in->press_scale;

    //  Защита от «улетело»: пружина без демпфера при большом dt может
    //  разойтись. 12 % — предел, за которым рамка уже не рамка.
    if (scale < 0.88f) scale = 0.88f;
    if (scale > 1.06f) scale = 1.06f;

    float shift = 0.0f;

    if (in->frame_shake > 0.0f && in->shake_amp > 0.0f)
    {
        //  Знак от ФАЗЫ, а не от static: фазу гоняет tinter_update по dt,
        //  поэтому два мира в одном процессе не мешают друг другу.
        //
        //  Частота 40 Гц, а не 14: тряска живёт 0.05 с, и на 14 Гц за это
        //  время синус не успевал сменить знак — то есть «тряска» была
        //  односторонним сдвигом вправо. Проверено тестом и выводом фазы
        //  покадрово: 0.017 -> 0.033 -> 0.050.
        float s = sinf(in->shake_phase*6.28318531f*40.0f);
        shift = (s >= 0.0f ? 1.0f : -1.0f)*2.0f*in->shake_amp;
        shift = (float)((int)shift);      // целые пиксели: полупиксель размывает
    }

    if (out_scale) *out_scale = scale;
    if (out_shift) *out_shift = shift;
}

const char *tinter_frame_message(const TInteract *in)
{
    return (in && in->frame_msg_alpha > 0.0f) ? in->frame_message : "";
}

// -----------------------------------------------------------------------------
//  Отрисовка
// -----------------------------------------------------------------------------
//  Пока моделей нет, каждый объект — коробка нужных габаритов.
//  Сундук коричневый, растение зелёное, дверь серая — по цвету сразу видно,
//  что это, не подходя вплотную. Когда появятся модели из Blender,
//  здесь будет DrawModel вместо ящика, а вся логика останется той же.

typedef struct { Color body, top; } TThingLook;

static TThingLook look_for(TThingKind kind, bool used)
{
    switch (kind)
    {
        case THING_CHEST:   return (TThingLook){ (Color){ 104, 66, 38, 255 }, (Color){ 132, 92, 52, 255 } };
        case THING_CABINET: return (TThingLook){ (Color){ 86, 62, 44, 255 }, (Color){ 110, 82, 58, 255 } };
        case THING_PLANT:
            return used ? (TThingLook){ (Color){ 62, 58, 40, 255 }, (Color){ 74, 70, 48, 255 } }
                        : (TThingLook){ (Color){ 58, 96, 46, 255 }, (Color){ 96, 132, 60, 255 } };
        case THING_DOOR:    return (TThingLook){ (Color){ 78, 74, 70, 255 }, (Color){ 96, 92, 86, 255 } };
        case THING_NOTE:    return (TThingLook){ (Color){ 208, 200, 176, 255 }, (Color){ 224, 218, 196, 255 } };
        case THING_NPC:     return (TThingLook){ (Color){ 92, 88, 104, 255 }, (Color){ 158, 134, 112, 255 } };
        case THING_ORE:
            //  Выработанная жила темнее: по цвету видно, что тут уже были,
            //  и не надо подходить, чтобы прочитать «выработано».
            return used ? (TThingLook){ (Color){ 54, 52, 50, 255 }, (Color){ 66, 64, 60, 255 } }
                        : (TThingLook){ (Color){ 92, 84, 74, 255 }, (Color){ 148, 128, 92, 255 } };
        default:            return (TThingLook){ (Color){ 120, 120, 120, 255 }, (Color){ 140, 140, 140, 255 } };
    }
}

static void draw_box(Vector3 center, Vector3 size, Color color)
{
    DrawCube(center, size.x, size.y, size.z, color);
    DrawCubeWires(center, size.x, size.y, size.z, (Color){ color.r/2, color.g/2, color.b/2, 255 });
}

// -----------------------------------------------------------------------------
//  Открытый сундук
// -----------------------------------------------------------------------------
//  Крышку рисуем не матрицами, а четырьмя точками, посчитанными вручную:
//  DrawCube у raylib не учитывает матрицу, поэтому поворот через rlRotatef
//  применялся к пустоте, и крышка торчала сбоку. Здесь всё честно.
//
//  Сундук открыт, пока открыта крышка (open_anim > 0), и остаётся открытым:
//  в игре 2004 года открытый сундук — это состояние, а не анимация.
// -----------------------------------------------------------------------------
static void draw_chest(const TInterObject *o, float open01, TThingLook look)
{
    float w = o->size.x, h = o->size.y, d = o->size.z;

    // ---------------------------------------------------------------- КОРПУС
    // Никаких «корпус + отдельная ложка сверху»: раньше их было три штуки
    // друг на друге, и сундук разваливался на кубики. Теперь корпус ровно
    // в габаритах объекта, а сверху — крышка.
    Vector3 body = { o->base.x, o->base.y + h*0.5f, o->base.z };
    draw_box(body, (Vector3){ w, h, d }, look.body);

    // Обвязка: две вертикальные полосы по бокам — сундук перестаёт быть
    // просто кубом, и сразу видно, где у него перед.
    Color band = { (unsigned char)(look.top.r*5/10),
                   (unsigned char)(look.top.g*5/10),
                   (unsigned char)(look.top.b*5/10), 255 };

    for (int side = 0; side < 2; side++)
    {
        float dx = (side == 0) ? -w*0.34f : w*0.34f;
        Vector3 bp = { o->base.x + dx, o->base.y + h*0.5f, o->base.z };
        draw_box(bp, (Vector3){ w*0.10f, h*1.01f, d*1.01f }, band);
    }

    // --------------------------------------------------------------- КРЫШКА
    // Петля на заднем верхнем ребре. Угол 0 — закрыта (плоскость вниз-вперёд),
    // 105° — откинута назад. Четыре угла считаем вручную: DrawCube матрицу
    // не учитывает, поэтому поворот через rlRotatef давал «крышку сбоку».
    Vector3 hinge = { o->base.x, o->base.y + h, o->base.z - d*0.5f };

    float ang = open01 * 105.0f * 3.14159f/180.0f;
    float cs = cosf(ang), sn = sinf(ang);

    // Вектор от петли к переднему краю: при 0° смотрит в +Z (вперёд),
    // при 90° — вверх. Отсюда (0, sin, cos).
    Vector3 dir = { 0.0f, sn, cs };

    float lw = w*1.04f;
    float t  = h*0.18f;

    // Верхняя плоскость крышки (4 угла)
    Vector3 a  = { hinge.x - lw*0.5f, hinge.y, hinge.z };
    Vector3 b  = { hinge.x + lw*0.5f, hinge.y, hinge.z };
    Vector3 a2 = { a.x, hinge.y + dir.y*d, hinge.z + dir.z*d };
    Vector3 b2 = { b.x, hinge.y + dir.y*d, hinge.z + dir.z*d };

    // Толщина крышки: при закрытой — вниз, при открытой — к игроку
    Vector3 nrm = { 0.0f, cs, -sn };

    Vector3 a3 = { a2.x, a2.y + nrm.y*t, a2.z + nrm.z*t };
    Vector3 b3 = { b2.x, b2.y + nrm.y*t, b2.z + nrm.z*t };

    Color lidTop  = look.top;
    Color lidSide = { (unsigned char)(look.top.r*6/10),
                      (unsigned char)(look.top.g*6/10),
                      (unsigned char)(look.top.b*6/10), 255 };

    // Верх крышки — двумя треугольниками
    DrawTriangle3D(a,  b,  b2, lidTop);
    DrawTriangle3D(a,  b2, a2, lidTop);

    // Торец — чтобы крышка была толстой, а не листом бумаги
    DrawTriangle3D(a2, b2, b3, lidSide);
    DrawTriangle3D(a2, b3, a3, lidSide);

    // Рёбра. Без них на тёмном полу крышка сливается с фоном.
    DrawLine3D(a,  a2, lidSide);
    DrawLine3D(b,  b2, lidSide);
    DrawLine3D(a2, b2, lidSide);
    DrawLine3D(a3, b3, lidSide);
    DrawLine3D(a2, a3, lidSide);
    DrawLine3D(b2, b3, lidSide);

    // ------------------------------------------------------- ВНУТРЕННОСТЬ
    // Тёмное дно видно только когда крышка приподнята. Рисуем ПОСЛЕ крышки
    // и чуть ниже её верхней плоскости, иначе оно перекрывает саму крышку.
    if (open01 > 0.12f)
    {
        float k = (open01 - 0.12f) / 0.88f;      // 0..1
        Vector3 bottom = { o->base.x, o->base.y + h*0.97f, o->base.z + d*0.04f };
        DrawCube(bottom, w*0.84f, 0.015f, d*0.84f, (Color){ 18, 12, 8, 255 });

        // Кромка «отворотов» — светлее дна, видно глубину
        Color rim = { (unsigned char)(look.body.r*8/10),
                      (unsigned char)(look.body.g*8/10),
                      (unsigned char)(look.body.b*8/10), 255 };
        DrawCubeWires(bottom, w*0.84f, 0.02f, d*0.84f, rim);

        T_UNUSED(k);
    }
}

// -----------------------------------------------------------------------------
//  Все объекты в мире (кроме травы — у неё свой проход)
// -----------------------------------------------------------------------------
void tinter_draw(const TInteract *in, Vector3 player_pos)
{
    if (!in) return;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];

        // Растения рисует tinter_draw_plants: им нужен свой шейдер.
        if (o->kind == THING_PLANT) continue;

        TThingLook look = look_for(o->kind, o->used);
        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        if (o->kind == THING_CHEST)
        {
            draw_chest(o, tinter_open_anim(in, i), look);
            continue;
        }

        // Человек. Рисуется отдельным проходом (см. tinter_draw_people):
        // там нужен целый Model, а не коробка.
        if (o->kind == THING_NPC) continue;

        draw_box(center, o->size, look.body);

        Vector3 top = center;
        top.y += o->size.y*0.5f - o->size.y*0.12f;
        draw_box(top, (Vector3){ o->size.x*1.02f, o->size.y*0.22f, o->size.z*1.02f }, look.top);
    }

    T_UNUSED(player_pos);
}

// -----------------------------------------------------------------------------
//  Люди в мире
// -----------------------------------------------------------------------------
//  Отдельный проход, потому что человек — это Model, а не DrawCube, и ему
//  нужен угол поворота к игроку. Считаем его здесь, а не в tinter_draw:
//  там нет ни времени кадра, ни доступа к моделям.
//
//  ПОЧЕМУ НЕ АНИМАЦИЯ НА КАЖДОГО: клипы idle у всех травниц одни и те же
//  (одна модель на роль). Обновляем скелет ОДИН раз за кадр в tnpc_update,
//  а здесь только ставим матрицу. Восемь человек — одна работа.
// Текущий угол доворота головы для объекта i — то, что уедет в tnpc_draw.
// Только чтение; нужно автотесту, чтобы увидеть «доворот начался с чужого
// угла» числами, не глядя на экран.
float tinter_face_angle(int index)
{
    if (index < 0 || index >= TINTER_MAX_OBJECTS) return 0.0f;
    return face[index];
}

bool tinter_face_known(int index)
{
    if (index < 0 || index >= TINTER_MAX_OBJECTS) return false;
    return face_ready[index];
}

void tinter_people_update(TInteract *in, TNpcSet *set, Vector3 player_pos, float dt)
{
    if (!in || !set) return;

    tnpc_update(set, dt);

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_NPC) continue;

        // Куда смотреть: на игрока, если он рядом. Если игрок далеко —
        // человек смотрит туда, куда повёрнут по карте (o->yaw).
        Vector3 pos = o->position;
        float dx = player_pos.x - pos.x;
        float dz = player_pos.z - pos.z;

        // Куда смотрит ГОЛОВА. Близко — на игрока, далеко — по карте.
        // Радиус был 8 м, и в зале это «всегда»: голова уже была повёрнута
        // на игрока с самого входа, и «верчения» не было видно. Четыре
        // метра дают заметное «провожание взглядом» и не выкручивают шею.
        float want = o->yaw;

        if (dx*dx + dz*dz < 4.0f*4.0f)
            want = tnpc_yaw_towards(pos, player_pos);

        if (!face_ready[i])
        {
            face[i] = o->yaw;       // стартуем с «как поставлено», без рывка
            face_ready[i] = true;
            body_face[i] = 0.0f;    // и тело тоже не довёрнуто
        }

        // Угол «через -π» не должен крутить человека полным оборотом.
        float d = want - face[i];
        while (d >  3.14159265f) d -= 6.28318531f;
        while (d < -3.14159265f) d += 6.28318531f;

        face[i] += d * (dt > 0.0f ? (dt*6.0f > 1.0f ? 1.0f : dt*6.0f) : 0.0f);

        // ТЕЛО доворачивается вслед за головой, но только на то, что голова
        // уже не может взять на себя (см. tnpc_body_turn). Иначе человек
        // сбоку так и оставался спиной, выворачивая шею до предела.
        //
        //  Предел меньше 180° намеренно: человек рядом должен СОБИРАТЬСЯ
        //  посмотреть, а не щёлкать лицом к игроку, как башня.
        float want_body = tnpc_body_turn(face[i], o->yaw);

        // Сглаживаем и тело — иначе на границе «голова уже не может» оно
        // дёргалось бы рывком.
        float bd = want_body - body_face[i];
        body_face[i] += bd * (dt > 0.0f ? (dt*4.0f > 1.0f ? 1.0f : dt*4.0f) : 0.0f);

        // ---- Чем человек занят -------------------------------------------------
        //
        //  Порядок старшинства простой и осмысленный:
        //    1) рядом игрок и он ещё не здоровался — ЖЕСТ (Wave), один раз;
        //    2) рядом игрок — смотрит на него, дело отложено;
        //    3) никого — работает по своему циклу (см. tinter_npc_is_busy).
        //
        //  Игрок важнее дела, но дело важнее «просто стоит»: зал, где все
        //  замерли лицом к двери, читается как витрина.
        {
            float dist2 = dx*dx + dz*dz;
            const float near2 = 4.0f*4.0f;

            if (dist2 < near2 && !in->npc_greeted[i])
            {
                in->npc_greeted[i] = true;
                in->npc_greet_t[i] = TINTER_GREET_SECONDS;
            }

            if (in->npc_greet_t[i] > 0.0f)
            {
                in->npc_greet_t[i] -= dt;
                if (in->npc_greet_t[i] < 0.0f) in->npc_greet_t[i] = 0.0f;
            }

            //  Ушли далеко — при следующем подходе пусть снова заметит. Порог
            //  «далеко» шире порога «близко» намеренно: без этого игрок,
            //  топчущийся на границе, заставлял человека махать бесконечно.
            if (dist2 > 9.0f*9.0f) in->npc_greeted[i] = false;

            if (in->npc_greet_t[i] > 0.0f)
                in->npc_act[i] = TNPC_ACT_GREET;
            else if (dist2 < near2)
                in->npc_act[i] = TNPC_ACT_IDLE;
            else if (tinter_npc_is_busy(i, in->clock))
                in->npc_act[i] = TNPC_ACT_WORK;
            else
                in->npc_act[i] = TNPC_ACT_IDLE;
        }
    }
}

void tinter_draw_people(const TInteract *in, TNpcSet *set, Vector3 player_pos,
                        float dt, Camera3D cam)
{
    if (!in || !set) return;

    // dt оставлен в подписи только для совместимости: обновление состояния
    // (скелет, доворот) теперь делает tinter_people_update ДО отрисовки.
    //
    //  ГРАБЛИ: раньше tnpc_update и сглаживание доворота жили ЗДЕСЬ, а
    //  функцию звали дважды за кадр (снимок для пятна и экран). Второй
    //  проход получал уже другой угол, кэш позы сбрасывался, и скелет с
    //  вершинами считался заново — на ровном месте, каждый кадр.
    (void)dt;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_NPC) continue;

        const TNpcModel *role = tnpc_role_model(set, o->npc_role);

        Color cloth = o->shop[0] ? (Color){ 96, 82, 58, 255 }     // торговец: бурый
                                   : (Color){ 74, 96, 70, 255 };  // травница: зелёный
        Color skin  = (Color){ 198, 164, 130, 255 };

        // Роль «как поставлено по карте» и роль «куда смотрит» разведены:
        // тело стоит на o->yaw, а голова поворачивается на угол к игроку
        // (face[i]) — доворот делает tnpc_draw, вокруг шеи и не больше 75°.
        // Номер кадра — чтобы второй проход (снимок для пятна) не получил
        // закэшированную позу от первого. Один и тот же кадр — одна поза.
        // Тело — «как поставлено по карте» плюс доворот к игроку; голова —
        // внутри тела, на свой предел (см. tnpc_head_turn / tnpc_body_turn).
        //  Клип по делу. Ставим ДО отрисовки: tnpc_draw_ex рисует то, что
        //  сейчас в скелете, а скелет задаёт клип.
        //
        //  ГРАБЛИ (уже проходили): uniform'ы и позы надо ставить при
        //  включённом состоянии — здесь это «до вызова рисования», а не
        //  после. Иначе кадр рисуется в позе ПРОШЛОГО клипа, и переход
        //  «работал -> заметил» не виден вовсе.
        {
            TNpcModel *m = (TNpcModel *)role;     // поза — не константные данные

            if (m && m->loaded)
                tnpc_play_activity(m, (TNpcActivity)in->npc_act[i]);
        }

        tnpc_draw_ex(set, role, o->position, o->yaw + body_face[i],
                     cloth, skin, face[i], &cam, tnpc_frame_id());
    }
}

void tinter_draw_hud(const TInteract *in)
{
    if (!in) return;

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    // --- Прицел: маленькая точка в центре ------------------------------------
    //  Зачем: без прицела непонятно, куда именно «наводиться».
    const int cx = sw/2, cy = sh/2;

    Color dot = (in->focused >= 0) ? (Color){ 240, 210, 140, 255 }
                                   : (Color){ 220, 220, 220, 150 };

    DrawRectangle(cx - 1, cy - 1, 3, 3, dot);

    // Четыре штриха вокруг — «рогатки» прицела, как в старых играх
    int gap = (in->focused >= 0) ? 7 : 9;
    int len = (in->focused >= 0) ? 6 : 4;
    DrawRectangle(cx - gap - len, cy, len, 1, dot);
    DrawRectangle(cx + gap, cy, len, 1, dot);
    DrawRectangle(cx, cy - gap - len, 1, len, dot);
    DrawRectangle(cx, cy + gap, 1, len, dot);

    // --- Текущее задание ------------------------------------------------------
    //  Небольшая строка внизу слева: что от тебя хотят прямо сейчас.
    //  Иначе игрок берёт задание и забывает, что делать.
    if (in->quest_line[0])
    {
        int sh2 = GetScreenHeight();
        thud_draw_text(in->quest_line, (Vector2){ 24.0f, (float)sh2 - 96.0f },
                       18.0f, (Color){ 206, 190, 152, 235 });
    }

    // --- Сумка: короткая сводка ------------------------------------------------
    //  Полный экран открывается на I. Здесь только строчка «сумка: 3 травы,
    //  15 монет», чтобы не заслонять игру.
    {
        char full[128];

        if (in->bag.money > 0)
            snprintf(full, sizeof(full), "монеты %d   [I] сумка", in->bag.money);
        else
            snprintf(full, sizeof(full), "[I] сумка");

        Vector2 m = MeasureTextEx(thud_font(), full, 17.0f, 1.0f);
        thud_draw_text(full, (Vector2){ (float)GetScreenWidth() - m.x - 22.0f, 18.0f },
                       17.0f, (Color){ 206, 190, 152, 220 });
    }

    // --- Подсказка действия больше не висит по центру экрана: она ушла
    // под 2D-рамку объекта (см. tinter_draw_focus_frame).
}

// 2D-рамка вокруг объекта в прицеле + подпись под ней.
//  Так это выглядело в Deus Ex (2000): плоские уголки на экране, под ними
//  название предмета, и только потом — что с ним можно сделать.
//  Камера нужна, чтобы перевести мировые координаты в экранные.
// -----------------------------------------------------------------------------
//  Рамка выделения
// -----------------------------------------------------------------------------
//  Правила, по которым она живёт (каждое — про то, что видно глазами):
//
//   * ЧЕТЫРЕ УГОЛКА, а не прямоугольник. Полная обводка закрывает силуэт
//     объекта и выглядит как «дешёвая подсветка».
//   * ПОЯВЛЕНИЕ ПРУЖИНОЙ: уголки расходятся из центра с перелётом ~6%.
//     Линейный рост читается как рывок.
//   * КАСКАД: сначала контур, через 0.12 с название, ещё через 0.08 с
//     действия.
//   * ДЫХАНИЕ в покое: ±1.5 пикселя с периодом 2.5 с. Пульсация есть
//     ТОЛЬКО пока не выбрано — так «навёл» и «выбрал» различимы.
//   * ПЕРЕЕЗД при смене цели: рамка морфится, а не гаснет и не щёлкает.
//   * ПЛАШКА ПЕРЕКЛЮЧАЕТ СТОРОНУ: над рамкой, а если сверху нет места —
//     под ней. Текст не уезжает за край экрана никогда.
//   * Прижимается к безопасной зоне у краёв: сдвигается, а не обрезается.
// Модели людей. Раньше рамка вокруг человека считалась по габариту
// цилиндра и висела выше роста; теперь ей нужна голова, а это модель.
// Указатель ставит main.c один раз при загрузке (tinter_set_npc_set).
static const struct TNpcSet *G_npc_set = NULL;

void tinter_set_npc_set(const struct TNpcSet *set)
{
    G_npc_set = set;
}

// Пересчёт «сырого» каскада в альфу с задержкой: пока v не дошло до lo,
// строка не видна вовсе, дальше проявляется плавно (smoothstep).
static float remap01(float v, float lo, float len)
{
    float t = (v - lo)/len;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t*t*(3.0f - 2.0f*t);
}

int tinter_frame_target_index(const TInteract *in)
{
    if (!in) return -1;

    //  УХОД РАМКИ. Раньше функция рисования выходила при frame_index < 0 —
    //  то есть рамка гасла мгновенно, и выхода (200-300 мс) не было видно
    //  вообще. Теперь помним последнюю цель (frame_ghost) и дорисовываем
    //  её, пока пружина не сдуется в ноль.
    //
    //  Решение вынесено из отрисовки намеренно: внутри функции рисования
    //  его нельзя проверить без GL, а именно здесь и был баг. Тест зовёт
    //  эту функцию — и падает, если вернуть выход по одному frame_index.
    int idx = (in->frame_index >= 0) ? in->frame_index : in->frame_ghost;

    if (idx < 0 || idx >= in->object_count) return -1;
    if (in->frame_spring < 0.01f) return -1;

    return idx;
}

void tinter_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    int idx = tinter_frame_target_index(in);
    if (idx < 0) return;

    const TInterObject *o = &in->objects[idx];

    //  Видимость цели считаем ЗДЕСЬ, а не берём in->cover.
    //
    //  Причина: пока рамка гаснет (frame_index уже -1, рисуется frame_ghost),
    //  in->cover относится к НОВОЙ цели или к «ничего». А рамка гаснет на
    //  СТАРОМ объекте — и если игрок успел шагнуть за угол, эта рамка должна
    //  стать отметкой «за укрытием», а не обводить то, чего больше не видно.
    //  Один лишний расчёт луча на кадр — дешевле, чем соврать в этот момент.
    TInterCover cover = tinter_cover_at(in, idx, cam);

    //  Без карты (тесты, игра без геометрии) — доверяем тому, что посчитал
    //  tinter_update: тогда поведение остаётся прежним, и укрытия просто нет.
    if (!G_level) cover = in->cover;

    //  Полностью скрытая цель: рамки НЕТ, вместо неё — ромб «здесь что-то
    //  есть, но не для тебя». Ниже считаем прямоугольник, чтобы отметке было
    //  куда встать: габарит на экране у перекрытого объекта всё равно есть,
    //  если он в поле зрения.
    const bool hidden = (cover == TINTER_COVER_HIDDEN);

    // Восемь углов коробки объекта: по ним получаем габарит на экране.
    float hx = o->size.x*0.5f, hz = o->size.z*0.5f;
    Vector3 base = o->base;
    base.y -= 0.02f;   // чуть ниже пола, чтобы нижний край не резался

    Vector3 corners[8] = {
        { base.x - hx, base.y,          base.z - hz },
        { base.x + hx, base.y,          base.z - hz },
        { base.x - hx, base.y,          base.z + hz },
        { base.x + hx, base.y,          base.z + hz },
        { base.x - hx, base.y + o->size.y, base.z - hz },
        { base.x + hx, base.y + o->size.y, base.z - hz },
        { base.x - hx, base.y + o->size.y, base.z + hz },
        { base.x + hx, base.y + o->size.y, base.z + hz },
    };

    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    int visible = 0;

    for (int i = 0; i < 8; i++)
    {
        Vector2 p = GetWorldToScreen(corners[i], cam);

        // Объект позади камеры — GetWorldToScreen вернёт мусорные значения.
        if (!isfinite(p.x) || !isfinite(p.y)) continue;
        if (p.x < -4000.0f || p.x > 8000.0f || p.y < -4000.0f || p.y > 8000.0f) continue;

        if (p.x < minx) minx = p.x;
        if (p.y < miny) miny = p.y;
        if (p.x > maxx) maxx = p.x;
        if (p.y > maxy) maxy = p.y;
        visible++;
    }

    if (visible < 2) return;

    float cx0 = (minx + maxx)*0.5f;
    float cy0 = (miny + maxy)*0.5f;

    // Воздух по краям растёт с расстоянием: вблизи 14 px, вдали до 26 —
    // рамка «парит» вокруг предмета, а не обнимает его вплотную.
    float dist = Vector3Distance(cam.position, o->base);
    float pad = 14.0f + dist*4.0f;
    if (pad > 26.0f) pad = 26.0f;

    // ЧЕЛОВЕК: рамка по ГОЛОВЕ И ПЛЕЧАМ, а не по всему габариту.
    //
        //  Габарит человека — 1.75 м цилиндра: рамка выше роста, подпись над ней
        //  висит над шляпой и перекрывает её, а при разговоре вплотную — половину
        //  экрана. Голова и плечи — это то, на что мы смотрим, и рамка там
        //  читается как «вот собеседник».
    float top_limit = 1e9f;

    if (o->kind == THING_NPC)
    {
        const TNpcModel *role = G_npc_set ? tnpc_role_model(G_npc_set, o->npc_role) : NULL;

        if (role && role->loaded && role->head_center.y > 0.1f)
        {
            Matrix mat = tnpc_model_matrix(role, o->position, o->yaw);

            // Низ рамки — на уровне плеч: от головы вниз на полторы её
            // высоты. Верх — макушка (голова по костям, без кончика шляпы).
            float head = role->head_height > 0.05f ? role->head_height : 0.24f;

            Vector3 shoulder = { role->head_center.x, role->head_center.y - head*1.5f,
                                 role->head_center.z };
            Vector3 crown    = { role->head_center.x, role->head_center.y + head*0.5f,
                                 role->head_center.z };

            Vector2 sh = GetWorldToScreen(Vector3Transform(shoulder, mat), cam);
            Vector2 cr = GetWorldToScreen(Vector3Transform(crown, mat), cam);

            if (isfinite(sh.y) && isfinite(cr.y) && cr.y < sh.y)
            {
                miny = cr.y - 8.0f;
                maxy = sh.y + 8.0f;

                top_limit = miny;
            }
        }
    }

    Rectangle probe = { minx - pad, miny - pad, maxx - minx + pad*2, maxy - miny + pad*2 };

    T_UNUSED(top_limit);

    if (probe.width < 6.0f || probe.height < 6.0f) return;
    if (probe.width > GetScreenWidth()*1.5f) return;   // стоим вплотную — не рисуем

    Rectangle r = probe;

    // Минимальный размер: на мелкой траве вдали рамка схлопывалась в точку.
    const float min_side = 30.0f;
    if (r.width < min_side)  { r.x -= (min_side - r.width)*0.5f;  r.width = min_side; }
    if (r.height < min_side) { r.y -= (min_side - r.height)*0.5f; r.height = min_side; }

    // ---- Переезд с прошлой цели --------------------------------------------
    //  Интерполируем ИЗ старого места, пока morph не дошёл до 1. Это и есть
    //  «фокус переехал», вместо «мигнуло».
    Rectangle target_rect = r;

    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float m = in->frame_morph;
        float e = m*m*(3.0f - 2.0f*m);          // плавно, без рывка в конце

        r.x      = in->frame_from.x      + (target_rect.x      - in->frame_from.x)*e;
        r.y      = in->frame_from.y      + (target_rect.y      - in->frame_from.y)*e;
        r.width  = in->frame_from.width  + (target_rect.width  - in->frame_from.width)*e;
        r.height = in->frame_from.height + (target_rect.height - in->frame_from.height)*e;
    }

    // Запоминаем место этого кадра: из него будет переезд при смене цели.
    {
        TInteract *mutable_in = (TInteract *)in;
        mutable_in->frame_prev = r;
    }

    float ap = in->frame_spring;

    float H  = (float)GetScreenHeight();
    float ui = H/720.0f;                       // масштаб UI от высоты, а не «пикселей»
    if (ui < 1.0f) ui = 1.0f;
    if (ui > 2.5f) ui = 2.5f;

    // Общая прозрачность: на выходе рамка ГАСНЕТ, а не просто сжимается.
    float fade = ap*2.0f;
    if (fade > 1.0f) fade = 1.0f;

    // Рождение: уголки расходятся из центра. ap > 1 — перелёт.
    {
        float k = 0.2f + 0.8f*ap;
        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    // Дыхание только в hover. «calm» плавно уводит амплитуду к нулю, когда
    // цель выбрана (идёт frame_timer): рамка замирает без щелчка.
    //
    //  Раньше frame_clock и calm были static внутри функции — то есть общими
    //  на процесс. Тесты гоняют два мира в одном процессе, и такое состояние
    //  уже подводило. Теперь оба живут в структуре (clock/calm) и сбрасываются
    //  в tinter_init.
    {
        TInteract *mi = (TInteract *)in;

        float dt_f = GetFrameTime();
        mi->clock += dt_f;

        float calm_t = (in->frame_timer > 0.0f) ? 1.0f : 0.0f;
        float a = dt_f*14.0f; if (a > 1.0f) a = 1.0f;
        mi->calm += (calm_t - mi->calm)*a;

        if (!in->frame_from_valid || in->frame_morph >= 1.0f)
        {
            float breath = sinf(mi->clock*(6.28318531f/2.5f))*1.5f*(1.0f - mi->calm);
            r.x -= breath; r.y -= breath;
            r.width += breath*2.0f; r.height += breath*2.0f;
        }
    }

    bool held = (in->frame_timer > 0.0f);

    // Контур нейтральный. Акцент (янтарь) — только на кнопке действия.
    Color frame_col = held ? (Color){ 206, 206, 198, 215 }
                           : (Color){ 236, 234, 226, 235 };

    // ---- Отклик: пружина, а не линейное сжатие -----------------------------
    //
    //  1) Нажатие — тычок ВНУТРЬ (2.8 %), возврат с перелётом: рамка
    //     сжимается и чуть выходит за норму. Линейное сжатие читалось как
    //     «дёрнулось», пружина — как «нажалось».
    //  2) Успех — толчок НАРУЖУ (1.5 %): «отпустило».
    //  3) Провал — вжатие 3 % и тряска 0.05 с. Знак тряски от ФАЗЫ, а не от
    //     static: кадр повторяем, и два мира не мешают друг другу.
    //
    //  Сама форма отклика считается в tinter_response — её проверяют тесты.
    {
        float rscale = 1.0f, rshift = 0.0f;
        tinter_response(in, &rscale, &rshift);

        if (rscale != 1.0f)
        {
            r.x = cx0 + (r.x - cx0)*rscale;
            r.y = cy0 + (r.y - cy0)*rscale;
            r.width  *= rscale;
            r.height *= rscale;
        }

        if (rshift != 0.0f) r.x += rshift;
    }

    if (in->frame_flash > 0.0f)
    {
        float f = in->frame_flash;

        if (in->frame_flash_deny)
        {
            frame_col = (Color){ (unsigned char)(232 + 20*f), (unsigned char)(110*f + 60*(1.0f - f)),
                                 (unsigned char)(80*(1.0f - f) + 40*f), frame_col.a };
        }
        else
        {
            frame_col = (Color){ 255, (unsigned char)(224 + 30*f),
                                 (unsigned char)(160 + 60*f), frame_col.a };
        }

        // Успех «расходится»: контур на эти 180 мс чуть больше.
        float g = 1.0f + 0.035f*f;
        r.x = r.x - r.width *(g - 1.0f)*0.5f;
        r.y = r.y - r.height*(g - 1.0f)*0.5f;
        r.width  *= g;
        r.height *= g;
    }

    // ---- У краёв экрана рамка ПРИЖИМАЕТСЯ, а не обрезается -------------------
    {
        const float safe = 6.0f*ui;
        float sw = (float)GetScreenWidth();

        if (r.x < safe)                 { r.width  -= safe - r.x; r.x = safe; }
        if (r.y < safe)                 { r.height -= safe - r.y; r.y = safe; }
        if (r.x + r.width  > sw - safe) r.width  = sw - safe - r.x;
        if (r.y + r.height > H  - safe) r.height = H  - safe - r.y;

        if (r.width  < 14.0f) r.width  = 14.0f;
        if (r.height < 14.0f) r.height = 14.0f;
    }

    // ---- Что писать: панель прибора -----------------------------------------
    //
    //  Раньше здесь собиралась подпись из трёх строк (название, действие,
    //  сообщение) и клалась плашкой рядом с рамкой. Deus Ex так не делал: он
    //  показывал ПОКАЗАНИЕ прибора — несколько коротких строк с состоянием
    //  цели, выноской и дистанцией. Отсюда панель:
    //
    //    строка 1  название цели
    //    строка 2  вид · дистанция до неё
    //    строка 3  СОСТОЯНИЕ (закрыто / пусто / растёт 60% / перекрыто)
    //    строка 4  у человека — отношение («насторожен»)
    //    строка 5  у человека — что он говорит прямо сейчас
    //
    //  Содержимое строк считается в tinter_panel_lines: там его проверяют
    //  тесты. Здесь — только место и кисть.
    char  rows[TINTER_PANEL_MAX][TINTER_PANEL_TEXT];
    Color row_cols[TINTER_PANEL_MAX];
    int   row_n = tinter_panel_lines(in, o, cover, rows, row_cols, TINTER_PANEL_MAX);

    //  Строка действия («[E] сорвать» / причина отказа) идёт ОТДЕЛЬНО, ниже:
    //  это не данные о цели, а то, что игроку предлагают сделать. Смешивать
    //  их в одном списке — та же ошибка, что «[E] торговать (Q — поговорить)»:
    //  прибор начинал обещать не то, что произойдёт.
    char action[96];
    tinter_frame_action_text_pick(o, &in->pick, action, sizeof(action));

    bool unavailable = tinter_unavailable_reason(o, NULL, 0);

    // Печатаем текст по букве (сообщение после действия) — приём из
    // двухтысячных: глаз ловит движение текста раньше, чем прочитает его.
    char typed[128];
    const char *msg = tinter_frame_message(in);
    snprintf(typed, sizeof(typed), "%s", msg);

    if (msg[0] && in->frame_msg_chars < (int)strlen(msg))
    {
        int n = in->frame_msg_chars;
        if (n < 0) n = 0;
        if (n > (int)sizeof(typed) - 1) n = (int)sizeof(typed) - 1;

        while (n > 0 && ((unsigned char)msg[n] & 0xC0) == 0x80) n--;   // не режем букву
        typed[n] = '\0';
    }

    //  Каскад: контур → панель → строка действия. Раньше название и действия
    //  шли двумя отдельными альфами (frame_info / frame_actions). Теперь
    //  каскадом управляет сама панель (in->panel, свой вход/выход 0.18/0.22 с),
    //  а frame_info/frame_actions остались для отладочной панели F10 и тестов.
    float ta = remap01(in->frame_info,    0.43f, 0.57f)*fade;
    float aa = remap01(in->frame_actions, 0.50f, 0.50f)*fade;
    T_UNUSED(ta);
    T_UNUSED(aa);

    //  Крышка панели (panel) идёт поверх каскада: она медленнее и это видно.
    float pa = in->panel*fade;
    if (pa > 1.0f) pa = 1.0f;

    // ---- Место панели -------------------------------------------------------
    //  Строк в панели столько, сколько их реально есть, плюс строка действия.
    //  Считаем ДО рисования: подпись о результате тоже надо куда-то поставить,
    //  и она должна знать, где панель (иначе ляжет на неё).
    float ui_h = (float)GetScreenHeight()/720.0f;
    if (ui_h < 1.0f) ui_h = 1.0f;

    float row_h = 16.0f*ui_h;
    int   panel_rows = row_n + 1;              // + строка действия

    TTargetPanel panel;
    thud_panel_rect(r, panel_rows, row_h, 132.0f*ui_h, &panel);

    //  Сообщение после действия («взял: полынь») — отдельная строка ПОД
    //  панелью. Так она не сдвигает показания и не перерисовывает панель
    //  в момент, когда игрок уже начал её читать.
    float msg_alpha = in->frame_msg_alpha;
    Rectangle msg_box = { panel.box.x, panel.box.y + panel.box.height + 6.0f,
                          panel.box.width, 18.0f*ui_h };

    if (msg_box.y + msg_box.height > H - 6.0f)
        msg_box.y = panel.box.y - msg_box.height - 6.0f;

    // ---- Геометрия контура --------------------------------------------------
    float hold = (in->hold_index >= 0) ? in->hold : 0.0f;
    if (hold > 1.0f) hold = 1.0f;

    float arm   = (8.0f + 8.0f*(ap > 1.0f ? 1.0f : ap))*ui*(1.0f + 0.30f*hold);
    // Толщина от высоты экрана: 720p → 1, 1080p → 2, 1440p → 3.
    float thick = fmaxf(1.0f, roundf(ui));

    // Альфа контура: при переезде рамка чуть прозрачнее — так переход
    // читается мягче.
    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float a = 0.55f + 0.45f*in->frame_morph;
        frame_col.a = (unsigned char)(frame_col.a*a);
    }

    frame_col.a = (unsigned char)(frame_col.a*fade);

    // Недоступное — приглушённый контур: не «светится», но и не исчезает.
    // Без этого игрок не понимал, что рамка вообще что-то нашла.
    if (unavailable)
    {
        frame_col = (Color){ (unsigned char)(frame_col.r*0.62f),
                             (unsigned char)(frame_col.g*0.62f),
                             (unsigned char)(frame_col.b*0.66f),
                             (unsigned char)(frame_col.a*0.72f) };
    }

    // ---- ПЕРЕКРЫТО: контур пунктиром ---------------------------------------
    //
    //  Здесь нельзя оставлять сплошной контур. Сплошной читается как «цель
    //  в руках», а она за стеной: игрок начинает жать E сквозь камень.
    //  Пунктир — тот же уголок, но пунктирный, и это видно боковым зрением,
    //  ещё до чтения строки «ПЕРЕКРЫТО».
    const bool partial = (cover == TINTER_COVER_PARTIAL);

    if (hidden)
    {
        //  Только отметка. Ни уголков, ни полоски заряда: жать E некуда,
        //  и прибор об этом говорит формой, а не цветом.
        thud_draw_hidden_marker(r, fade, in->flow);

        TInteract *mi = (TInteract *)in;
        mi->frame_rect = r;
        mi->panel_rect = (Rectangle){ 0 };

        return;
    }

    if (partial)
    {
        //  Рисуем шесть коротких штрихов на каждой стороне вместо сплошных
        //  «уголков»: форма та же, характер другой.
        const float dash = fmaxf(3.0f, 4.0f*ui);
        const float gap  = fmaxf(3.0f, 4.0f*ui);
        const float arm_limit = fminf(r.width, r.height)*0.5f;

        float arm_p = fminf(arm, arm_limit);
        if (arm_p < dash*2.0f) arm_p = dash*2.0f;

        float step = dash + gap;
        int   cnt  = (int)(arm_p/step);
        if (cnt < 1) cnt = 1;

        for (int i = 0; i < cnt; i++)
        {
            float off = (float)i*step;

            // верх-лево (горизонталь и вертикаль), и так по кругу
            DrawRectangle((int)(r.x + off), (int)r.y, (int)dash, (int)thick, frame_col);
            DrawRectangle((int)r.x, (int)(r.y + off), (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + r.width - off - dash), (int)r.y,
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)(r.x + r.width - thick), (int)(r.y + off),
                          (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + off), (int)(r.y + r.height - thick),
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)r.x, (int)(r.y + r.height - off - dash),
                          (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + r.width - off - dash), (int)(r.y + r.height - thick),
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)(r.x + r.width - thick), (int)(r.y + r.height - off - dash),
                          (int)thick, (int)dash, frame_col);
        }
    }
    else
    {
        thud_draw_corner_frame(r, frame_col, thick, arm);
    }

    // Полоска заряда — ПОСЛЕ рамки, но ДО панели: она часть рамки, а не
    // отдельное окно.
    thud_draw_hold_progress(r, hold, frame_col, ui);

    // ---- Панель и выноска ---------------------------------------------------
    {
        //  Строки уходят в HUD как есть; последняя — строка действия, с
        //  янтарной клавишей внутри. Цвет клавиши задаёт HUD, а не данные.
        TPanelLine lines[TINTER_PANEL_MAX + 1];
        int n = 0;

        for (int i = 0; i < row_n && n < TINTER_PANEL_MAX; i++, n++)
        {
            //  «%.63s»: панель отдаёт строки фиксированной длины, и обрезка
            //  здесь нужна явная — иначе компилятор справедливо ругается,
            //  что буфер строки меньше источника, а игрок увидит мусор на
            //  конце строки при смене шрифта с узкого на широкий.
            snprintf(lines[n].text, sizeof(lines[n].text), "%.63s", rows[i]);
            lines[n].color = row_cols[i];
        }

        if (action[0])
        {
            snprintf(lines[n].text, sizeof(lines[n].text), "%.63s", action);
            lines[n].color = unavailable ? (Color){ 176, 96, 76, 255 }
                                         : (Color){ 235, 214, 168, 255 };
            n++;
        }

        //  Альфа строк: панель появляется своим ходом (pa), но ПЕРВАЯ строка
        //  не должна ждать каскада — она часть показания.
        float glitch = in->glitch;

        if (pa > 0.02f)
        {
            thud_draw_target_panel(&panel, lines, pa, in->flow, glitch);

            //  Запоминаем место панели: подпись о результате прижимается к
            //  ней, а не к центру экрана.
            {
                TInteract *mi = (TInteract *)in;
                mi->panel_rect = panel.box;
                mi->frame_rect = r;
            }
        }
    }

    // ---- Сообщение о результате ---------------------------------------------
    //  Отдельно от панели и с печатью по буквам: это не показание прибора,
    //  а «что произошло». Держим под панелью, в той же колонке.
    if (msg_alpha > 0.01f && typed[0])
    {
        Font font = thud_font();
        float size = 14.0f*ui_h;

        Vector2 m = MeasureTextEx(font, msg, size, 1.0f);
        float tw = m.x;

        //  Жёсткая ширина — ширина панели: сообщение не должно растягивать
        //  колонку. Длинное сообщение режем по словам, а не по буквам.
        float max_w = panel.box.width - 14.0f*ui_h;

        if (tw <= max_w)
        {
            const char *cut = typed;
            Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
            draw_text_shadow(font, cut,
                             (Vector2){ roundf(msg_box.x + 7.0f*ui_h),
                                        roundf(msg_box.y) }, size, mc);
        }
        else
        {
            //  Перенос по словам выполняет t_ui (там уже есть готовый
            //  измеритель), но тянуть UI в t_interact ради двух строк — нет.
            //  Поэтому здесь один честный приём: режем по последнему пробелу
            //  и печатаем две строки.
            char first[128];
            snprintf(first, sizeof(first), "%s", typed);

            int cut_at = -1;
            for (int i = 0; first[i]; i++)
            {
                if (first[i] != ' ') continue;

                first[i] = '\0';
                Vector2 w = MeasureTextEx(font, first, size, 1.0f);
                first[i] = ' ';

                if (w.x > max_w) break;
                cut_at = i;
            }

            if (cut_at > 0)
            {
                first[cut_at] = '\0';
                const char *rest = typed + cut_at + 1;

                Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);

                draw_text_shadow(font, first,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y) },
                                 size, mc);
                draw_text_shadow(font, rest,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y + size + 2.0f) },
                                 size, mc);
            }
            else
            {
                Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
                draw_text_shadow(font, typed,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y) },
                                 size, mc);
            }
        }
    }
}

// Летящие в сумку предметы и слайдеры «трава +1».
// Рисуется в экранных координатах, поверх 3D.
void tinter_draw_pickup_fx(const TInteract *in, Camera3D cam)
{
    if (!in) return;

    for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
    {
        const TPickup *p = &in->pickups[i];
        if (!p->active) continue;

        // Старт в мире — переводим в экран каждый кадр: камера-то движется,
        // и предмет должен вылетать из сундука, а не из точки на экране.
        Vector2 a = GetWorldToScreen(p->from, cam);
        Vector2 b = { p->to.x, p->to.y };

        if (!isfinite(a.x) || a.x < -3000.0f) continue;

        float t = p->t;
        float e = t*t*(3.0f - 2.0f*t);          // плавно разгоняется и тормозит

        Vector2 p0 = { a.x + (b.x - a.x)*e, a.y + (b.y - a.y)*e };

        // Дуга: вылетает вверх, потом падает в правый нижний угол.
        p0.y -= sinf(t*3.14159f) * 90.0f * p->arc * 3.0f;

        float size = 16.0f * (1.0f + 0.5f*sinf(t*3.14159f)) * (1.0f - 0.35f*t);

        Color icon = p->money ? (Color){ 226, 196, 96, 255 }
                              : (Color){ 160, 200, 120, 255 };
        float alpha = (t > 0.8f) ? (1.0f - t)*5.0f : 1.0f;

        // Летит НАСТОЯЩИЙ спрайт предмета из атласа, а не нарисованная
        // палочка: игрок сразу видит, что именно подобрал. Своя иконка
        // берётся из HUD — там таблица «название -> тайл», заполненная
        // при загрузке (thud_set_item_sprite).
        int seg = p->money ? therb_item_segment("монеты") : thud_item_segment(p->label);

        float draw = 34.0f * (1.0f + 0.35f*sinf(t*3.14159f)) * (1.0f - 0.30f*t);

        Texture2D atlas = therb_item_texture();

        if (atlas.id > 0)
        {
            Rectangle src = thud_atlas_tile(atlas, seg);

            // Отрисовка по центру точки: спрайт «висит» в воздухе
            Rectangle dst = { p0.x - draw*0.5f, p0.y - draw*0.5f, draw, draw };
            DrawTexturePro(atlas, src, dst, (Vector2){ 0, 0 }, 0.0f,
                           Fade(WHITE, alpha));
        }
        else if (p->money)
        {
            DrawRing(p0, size*0.35f, size*0.5f, 0.0f, 360.0f, 16, Fade(icon, alpha));
        }

        // Подпись летит вместе с предметом
        char label[64];
        snprintf(label, sizeof(label), "%s +%d", p->label, p->count);

        Font f = thud_font();
        Vector2 m = MeasureTextEx(f, label, 15.0f, 1.0f);
        thud_draw_text(label, (Vector2){ p0.x + 14.0f, p0.y - 8.0f }, 15.0f, Fade(icon, alpha*0.9f));
        T_UNUSED(m);
    }
}

// Слайдер «трава +1»: выезжает справа и через две секунды уезжает обратно.
void tinter_draw_sliders(const TInteract *in)
{
    if (!in) return;

    float y = GetScreenHeight()*0.42f;

    for (int i = 0; i < in->slider_count; i++)
    {
        const TSlider *sl = &in->sliders[i];

        // 0..0.25 — выезд, 0.25..1.9 — стоит, 1.9..2.2 — уезд
        float slide = 1.0f;
        if (sl->t < 0.25f)      slide = sl->t/0.25f;
        else if (sl->t > 1.9f)  slide = 1.0f - (sl->t - 1.9f)/0.3f;
        if (slide < 0.0f) slide = 0.0f;
        if (slide > 1.0f) slide = 1.0f;

        // Чуть сглаживаем
        slide = slide*slide*(3.0f - 2.0f*slide);

        Font f = thud_font();
        Vector2 m = MeasureTextEx(f, sl->text, 18.0f, 1.0f);

        float base = GetScreenWidth() - 22.0f;         // правый край
        float x = base - (m.x + 20.0f)*slide;

        float yy = y + (float)i*30.0f;

        DrawRectangle((int)x, (int)(yy - 4), (int)(m.x + 20), 28,
                      Fade((Color){ 14, 13, 16, 200 }, slide));
        DrawRectangle((int)x, (int)(yy - 4), 2, 28,
                      Fade((Color){ 190, 210, 150, 230 }, slide));
        thud_draw_text(sl->text, (Vector2){ x + 12.0f, yy }, 18.0f,
                       Fade((Color){ 214, 226, 186, 255 }, slide));
    }
}

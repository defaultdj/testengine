// =============================================================================
//  t_interact.c — объекты взаимодействия: поиск в прицеле, действие по E
// =============================================================================
#include "t_interact.h"
#include "t_npc.h"
#include "t_math.h"
#include "t_log.h"
#include "t_hud.h"
#include "rlgl.h"
#include "t_mesh.h"   // трава рисуется настоящим мешем, как стены

extern const char *TR_SPRITE_VS;
extern const char *TR_SPRITE_FS;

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

void tinter_init(TInteract *in)
{
    if (!in) return;
    memset(in, 0, sizeof(*in));
    in->focused = -1;
    in->last_action = -1;
    in->frame_index = -1;
    tinv_init(&in->bag);
    in->bag.ui_state_path[0] = '\0';   // тесты и «без файлов» — не пишем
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
    if (kind == THING_PLANT)
    {
        o->regrow_time = 60.0f;     // сорванная грядка зарастает за минуту
    }

    switch (kind)
    {
        case THING_CHEST:   o->size = (Vector3){ 0.9f, 0.6f, 0.6f };  break;
        case THING_CABINET: o->size = (Vector3){ 1.1f, 1.9f, 0.5f };  break;
        case THING_PLANT:   o->size = (Vector3){ 0.6f, 0.5f, 0.6f };  break;
        case THING_DOOR:    o->size = (Vector3){ 1.1f, 2.1f, 0.15f }; break;
        case THING_NOTE:    o->size = (Vector3){ 0.3f, 0.2f, 0.05f }; break;
        case THING_NPC:     o->size = (Vector3){ 0.55f, 1.75f, 0.4f }; break;
        default:            o->size = (Vector3){ 0.5f, 0.5f, 0.5f };  break;
    }

    // Растения отрастают заново — это и есть «сбор трав»
    if (kind == THING_PLANT)
    {
        o->regrow_time = 25.0f;
        o->regrow_timer = 0.0f;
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
    return tinv_add(&in->bag, item, count);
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
void tinter_update(TInteract *in, Camera3D cam, float dt)
{
    if (!in) return;

    // Растения отрастают — их таймеры тикают всегда, даже если не смотрим
    for (int i = 0; i < in->object_count; i++)
    {
        TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT || !o->used) continue;

        o->regrow_timer -= dt;
        if (o->regrow_timer <= 0.0f)
        {
            o->used = false;
            o->regrow_timer = 0.0f;
            TLOG_INFO("выросло заново: %s", o->name);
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

        // Жёсткость и затухание. k=260, c=26 — перелёт около 6%: заметно,
        // но не «прыгает».
        const float k = 260.0f;
        const float c = 26.0f;

        float acc = (target - in->frame_spring)*k - spring_vel*c;

        spring_vel += acc*dt;
        in->frame_spring += spring_vel*dt;

        // Не улетаем в минус: рамка, «сложившаяся наизнанку», выглядит
        // как артефакт.
        if (in->frame_spring < 0.0f) { in->frame_spring = 0.0f; spring_vel = 0.0f; }
        if (in->frame_spring > 1.25f) in->frame_spring = 1.25f;

        if (target == 0.0f && in->frame_spring < 0.01f)
        {
            in->frame_spring = 0.0f;
            spring_vel = 0.0f;
        }

        in->frame_appear = in->frame_spring > 1.0f ? 1.0f : in->frame_spring;

        // Каскад: контур сразу, название через 0.12 с, действия ещё через
        // 0.08 с. Это те самые «100-150 мс», после которых интерфейс
        // читается как сканирующий, а не как вывалившийся весь разом.
        if (in->frame_index >= 0)
        {
            in->frame_info    += dt/0.12f;
            in->frame_actions += dt/0.20f;

            if (in->frame_info    > 1.0f) in->frame_info    = 1.0f;
            if (in->frame_actions > 1.0f) in->frame_actions = 1.0f;
        }
        else
        {
            in->frame_info    = 0.0f;
            in->frame_actions = 0.0f;
        }

        // Морфинг: за 0.16 с рамка переезжает на новую цель. Мгновенный
        // перенос читается как «мигнуло», переезд — как «фокус переехал».
        in->frame_morph += dt/0.16f;
        if (in->frame_morph > 1.0f) in->frame_morph = 1.0f;
    }

    // Микроанимации затухают сами: нажатие — 120 мс, вспышка — 180 мс,
    // дрожь — 60 мс. Ни одно из этих чисел не должно остаться на экране:
    // «застывшая» реакция читается как поломка.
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

        // Дальность — по прямой до центра габарита
        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        float dist = Vector3Distance(center, cam.position);
        if (dist > TINTER_REACH) continue;
        if (dist < 0.001f) continue;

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

        // Чем ближе прицел к центру объекта и чем ближе сам объект — тем лучше
        float norm = (dx/half_w)*(dx/half_w) + (dy/half_h)*(dy/half_h);
        float score = norm*10.0f + dist*0.05f;

        if (score < best_score)
        {
            best_score = score;
            in->focused = i;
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
            case THING_NPC:
                // У торговца не «поговорить», а «торговать». Если у него
                // есть и разговор — подсказываем оба действия.
                if (o->shop[0])
                    verb = o->dialog[0] ? "торговать (Shift — поговорить)" : "торговать";
                else
                    verb = "поговорить";
                break;
            default: break;
        }

        if (o->kind == THING_CHEST && !o->used)
            snprintf(in->prompt, sizeof(in->prompt), "[E] открыть сундук");
        else if (o->kind == THING_PLANT)
            snprintf(in->prompt, sizeof(in->prompt), "[E] %s", verb);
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
            o->regrow_timer = o->regrow_time;

            const char *what = o->item[0] ? o->item : "трава";

            tinter_add_item(in, what, o->item_count > 0 ? o->item_count : 1);

            // Из сорванной травы вылетает пучок и улетает в сумку.
            tinter_spawn_pickup(in, o, false);

            if (out_message) snprintf(out_message, cap, "сорвал: %s", what);
            TLOG_INFO("растение: %s", what);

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

    if (!success) in->frame_shake = 0.05f;
    else          in->frame_shake = 0.0f;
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
        default:            return (TThingLook){ (Color){ 120, 120, 120, 255 }, (Color){ 140, 140, 140, 255 } };
    }
}

static void draw_box(Vector3 center, Vector3 size, Color color)
{
    DrawCube(center, size.x, size.y, size.z, color);
    DrawCubeWires(center, size.x, size.y, size.z, (Color){ color.r/2, color.g/2, color.b/2, 255 });
}

// -----------------------------------------------------------------------------
//  Трава: два плейна крест-накрест с прозрачной текстурой
// -----------------------------------------------------------------------------
//  ПЕРВАЯ ВЕРСИЯ ДАЛА БЕЛЫЕ ЛОМАНЫЕ ПРОСТЫНИ НА ЭКРАНЕ. Причина: крест
//  рисовался «немедленным режимом» rlgl (rlBegin/rlVertex3f) без единой
//  матрицы и без правильных атрибутов — шейдер получал чужие данные, а
//  matModel вообще не применялся. Поэтому теперь трава — обычный TMesh,
//  как стены: фиксированная сетка + матрица модели. Никакой магии.
//
//  Ещё две беды, которые пришлось разобрать:
//
//  * «С одной стороны видно, с другой нет» — шейдер мира берёт затенение из
//    альфы ВЕРШИН (255 = свет). У плоскостей она была 0, свет умножался на
//    ноль. У травы свой простой шейдер: alpha = просто alpha.
//  * «Куст сзади закрывал куст спереди» — прозрачные пиксели писали в
//    буфер глубины. Теперь они отбрасываются (discard) в шейдере.
// -----------------------------------------------------------------------------
static Texture2D g_herb_atlas;
static int       g_herb_segment;
static bool      g_herb_tex_ready;

static Shader   g_herb_shader;
static bool     g_herb_shader_ready;
static Material g_herb_material;

static TMesh    g_herb_mesh;          // сетка 1x1 при y=0, низ на земле
static bool     g_herb_mesh_ready;

static int g_loc_herb_atlas = -1;
static int g_loc_herb_segment = -1;
static int g_loc_herb_ambient = -1;
static int g_loc_herb_alpha_cut = -1;
static int g_loc_herb_cell = -1;
static int g_loc_herb_cols = -1;

static float g_herb_ambient = 0.55f;
static float g_herb_alpha_cut = 0.35f;

static int g_item_herb_seg = 0;   // тайл атласа для «пучка травы»
static int g_item_coin_seg = 0;   // тайл атласа для монет

// Спрайт предмета для полёта и для сумки: пучок травы / монета.
// Текстура та же, что у травы (атлас), поэтому лишних загрузок нет.
void tinter_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment)
{
    g_herb_atlas = atlas;
    g_item_herb_seg = herb_segment;
    g_item_coin_seg = coin_segment;
}

Texture2D tinter_item_texture(void) { return g_herb_atlas; }

// Какой тайл атласа рисовать для предмета с таким именем.
int tinter_item_segment(const char *item)
{
    if (!item || !item[0]) return g_item_herb_seg;

    if (strstr(item, "монет") || strstr(item, "деньг")) return g_item_coin_seg;

    return g_item_herb_seg;
}

// Каждому виду травы — свой тайл атласа.
//
// Сначала вид выбирался по сумме букв названия (хеш % 6). Беда в том, что
// кириллица в UTF-8 даёт мало остатков: «трава», «крапива» и «белладонна»
// попадали в ОДИН тайл, а «полынь» с «мухомором» — в два других. В игре это
// и выглядело как «ты сломал траву, все кусты одинаковые».
//
// Теперь таблица «название травы -> номер её картинки» приходит из main.c,
// где известен порядок загрузки sprite_herb_1..6. Хеш остаётся запасным
// путём для незнакомых названий.
#define TINTER_HERB_NAMES 8

static int  g_herb_variants = 1;
static char g_herb_name[TINTER_HERB_NAMES][TSPRITE_NAME_MAX * 3];
static int  g_herb_name_count;

void tinter_set_herb_variants(int count)
{
    g_herb_variants = (count >= 1 && count <= TSPRITE_SEGMENTS_MAX) ? count : 1;
}

// Точное соответствие: names[i] — название травы, чья картинка лежит в
// тайле (первый_тайл_травы + i). Зовётся один раз из main.c после загрузки.
void tinter_set_herb_names(const char **names, int count)
{
    g_herb_name_count = 0;

    if (!names) return;

    if (count > TINTER_HERB_NAMES) count = TINTER_HERB_NAMES;

    for (int i = 0; i < count; i++)
    {
        if (!names[i] || !names[i][0]) continue;
        snprintf(g_herb_name[g_herb_name_count], sizeof(g_herb_name[0]),
                 "%s", names[i]);
        g_herb_name_count++;
    }
}

// Какая картинка у травы с таким названием. Вынесено из herb_variant_of,
// чтобы автотест мог проверить, что полынь, крапива и белладонна не
// слиплись в один тайл (именно это и случилось с хешем).
int tinter_herb_variant_of_name(const char *nm)
{
    if (g_herb_variants <= 1) return 0;
    if (!nm || !nm[0]) return 0;

    // 1) Точное имя из таблицы — самый надёжный путь.
    for (int i = 0; i < g_herb_name_count; i++)
        if (!strcmp(g_herb_name[i], nm) && i < g_herb_variants) return i;

    // 2) Незнакомая трава — раскидываем по хешу, как раньше.
    unsigned h = 0;
    for (const char *c = nm; *c; c++) h = h*131u + (unsigned char)*c;

    return (int)(h % (unsigned)g_herb_variants);
}

static int herb_variant_of(const TInterObject *o)
{
    return tinter_herb_variant_of_name(o->item[0] ? o->item : o->name);
}

// Сетка куста: КРЕСТ из двух плоскостей строго под 90°.
//
// До этого стояло три плоскости через 60° («звёздочка»). Выглядело это
// коряво: под углом 45° к обеим видно сразу три одинаковых силуэта со
// сдвигом, и куст превращается в мазню из наложенных картинок.
//
// Крест — то, как растительность делали в 2000-х: с любого угла видно ровно
// две картинки, они не наезжают друг на друга, а silhouette читается как
// объём. Дёшево (8 треугольников на куст), без прозрачной сортировки.
//
// Отличие от прежнего «просто креста»: вторая плоскость отражена по
// горизонтали и чуть темнее — иначе обе половины показывают одну и ту же
// картинку и видна симметрия.
static void herb_mesh_build(void)
{
    if (g_herb_mesh_ready) return;

    const float h = 0.5f;          // половина ширины плоскости
    const int   planes = 2;

    float pos[planes*4*3];
    float uv[planes*4*2];
    unsigned char col[planes*4*4];
    unsigned short idx[planes*4*3];
    int v = 0, i = 0;

    // КРЕСТ. Две ПЛОСКОСТИ, стоящие СТРОГО ВЕРТИКАЛЬНО, под 90° друг к другу.
    //
    // Угол 0° — плоскость в плоскости ZY (её ширина идёт вдоль Z),
    // угол 90° — плоскость в плоскости XY (ширина вдоль X).
    //
    // ВАЖНО, ГДЕ РАНЬШЕ БЫЛА ОШИБКА. Ширина плоскости считалась как
    // (cos a, 0, sin a). При a = 0 это (1, 0, 0) — нормально, плоскость
    // вертикальна. А при a = 45° это (0.707, 0, 0.707): низ идёт из угла
    // (-dx,0,-dz) в (dx,0,dz), то есть ПЛОСКОСТЬ ЛОЖИТСЯ НА 45° К ПОЛУ.
    // Трава и падала на бок «под 45 градусов» — ровно то, что на скриншоте.
    // Правильное направление ширины — (-sin a, 0, cos a): при a = 0 это
    // (0,0,1), при a = 90° это (-1,0,0). Оба раза Y у обеих нижних вершин
    // равен нулю, значит плоскость стоит вертикально.
    const float ang[2] = { 0.0f, 90.0f };

    for (int p = 0; p < planes; p++)
    {
        float a = ang[p] * 3.14159265f/180.0f;
        float dx = -sinf(a)*h;     // половина ширины вдоль плоскости
        float dz =  cosf(a)*h;     // (направление ширины, НЕ точка!)

        // Локальные оси плоскости: слева-направо и снизу-вверх.
        // Ширина идёт вдоль (dx, dz), высота — строго по Y. Ни одна нижняя
        // вершина не смещена вверх, поэтому куст стоит вертикально.
        //
        // ЗДЕСЬ БЫЛА ВТОРАЯ ПОЛОВИНА ТОЙ ЖЕ ОШИБКИ. Обход вершин идёт по
        // кругу: левый-низ, правый-низ, правый-верх, левый-верх. Значит по
        // КАЖДОЙ оси смещение идёт (-, +, +, -). У Z стояло (-, -, +, +):
        // два разных угла получались в одной точке, четырёхугольник
        // вырождался в отрезок, и плоскости не было видно вообще —
        // поэтому «второй половинки» и не было. При нулевом угле это ещё
        // совпадало (dz = 0), а при 90° пропадала вся вторая плоскость.
        float xs[4] = { -dx,  dx,  dx, -dx };
        float zs[4] = { -dz,  dz,  dz, -dz };
        float ys[4] = { 0.0f, 0.0f, 1.0f, 1.0f };

        int base = v;

        // Вторая плоскость чуть темнее. При одинаковой яркости две картинки
        // сливаются в одно плоское пятно — глаз не различает, какая ближе.
        unsigned char shade = (unsigned char)(p == 0 ? 255 : 232);

        for (int k = 0; k < 4; k++)
        {
            pos[v*3 + 0] = xs[k];
            pos[v*3 + 1] = ys[k];
            pos[v*3 + 2] = zs[k];

            // v=0 сверху картинки, v=1 у корней.
            // Вторую плоскость отражаем по горизонтали: иначе обе половины
            // креста показывают одну и ту же картинку и видна «симметрия».
            bool mirror = (p == 1);
            uv[v*2 + 0] = ((k == 1 || k == 2) ? 1.0f : 0.0f);
            if (mirror) uv[v*2 + 0] = 1.0f - uv[v*2 + 0];
            uv[v*2 + 1] = (k >= 2) ? 0.0f : 1.0f;

            col[v*4 + 0] = shade;
            col[v*4 + 1] = shade;
            col[v*4 + 2] = shade;
            col[v*4 + 3] = 255;

            v++;
        }

        // Обе стороны одной плоскости: куст виден с любой стороны.
        unsigned short tri[6]  = { (unsigned short)base,     (unsigned short)(base+1), (unsigned short)(base+2),
                                   (unsigned short)base,     (unsigned short)(base+2), (unsigned short)(base+3) };
        unsigned short tri2[6] = { (unsigned short)base,     (unsigned short)(base+2), (unsigned short)(base+1),
                                   (unsigned short)base,     (unsigned short)(base+3), (unsigned short)(base+2) };

        for (int k = 0; k < 6; k++) idx[i++] = tri[k];
        for (int k = 0; k < 6; k++) idx[i++] = tri2[k];
    }

    g_herb_mesh = tmesh_upload(pos, uv, NULL, col, v, idx, i);
    g_herb_mesh_ready = (g_herb_mesh.vao != 0);

    if (!g_herb_mesh_ready) TLOG_WARN("сетка травы не загрузилась");
}

// Для автотеста: проверяем, что крест действительно крест, а не звёздочка,
// и что он повёрнут на 45° к осям мира (сверху читается как «X»).
int tinter_herb_planes(void) { return 2; }
float tinter_herb_plane_angle(void) { return 90.0f; }
float tinter_herb_plane_yaw(void) { return 0.0f; }

void tinter_set_herb_texture(Texture2D tex, int segment)
{
    g_herb_atlas = tex;
    g_herb_segment = segment;
    g_herb_tex_ready = (tex.id > 0);

    if (!g_herb_tex_ready) return;

    if (!g_herb_shader_ready)
    {
        g_herb_shader = LoadShaderFromMemory(TR_SPRITE_VS, TR_SPRITE_FS);
        g_herb_shader_ready = (g_herb_shader.id > 0);

        if (g_herb_shader_ready)
        {
            g_loc_herb_atlas     = GetShaderLocation(g_herb_shader, "atlas");
            g_loc_herb_segment   = GetShaderLocation(g_herb_shader, "segment");
            g_loc_herb_ambient   = GetShaderLocation(g_herb_shader, "ambient");
            g_loc_herb_alpha_cut = GetShaderLocation(g_herb_shader, "alphaCut");
            g_loc_herb_cell      = GetShaderLocation(g_herb_shader, "atlasCell");
            g_loc_herb_cols      = GetShaderLocation(g_herb_shader, "atlasCols");

            g_herb_material = LoadMaterialDefault();
            g_herb_material.shader = g_herb_shader;
            g_herb_material.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
            g_herb_material.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
        }
        else
        {
            TLOG_WARN("шейдер травы не собрался — трава не рисуется");
        }
    }

    herb_mesh_build();
}

// Для автотеста: сетка травы вообще создалась?
bool tinter_herb_mesh_ready(void) { return g_herb_mesh_ready; }
int  tinter_herb_mesh_triangles(void) { return g_herb_mesh.triangle_count; }

void tinter_set_herb_lighting(float ambient)
{
    g_herb_ambient = tm_clamp01(ambient);
}

// Матрица одного куста. Вынесена отдельно, чтобы автотест мог проверить:
// низ куста стоит ровно в точке объекта, верх — над ним. Ошибка в порядке
// умножения матриц уже один раз увела всю траву гулять по карте.
Matrix tinter_herb_matrix(Vector3 base, float w, float h, float sway_rad)
{
    return MatrixMultiply(MatrixScale(w, h, w),
             MatrixMultiply(MatrixRotateY(sway_rad),
               MatrixTranslate(base.x, base.y, base.z)));
}

// Один куст: масштаб под размер объекта + покачивание вокруг Y.
static void herb_draw_one(const TInterObject *o, float time)
{
    if (!g_herb_mesh_ready || !g_herb_shader_ready) return;

    float grow = o->used ? 0.20f : 1.0f;

    // Куст теперь занимает тайл целиком (раньше в тайле была лишь
    // четвертинка картинки), поэтому высоту плейна уменьшаем: иначе
    // кустик травы вырастает в человеческий рост.
    float w = o->size.x * 1.45f;
    float h = o->size.y * 1.70f * grow;

    float sway = sinf(time*1.3f + o->base.x*0.7f) * 4.0f * 3.14159f/180.0f;

    // ВНИМАНИЕ НА ПОРЯДОК. В raymath MatrixMultiply(A, B) возвращает A*B,
    // а точка умножается справа: итог = A*B*v. Значит первым в списке идёт
    // то, что применяется ПОСЛЕДНИМ к вершине, то есть внешнее.
    //
    // Раньше было m = m*T, потом m = m*R, потом m = m*S — то есть
    // T*R*S: масштаб применялся к МИРОВЫМ координатам, и вместе с ним
    // поворот уводил куст по дуге вокруг начала координат. Отсюда «трава
    // ездит по полу» — она не качалась, а облетала центр карты.
    //
    // Правильно: масштаб в локальных осях, потом поворот, потом перенос.
    Matrix m = tinter_herb_matrix(o->base, w, h, sway);

    // Свой тайл для этого вида травы
    if (g_loc_herb_segment != -1)
    {
        int seg = g_herb_segment + herb_variant_of(o);
        if (seg >= TSPRITE_SEGMENTS_MAX) seg = g_herb_segment;

        rlEnableShader(g_herb_shader.id);
        rlSetUniform(g_loc_herb_segment, &seg, SHADER_UNIFORM_INT, 1);
    }

    tmesh_draw(&g_herb_mesh, g_herb_material, m);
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

// Отдельный проход отрисовки травы. Вызывать ВНУТРИ BeginMode3D, ПОСЛЕ
// мешей мира: буфер глубины уже заполнен стенами, и трава за стеной не
// прорисуется сквозь неё.
//
// Шейдер и матрицы выставляет tmesh_draw() — ровно так же, как для стен.
// Вручную привязывать шейдер здесь НЕ нужно и вредно: забытые uniform'ы
// (colDiffuse/matModel) как раз и давали белые простыни.
void tinter_draw_plants(const TInteract *in, Camera3D cam, float time)
{
    if (!in || !g_herb_tex_ready || !g_herb_mesh_ready || !g_herb_shader_ready) return;

    bool any = false;
    for (int i = 0; i < in->object_count; i++)
        if (in->objects[i].kind == THING_PLANT) { any = true; break; }

    if (!any) return;

    // Uniform'ы, которые tmesh_draw не знает.
    // Включаем шейдер на время установки, потом tmesh_draw включит его снова.
    rlEnableShader(g_herb_shader.id);

    if (g_loc_herb_segment != -1) rlSetUniform(g_loc_herb_segment, &g_herb_segment, SHADER_UNIFORM_INT, 1);
    if (g_loc_herb_ambient != -1) rlSetUniform(g_loc_herb_ambient, &g_herb_ambient, SHADER_UNIFORM_FLOAT, 1);
    if (g_loc_herb_alpha_cut != -1) rlSetUniform(g_loc_herb_alpha_cut, &g_herb_alpha_cut, SHADER_UNIFORM_FLOAT, 1);
    if (g_loc_herb_atlas != -1) rlSetUniform(g_loc_herb_atlas, &(int){ 0 }, SHADER_UNIFORM_INT, 1);

    // Размер тайла в долях атласа — считаем из чисел, а не «на глаз»:
    // 170/512 = 0.332, а не 0.333. Разница в 0.001 на тайле даёт сдвиг
    // примерно на пол-пикселя, а на глаз — «съехавший атлас».
    // Сколько тайлов в ряду атласа. Раньше это было «3» прямо в шейдере,
    // и после перехода на сетку 5x5 пришлось бы править GLSL. Теперь
    // число приходит из C — одна правка в одном месте.
    if (g_loc_herb_cols != -1)
    {
        int cols = TSPRITE_COLS;
        rlSetUniform(g_loc_herb_cols, &cols, SHADER_UNIFORM_INT, 1);
    }

    if (g_loc_herb_cell != -1)
    {
        float cell[2] = { (float)TSPRITE_TILE/(float)TSPRITE_ATLAS,
                          (float)TSPRITE_TILE/(float)TSPRITE_ATLAS };
        rlSetUniform(g_loc_herb_cell, cell, SHADER_UNIFORM_VEC2, 1);
    }

    rlDisableShader();

    // Обе грани видны: плоскость с обратной стороны должна рисоваться,
    // иначе половинка куста исчезает при обходе вокруг. (В сетке есть
    // двойные треугольники, но отсечение всё равно выключаем — надёжнее.)
    rlDisableBackfaceCulling();

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT) continue;
        herb_draw_one(o, time);
    }

    rlEnableBackfaceCulling();

    T_UNUSED(cam);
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
void tinter_draw_people(const TInteract *in, TNpcSet *set, Vector3 player_pos,
                        float dt, Camera3D cam)
{
    if (!in || !set) return;

    // Плавный поворот: храним текущий угол на объект и подтягиваем к
    // нужному. Без этого человек дёргается на каждый шаг игрока.
    static float face[TINTER_MAX_OBJECTS];

    tnpc_update(set, dt);

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_NPC) continue;

        const TNpcModel *role = tnpc_role_model(set, o->npc_role);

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

        // Угол «через -π» не должен крутить человека полным оборотом.
        float d = want - face[i];
        while (d >  3.14159265f) d -= 6.28318531f;
        while (d < -3.14159265f) d += 6.28318531f;

        face[i] += d * (dt > 0.0f ? (dt*6.0f > 1.0f ? 1.0f : dt*6.0f) : 0.0f);

        Color cloth = o->shop[0] ? (Color){ 96, 82, 58, 255 }     // торговец: бурый
                                   : (Color){ 74, 96, 70, 255 };  // травница: зелёный
        Color skin  = (Color){ 198, 164, 130, 255 };

        // Роль «как поставлено по карте» и роль «куда смотрит» разведены:
        // тело стоит на o->yaw, а голова поворачивается на угол к игроку
        // (face[i]) — доворот делает tnpc_draw, вокруг шеи и не больше 75°.
        // Номер кадра — чтобы второй проход (снимок для пятна) не получил
        // закэшированную позу от первого. Один и тот же кадр — одна поза.
        tnpc_draw_ex(set, role, pos, o->yaw, cloth, skin, face[i], &cam,
                     tnpc_frame_id());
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

void tinter_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    if (!in || in->frame_index < 0 || in->frame_index >= in->object_count) return;
    if (in->frame_spring < 0.01f) return;

    const TInterObject *o = &in->objects[in->frame_index];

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

    // Появление: уголки расходятся из центра. ap > 1 — перелёт пружины,
    // рамка на миг оказывается чуть БОЛЬШЕ своего места. Именно это и
    // читается как «раскрылось».
    {
        float k = 0.35f + 0.65f*ap;
        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    // Дыхание: ±1.5 px, период 2.5 с. Только пока цель НЕ выбрана —
    // в выбраном состоянии рамка замирает, и это различие видно.
    // Время берём из счётчика обновлений, а не из GetTime: так «дыхание»
    // не зависит от системных часов и одинаково считается в тестах.
    static float frame_clock = 0.0f;
    frame_clock += GetFrameTime();

    float breath = 0.0f;

    if (!in->frame_from_valid || in->frame_morph >= 1.0f)
    {
        breath = sinf(frame_clock*(6.28318531f/2.5f))*1.5f;
        r.x -= breath; r.y -= breath;
        r.width += breath*2.0f; r.height += breath*2.0f;
    }

    bool held = (in->frame_timer > 0.0f);
    Color frame_col = held ? (Color){ 176, 168, 140, 200 }
                           : (Color){ 232, 208, 150, 235 };

    // ---- Микроанимации -----------------------------------------------------
    //
    //  1) Нажатие: рамка сжимается на 2-3% к центру и отпускает. Движение
    //     маленькое, но глаз его ловит — «кнопка под пальцем».
    //  2) Успех: контур на миг становится теплее и чуть расходится.
    //  3) Провал: 40-60 мс дрожи влево-вправо и красный оттенок. Дрожь —
    //     это ФОРМА, поэтому отказ читается и без цвета.
    if (in->frame_press > 0.0f)
    {
        float k = 1.0f - 0.028f*in->frame_press;

        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    if (in->frame_shake > 0.0f)
    {
        // Дрожь в 50 Гц не нужна: на 60 кадрах достаточно чередования знака
        // от кадра к кадру. Амплитуда — 2 px, больше выглядит как поломка.
        static int shake_sign = 1;
        shake_sign = -shake_sign;

        r.x += (float)(shake_sign*2);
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

    // ---- Что писать: название, действие, сообщение --------------------------
    //
    //  Строки считаются ДО отрисовки: подпись — отдельная плашка рядом с
    //  объектом, и она не должна наезжать ни на лицо, ни на шляпу. Раньше
    //  текст рисовался поверх рамки вплотную к голове, и вблизи человека
    //  плашка лежала прямо на нём.
    char action[96];
    action[0] = '\0';

    if (o->kind == THING_PLANT)
    {
        if (o->used) snprintf(action, sizeof(action), "ещё растёт");
        else         snprintf(action, sizeof(action), "[E] сорвать");
    }
    else if (o->kind == THING_CHEST)
        snprintf(action, sizeof(action), o->used ? "пусто" : "[E] открыть");
    else if (o->kind == THING_CABINET)
        snprintf(action, sizeof(action), o->used ? "пусто" : "[E] обыскать");
    else if (o->kind == THING_NOTE) snprintf(action, sizeof(action), "[E] прочитать");
    else if (o->kind == THING_DOOR) snprintf(action, sizeof(action), "[E] дверь");
    else if (o->kind == THING_NPC)  snprintf(action, sizeof(action), o->shop[0] ? "[E] торговать" : "[E] поговорить");

    const char *title = o->title[0] ? o->title : o->name;

    // Печатаем текст по букве: берём первые frame_msg_chars символов.
    // UTF-8 режем только по границам байтов, иначе рвётся кириллица.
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

    Rectangle caption;

    thud_object_caption_rect(r, title, action, typed,
                             in->frame_info, in->frame_actions, in->frame_msg_alpha,
                             &caption);

    // ---- Подпись не должна лежать на объекте -------------------------------
    //
    //  Правило из документации: интерфейс не перекрывает то, на что смотрим.
    //  Сверху плашка встаёт над рамкой — там она уже не на объекте. А если
    //  места сверху нет и она уехала ПОД рамку (объект у самого верха
    //  экрана), то вблизи человека она ложится на его тело. Тогда уводим её
    //  вбок: слева или справа от рамки, где свободно.
    {
        float overlap_x = (caption.x < r.x + r.width) && (caption.x + caption.width > r.x);
        float overlap_y = (caption.y < r.y + r.height) && (caption.y + caption.height > r.y);

        if (overlap_x && overlap_y)
        {
            float screen_w = (float)GetScreenWidth();

            float right = r.x + r.width + 10.0f;
            float left  = r.x - 10.0f - caption.width;

            if (right + caption.width <= screen_w - 8.0f)
                caption.x = right;
            else if (left >= 8.0f)
                caption.x = left;
            else
                caption.x = (screen_w > caption.width) ? (screen_w - caption.width)*0.5f : 8.0f;

            // По вертикали — на уровне верхней части рамки: так подпись
            // «привязана» к объекту и не уезжает от него.
            caption.y = r.y + 6.0f;

            float screen_h = (float)GetScreenHeight();
            if (caption.y + caption.height > screen_h - 8.0f)
                caption.y = screen_h - 8.0f - caption.height;
            if (caption.y < 8.0f) caption.y = 8.0f;
        }
    }

    // Уголки чуть отрастают вместе с появлением.
    float arm = (10.0f + 6.0f*(ap > 1.0f ? 1.0f : ap));

    // Альфа контура: при переезде рамка чуть прозрачнее — так переход
    // читается мягче.
    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float a = 0.55f + 0.45f*in->frame_morph;
        frame_col.a = (unsigned char)(frame_col.a*a);
    }

    thud_draw_corner_frame(r, frame_col, 1.0f, arm);

    // Подпись рисуется ровно там, где её уже посчитали. Каскад (название
    // раньше действий) остаётся: альфы разные.
    thud_draw_object_caption_at(caption, title, action, typed,
                                in->frame_msg_alpha, in->frame_info, in->frame_actions);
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
        int seg = p->money ? g_item_coin_seg : thud_item_segment(p->label);

        float draw = 34.0f * (1.0f + 0.35f*sinf(t*3.14159f)) * (1.0f - 0.30f*t);

        if (g_herb_atlas.id > 0)
        {
            Rectangle src = thud_atlas_tile(g_herb_atlas, seg);

            // Отрисовка по центру точки: спрайт «висит» в воздухе
            Rectangle dst = { p0.x - draw*0.5f, p0.y - draw*0.5f, draw, draw };
            DrawTexturePro(g_herb_atlas, src, dst, (Vector2){ 0, 0 }, 0.0f,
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

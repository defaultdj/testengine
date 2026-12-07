// =============================================================================
//  t_interact.c — объекты взаимодействия: поиск в прицеле, действие по E
// =============================================================================
#include "t_interact.h"
#include "t_math.h"
#include "t_log.h"
#include "t_hud.h"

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

    // Что напишем на 2D-рамке. Для растения — название травы («Полынь»),
    // для остального — название предмета, как в старых играх.
    if (kind == THING_PLANT && item && item[0])
        snprintf(o->title, sizeof(o->title), "%s", tinter_title_case(item));
    else if (kind == THING_PLANT)
        snprintf(o->title, sizeof(o->title), "Трава");
    else if (item && item[0]) snprintf(o->title, sizeof(o->title), "%s", tinter_title_case(item));
    else
    {
        char nm[48];
        snprintf(nm, sizeof(nm), "%s", o->name);
        snprintf(o->title, sizeof(o->title), "%s", nm);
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

    if (in->frame_msg_alpha > 0.0f)
    {
        in->frame_msg_alpha -= dt*0.55f;      // гаснет примерно за 2 секунды
        if (in->frame_msg_alpha < 0.0f) in->frame_msg_alpha = 0.0f;
    }

    in->focused = -1;
    in->prompt[0] = '\0';

    Vector3 eye = cam.position;
    Vector3 dir = Vector3Normalize(Vector3Subtract(cam.target, cam.position));

    // Счёт «насколько хорош кандидат»: меньше — лучше.
    float best_score = 1e9f;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];

        // Смотрим в центр объекта, но чуть выше — на «крышку» сундука
        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        Vector3 to = Vector3Subtract(center, eye);
        float dist = Vector3Length(to);
        if (dist > TINTER_REACH) continue;
        if (dist < 0.001f) continue;

        //  Угол считаем ОТДЕЛЬНО по горизонтали и по вертикали.
        //  Почему не одним углом к центру: сундук стоит НА ПОЛУ и лежит ниже
        //  уровня глаз. Если смотреть прямо, до него ~48°, и он никогда бы
        //  не попадал в узкий конус. При этом по горизонтали он ровно перед
        //  игроком. Поэтому слева-справа требуем точности, а вверх-вниз
        //  разрешаем смотреть заметно выше и ниже.
        float flat_len = sqrtf(to.x*to.x + to.z*to.z);
        float yaw_angle;

        if (flat_len < 0.20f)
        {
            // Стоим почти вплотную (или объект прямо под ногами)
            yaw_angle = 0.0f;
        }
        else
        {
            float dir_len = sqrtf(dir.x*dir.x + dir.z*dir.z);
            if (dir_len < 0.01f) continue;   // смотрим строго в пол/потолок

            float ndx = to.x/flat_len, ndz = to.z/flat_len;
            float ddx = dir.x/dir_len, ddz = dir.z/dir_len;
            float flat_dot = tm_clampf(ndx*ddx + ndz*ddz, -1.0f, 1.0f);

            if (flat_dot < cosf(TINTER_MAX_ANGLE)) continue;
            yaw_angle = acosf(flat_dot);
        }

        // Вертикаль: насколько взгляд отклонён от направления на объект
        float pitch_to  = asinf(tm_clampf(to.y/dist, -1.0f, 1.0f));
        float pitch_eye = asinf(tm_clampf(dir.y, -1.0f, 1.0f));
        float pitch_diff = fabsf(pitch_to - pitch_eye);

        if (pitch_diff > TINTER_MAX_PITCH) continue;

        // Чем ближе и чем точнее по горизонтали — тем лучше кандидат
        float score = yaw_angle + pitch_diff*0.20f + dist*0.03f;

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
                // У торговца не «поговорить», а «торговать»
                verb = o->shop[0] ? "торговать" : "поговорить";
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
bool tinter_use(TInteract *in, char *out_message, int cap)
{
    if (out_message && cap > 0) out_message[0] = '\0';
    if (!in || in->focused < 0) return false;

    // Действие случилось — рамка должна остаться на объекте, даже если он
    // сразу «изменился» (трава сорвана). Иначе подпись некуда вешать.
    in->frame_index = in->focused;
    in->frame_timer = 1.8f;

    TInterObject *o = &in->objects[in->focused];

    in->action_count++;
    in->last_action = in->focused;

    switch (o->kind)
    {
        case THING_CHEST:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "сундук пуст");
                o->used = true;
                return true;
            }

            o->used = true;

            if (o->item[0] && o->item_count > 0)
            {
                // Деньги не занимают слот — они лежат отдельным счётчиком.
                if (same_word(o->item, "монеты")) tinv_add_money(&in->bag, o->item_count);
                else tinter_add_item(in, o->item, o->item_count);

                if (out_message) snprintf(out_message, cap, "взял: %s ×%d", o->item, o->item_count);
            }
            else
            {
                if (out_message) snprintf(out_message, cap, "сундук пуст");
            }

            TLOG_INFO("сундук открыт в (%.1f %.1f %.1f): %s ×%d",
                      o->position.x, o->position.y, o->position.z,
                      o->item[0] ? o->item : "ничего", o->item_count);
            return true;
        }

        case THING_CABINET:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "в шкафу больше ничего нет");
                return true;
            }

            o->used = true;

            if (o->item[0] && o->item_count > 0)
            {
                // Деньги не занимают слот — они лежат отдельным счётчиком.
                if (same_word(o->item, "монеты")) tinv_add_money(&in->bag, o->item_count);
                else tinter_add_item(in, o->item, o->item_count);

                if (out_message) snprintf(out_message, cap, "взял: %s ×%d", o->item, o->item_count);
            }
            else if (out_message) snprintf(out_message, cap, "пусто");

            return true;
        }

        case THING_PLANT:
        {
            if (o->used)
            {
                if (out_message) snprintf(out_message, cap, "ещё не выросло");
                return true;
            }

            o->used = true;
            o->regrow_timer = o->regrow_time;

            const char *what = o->item[0] ? o->item : "трава";

            tinter_add_item(in, what, o->item_count > 0 ? o->item_count : 1);

            if (out_message) snprintf(out_message, cap, "сорвал: %s", what);
            TLOG_INFO("растение: %s", what);

            TLOG_INFO("растение сорвано в (%.1f %.1f %.1f), вырастет снова",
                      o->position.x, o->position.y, o->position.z);
            return true;
        }

        case THING_DOOR:
        {
            o->used = !o->used;
            if (out_message) snprintf(out_message, cap, o->used ? "дверь открыта" : "дверь закрыта");
            return true;
        }

        case THING_NOTE:
        {
            if (out_message) snprintf(out_message, cap, "%s", o->text[0] ? o->text : "...");
            return true;
        }

        case THING_NPC:
        {
            // Саму беседу ведёт main.c: здесь только сообщаем «это человек»,
            // чтобы наружу пошёл его разговор (o->dialog).
            if (out_message) snprintf(out_message, cap, "%s", o->name);
            return true;
        }

        default:
            break;
    }

    return false;
}

// Запомнить, что написать под рамкой после действия.
void tinter_set_frame_message(TInteract *in, const char *text)
{
    if (!in) return;

    snprintf(in->frame_message, sizeof(in->frame_message), "%s", text ? text : "");
    in->frame_msg_alpha = (in->frame_message[0]) ? 1.0f : 0.0f;
    if (in->frame_message[0]) in->frame_timer = 2.2f;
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

void tinter_draw(const TInteract *in, Vector3 player_pos)
{
    if (!in) return;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        TThingLook look = look_for(o->kind, o->used);

        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        // Объект в прицеле — обводим ярко, чтобы было видно, что с ним
        // можно что-то сделать. Это дешёвая замена настоящей подсветки.
        bool focused = (i == in->focused);

        // Человек — это не ящик. Собираем фигурку из трёх частей: ноги,
        // туловище, голова. Пока без моделей, но уже узнаваемо.
        if (o->kind == THING_NPC)
        {
            Color cloth = look.body;
            Color skin  = (Color){ 196, 162, 128, 255 };

            Vector3 feet = o->position;
            feet.y += 0.45f;
            draw_box(feet, (Vector3){ 0.34f, 0.90f, 0.28f }, (Color){ cloth.r*7/10, cloth.g*7/10, cloth.b*7/10, 255 });

            Vector3 torso = o->position;
            torso.y += 1.22f;
            draw_box(torso, (Vector3){ 0.46f, 0.62f, 0.30f }, cloth);

            Vector3 head = o->position;
            head.y += 1.66f;
            draw_box(head, (Vector3){ 0.24f, 0.26f, 0.24f }, skin);

            T_UNUSED(focused);
            T_UNUSED(player_pos);
            continue;
        }

        draw_box(center, o->size, look.body);

        // Верхняя часть — «крышка» сундука / верх растения
        Vector3 top = center;
        top.y += o->size.y*0.5f - o->size.y*0.12f;
        draw_box(top, (Vector3){ o->size.x*1.02f, o->size.y*0.22f, o->size.z*1.02f }, look.top);

        // Раньше здесь рисовалась 3D-рамка вокруг объекта. Убрали: подсветка
        // теперь 2D, на экране (см. tinter_draw_focus_frame), как в Deus Ex.
        T_UNUSED(focused);
        T_UNUSED(player_pos);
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
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    if (!in || in->frame_index < 0 || in->frame_index >= in->object_count) return;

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

    // Немного воздуха по краям, как у Deus Ex
    float pad = 3.0f;
    Rectangle r = { minx - pad, miny - pad, maxx - minx + pad*2, maxy - miny + pad*2 };

    if (r.width < 6.0f || r.height < 6.0f) return;
    if (r.width > GetScreenWidth()*1.5f) return;   // стоим вплотную — не рисуем

    bool held = (in->frame_timer > 0.0f);
    Color frame_col = held ? (Color){ 176, 168, 140, 200 }
                           : (Color){ 232, 208, 150, 235 };

    thud_draw_corner_frame(r, frame_col, 1.0f, 9.0f);

    // Что писать: название вещи и действие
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
    const char *msg = tinter_frame_message(in);

    thud_draw_object_caption(r, title, action, msg, in->frame_msg_alpha);
}

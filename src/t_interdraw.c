// =============================================================================
//  t_interdraw.c — пиксели объектов, HUD, летящие предметы и слайдеры
// =============================================================================
//  Вынесено из t_interact.c: здесь только raylib-вызовы. Логика (что
//  доступно, что писать, куда смотреть) осталась в t_interact.c и
//  t_intertext.c — её можно проверить без окна, а эти функции нет.
//
//  Люди рисуются не здесь: им нужны массивы доворота (face/body_face),
//  которые живут рядом с tinter_people_update. Поэтому tinter_draw_people
//  остался в t_interact.c.
// =============================================================================
#include "t_interact.h"
#include "t_frame.h"
#include "t_hud.h"
#include "t_herb.h"
#include "t_math.h"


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

//  Тонкая обёртка над tframe_draw_focus_frame. Оставлена, чтобы main.c
//  и тесты продолжали звать старое имя tinter_draw_focus_frame. Сама
//  отрисовка ушла в t_frame.c — там только пиксели, вся логика
//  (что показать, доступно ли, что писать в строке действия) осталась
//  здесь и проверяется без GL.
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    tframe_draw_focus_frame(in, cam);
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

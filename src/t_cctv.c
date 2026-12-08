// =============================================================================
//  t_cctv.c — экранный квадрат с пикселями поверх лица (см. t_cctv.h)
// =============================================================================

#include "t_cctv.h"
#include "t_log.h"

#include "rlgl.h"

#include <math.h>
#include <string.h>

void tcctv_init(TCctv *c)
{
    if (!c) return;

    memset(c, 0, sizeof(*c));
    c->target_index = -1;

#if !defined(TENGINE_STUB_GL)
    c->target = LoadRenderTexture(TCCTV_SOURCE_PX, TCCTV_SOURCE_PX);
    c->ready = c->target.texture.id > 0;

    if (c->ready)
    {
        // POINT с обеих сторон: иначе видеокарта размажет «крупные пиксели»
        // обратно в мыло, и вся затея превратится в обычный блюр.
        SetTextureFilter(c->target.texture, TEXTURE_FILTER_POINT);
    }
    else
    {
        TLOG_WARN("CCTV: не удалось создать 32x32 — лица закрываться не будут");
    }
#else
    // В тестах GL нет. Пятно не рисуется, но вся арифметика (размер, место,
    // плавность) работает и проверяется.
    c->ready = false;
#endif
}

void tcctv_shutdown(TCctv *c)
{
    if (!c) return;

#if !defined(TENGINE_STUB_GL)
    if (c->ready) UnloadRenderTexture(c->target);
#endif

    c->ready = false;
}

// -----------------------------------------------------------------------------
//  Где и какого размера квадрат
// -----------------------------------------------------------------------------
//  Размер считается по голове, а не берётся константой: в шаге голова на
//  пол-экрана, в пяти метрах — с ноготь. Пятно должно всегда закрывать
//  ЛИЦО, иначе либо не закрывает, либо залепляет пол-экрана.
Rectangle tcctv_box_for(Vector3 head_world, float head_height,
                        Camera3D cam, int screen_w, int screen_h)
{
    Rectangle zero = { 0 };

    if (screen_w <= 0 || screen_h <= 0 || head_height <= 0.01f) return zero;

    // Высота кадра на расстоянии до головы — та же школьная формула, что и
    // в шейдере травы: 2*d*tan(fov/2).
    float dist = Vector3Distance(cam.position, head_world);
    if (dist < 0.05f) dist = 0.05f;

    if (cam.fovy <= 1.0f || cam.fovy >= 179.0f) cam.fovy = 60.0f;

    float frame_h = 2.0f*dist*tanf(cam.fovy*0.5f*3.14159265f/180.0f);
    if (frame_h < 0.01f) return zero;

    // Сколько пикселей приходится на метр на этом расстоянии.
    float px_per_m = (float)screen_h/frame_h;

    // Пятно чуть больше головы: оно должно перекрывать лицо с запасом, как
    // на реальной записи, а не облегать по контуру.
    float side = head_height*px_per_m*1.35f;

    // Клампим: иначе на расстоянии пятно станет точкой, а вплотную —
    // закроет весь экран.
    const float min_side = 14.0f;
    const float max_side = (float)screen_h*0.55f;

    if (side < min_side) side = min_side;
    if (side > max_side) side = max_side;

    // Центр — сама голова, а не её низ: квадрат должен лежать на лице.
    Vector2 p = GetWorldToScreen(head_world, cam);

    Rectangle r = { p.x - side*0.5f, p.y - side*0.5f, side, side };

    return r;
}

Rectangle tcctv_region_for(const TCctv *c, Rectangle box)
{
    Rectangle zero = { 0 };

    if (!c || box.width < 1.0f) return zero;

    // Квадрат вокруг головы — пятно плюс запас: снимок берётся с
    // окружением, иначе на краях пятна появляется растянутая кайма.
    // Запас небольшой: слишком большой размывает пятно изнутри.
    float side = box.width*(1.0f + TCCTV_REGION_MARGIN);

    Rectangle r = { box.x + box.width*0.5f - side*0.5f,
                    box.y + box.height*0.5f - side*0.5f, side, side };

    return r;
}

bool tcctv_capture_begin(TCctv *c)
{
#if defined(TENGINE_STUB_GL) || !TCCTV_FACE_PIXELS_ENABLED
    (void)c;
    return false;
#else
    if (!c || !c->ready) return false;

    // Снимаем только когда есть что снимать: лишний render-texture на
    // кадр — это лишняя смена цели отрисовки, а она не бесплатна.
    if (c->box.width < 1.0f) return false;

    BeginTextureMode(c->target);
    return true;
#endif
}

void tcctv_capture_end(TCctv *c)
{
#if defined(TENGINE_STUB_GL)
    (void)c;
#else
    if (!c || !c->ready) return;
    EndTextureMode();
#endif
}

void tcctv_set_rect(TCctv *c, Rectangle box, int target_index,
                    const char *name, float dt)
{
    if (!c) return;

    bool has = (box.width >= 1.0f && box.height >= 1.0f);

    // Новый человек — пятно проявляется заново, а не «переезжает» через
    // полэкрана. Переезд читался бы как летающий артефакт.
    if (has && target_index != c->target_index)
    {
        c->appear = 0.0f;
        c->target_index = target_index;
    }

    if (!has) c->target_index = -1;

    if (has) c->box = box;

    // Появление 120 мс, исчезновение 250 мс: быстрый вход читается как
    // отзывчивость, медленный выход — как аккуратность.
    float speed = has ? (1.0f/0.12f) : (1.0f/0.25f);
    float k = dt*speed;
    if (k > 1.0f) k = 1.0f;
    if (k < 0.0f) k = 0.0f;

    c->appear += ((has ? 1.0f : 0.0f) - c->appear)*k;

    if (c->appear < 0.002f) c->appear = 0.0f;

    if (name) snprintf(c->name, sizeof(c->name), "%s", name);
    else c->name[0] = '\0';
}

// Какая доля текстуры снимка обрезается с каждой стороны.
//
//  Снимок берётся с запасом TCCTV_REGION_MARGIN (см. tcctv_region_for):
//  в 32x32 попадает кусок на 25% шире квадрата. Значит рисуем не всю
//  текстуру, а её середину — иначе пятно показывало кадр, уменьшенный в
//  1.25 раза, и «пиксели» стояли не там, где пиксели под ними.
//
//  Вынесено из tcctv_draw ради автотеста: раньше тест считал эту формулу
//  своей копией и никакого кода не касался.
float tcctv_source_inset(void)
{
    float inset = 0.5f*(1.0f - 1.0f/(1.0f + TCCTV_REGION_MARGIN));

    if (inset < 0.0f) inset = 0.0f;
    if (inset > 0.45f) inset = 0.45f;

    return inset;
}

void tcctv_draw(const TCctv *c)
{
#if defined(TENGINE_STUB_GL) || !TCCTV_FACE_PIXELS_ENABLED
    (void)c;
#else
    if (!c || !c->ready) return;
    if (c->appear < 0.01f) return;
    if (c->box.width < 1.0f) return;

    // Появление — «проявление» квадрата: он чуть подрастает из центра.
    // Без этого пятно щёлкало, как выключенный свет.
    float k = c->appear;
    float s = 0.86f + 0.14f*k;

    Rectangle dst = {
        c->box.x + c->box.width *(1.0f - s)*0.5f,
        c->box.y + c->box.height*(1.0f - s)*0.5f,
        c->box.width*s,
        c->box.height*s
    };

    // Снимок берётся с запасом 25% (см. tcctv_region_for): в текстуру
    // попадает кусок ШИРЕ квадрата. Значит рисуем не всю текстуру, а её
    // середину — ровно ту часть, что соответствует квадрату. Иначе пятно
    // показывало кадр, уменьшенный в 1.25 раза, и «пиксели» стояли не на
    // тех местах, где были пиксели под ними.
    float inset = tcctv_source_inset();

    float tw = (float)c->target.texture.width;
    float th = (float)c->target.texture.height;

    // Источник перевёрнут по Y: у render-texture в OpenGL начало координат
    // внизу, у raylib — вверху. Без переворота пятно покажет перевёрнутый
    // кадр (проверено: лицо приходило вверх ногами).
    Rectangle src = { tw*inset, th*inset,
                      tw*(1.0f - inset*2.0f),
                      -th*(1.0f - inset*2.0f) };

    DrawTexturePro(c->target.texture, src, dst, (Vector2){ 0, 0 }, 0.0f,
                   (Color){ 255, 255, 255, (unsigned char)(255.0f*k) });
#endif
}

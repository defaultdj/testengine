// =============================================================================
//  t_demo_bridge.c — мостик автопрогона (make demo), см. src/t_demo.h
// =============================================================================
//  Собирается ТОЛЬКО в demo-сборке: в игре и в тестах этих функций нет.
//  Вынесено из main.c: игровой цикл больше не обязан знать про сценарий.
//  TEngine и engine_init/frame/shutdown объявлены в t_engine.h.
// =============================================================================
#include "t_engine.h"
#include "t_demo.h"
#include "t_log.h"

#if defined(TENGINE_DEMO)

struct TDemo {
    TEngine e;
};

TDemo *tdemo_create(void)
{
    TDemo *d = (TDemo *)calloc(1, sizeof(TDemo));
    if (!d) return NULL;

    char log_path[600];
    if (DirectoryExists("assets/levels")) snprintf(log_path, sizeof(log_path), "logs/demo.log");
    else snprintf(log_path, sizeof(log_path), "../logs/demo.log");

    tlog_open_file(log_path);
    tlog_set_level(TLOG_INFO);

    if (!engine_init(&d->e))
    {
        TLOG_ERROR("demo: движок не смог запуститься");
        tlog_close();
        free(d);
        return NULL;
    }

    return d;
}

void tdemo_destroy(TDemo *d)
{
    if (!d) return;

    engine_shutdown(&d->e);
    tlog_close();
    free(d);
}

void tdemo_place(TDemo *d, Vector3 feet, float yaw, float pitch)
{
    if (!d) return;

    d->e.player.position = feet;
    d->e.player.yaw   = yaw;
    d->e.player.pitch = pitch;

    // Мышь не участвует: камера уже стоит там, где надо. Флаг, а не
    // «съесть миллион кадров», иначе счётчик переполнится на длинном
    // прогоне.
    d->e.camera_hold = true;
    d->e.ignore_mouse_frames = 0;
}

void tdemo_frame(TDemo *d)
{
    if (d) engine_frame(&d->e);
}

void tdemo_press_e(TDemo *d)
{
    if (!d) return;

    char msg[256] = { 0 };
    bool ok = false, deny = false;

    tinter_press(&d->e.interact);
    tinter_use_ex(&d->e.interact, msg, sizeof(msg), &ok, &deny);

    if (msg[0]) thud_message(&d->e.hud, "%s", msg);
}

const TInterObject *tdemo_find(TDemo *d, const char *what)
{
    if (!d || !what || !what[0]) return NULL;

    for (int i = 0; i < d->e.interact.object_count; i++)
    {
        const TInterObject *o = &d->e.interact.objects[i];

        if (tstr_ieq(o->title, what) || tstr_ieq(o->name, what)) return o;
        if (tstr_ieq(tinter_kind_name(o->kind), what)) return o;
    }

    return NULL;
}

bool tdemo_aim_at(TDemo *d, const char *what, float dist)
{
    if (!d) return false;

    const TInterObject *o = tdemo_find(d, what);
    if (!o) return false;

    // Встаём на Z-: так камера смотрит на объект в сторону +Z (yaw = 180°),
    // и в кадр попадают стены за объектом, а не пустая половина зала.
    Vector3 feet = o->position;
    feet.z -= dist;
    feet.y = 0.0f;

    float yaw = 180.0f*DEG2RAD;

    // Наклон: смотрим в центр габарита, иначе низкие объекты (грядка,
    // сундук) остаются под нижним краем экрана.
    float eye = 1.62f;
    float target_y = o->position.y + o->size.y*0.5f;
    float pitch = atan2f(target_y - eye, dist);

    tdemo_place(d, feet, yaw, pitch);
    return true;
}

const TInterObject *tdemo_focused(TDemo *d)
{
    return d ? tinter_focused(&d->e.interact) : NULL;
}

bool tdemo_cctv_visible(TDemo *d)
{
    if (!d) return false;
    const TCctv *c = &d->e.cctv;
    return c->ready && c->appear >= 0.01f && c->box.width >= 1.0f;
}

bool tdemo_frame_visible(TDemo *d)
{
    return d && d->e.interact.frame_index >= 0 && d->e.interact.frame_spring > 0.01f;
}

float tdemo_frame_spring(TDemo *d)
{
    return d ? d->e.interact.frame_spring : 0.0f;
}

int tdemo_npc_loaded(TDemo *d)
{
    return d ? tnpc_loaded_count(&d->e.npcs) : 0;
}

int tdemo_object_count(TDemo *d)
{
    return d ? d->e.interact.object_count : 0;
}

void tdemo_screenshot(TDemo *d, const char *path)
{
    T_UNUSED(d);
    if (path && path[0]) TakeScreenshot(path);
}

// Отличаем настоящую сборку от прогона с заглушкой. Признак TENGINE_STUB_GL
// объявляет уже сам tests/stubs/raylib.h — второй макрос заводить незачем.
bool tdemo_can_screenshot(void)
{
#if defined(TENGINE_STUB_GL)
    return false;
#else
    return true;
#endif
}

#endif // TENGINE_DEMO

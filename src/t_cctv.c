// =============================================================================
//  t_cctv.c — пикселизация головы (см. t_cctv.h)
// =============================================================================

#include "t_cctv.h"
#include "t_log.h"

// rlSetUniform, SHADER_UNIFORM_* — это rlgl, а НЕ raylib.h. В тестах их
// объявляет заглушка, поэтому без этого include тесты собирались, а
// настоящая сборка падала на «неявной декларации».
#include "rlgl.h"

#include <math.h>
#include <string.h>

// Сколько клеток в секунду обновляется «шум» — не нужно, шум детерминирован
// по клетке, так что пятно не мерцает от кадра к кадру. Мерцающее лицо
// выглядит как поломка, а нам нужна «камера», а не глюк.

// Имена корней головы в разных наборах. Сравниваем БЕЗ учёта регистра и
// подстрокой: в glTF кости часто зовут "mixamorig:Head", "Head_01",
// "Bip01 Head", "Head_M".
static const char *const g_head_names[] = {
    "head", "голова", "skull", "череп",
};

static char lower_char(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 'a') : c; }

static bool name_has(const char *name, const char *const *words, int count);

static float g_cell_px = 9.0f;

void tcctv_set_cell_px(float px)
{
    if (px < 2.0f)  px = 2.0f;
    if (px > 64.0f) px = 64.0f;
    g_cell_px = px;
}

float tcctv_cell_px(void) { return g_cell_px; }

float tcctv_step_for(float distance, float fovy_deg, float screen_height_px)
{
    if (screen_height_px < 1.0f) screen_height_px = 1.0f;
    if (fovy_deg <= 1.0f || fovy_deg >= 179.0f) fovy_deg = 60.0f;
    if (distance < 0.05f) distance = 0.05f;

    // Высота кадра на расстоянии distance — школьная тригонометрия.
    float frame_h = 2.0f*distance*tanf(fovy_deg*0.5f*3.14159265f/180.0f);

    // Клетка в метрах = (клетка в пикселях / высота экрана) * высота кадра.
    return (g_cell_px/screen_height_px)*frame_h;
}

// -----------------------------------------------------------------------------
//  Поиск головы
// -----------------------------------------------------------------------------
//  Сначала пробуем кости: они дают точные границы головы, даже если у модели
//  шляпа выше макушки. Не вышло — габариты: голова — верхняя четверть тела.
//
//  Почему не «просто верхняя четверть» всегда: у ведьмы шляпа торчит почти
//  на треть роста, и «верхняя четверть» была бы шляпой, а лицо осталось бы
//  открытым. Именно поэтому кости в приоритете.
// Номер кости головы или -1. Из двух подходящих выбираем САМУЮ КОРОТКУЮ
// строку: "Head" лучше, чем "Head_M_End" или "Witch_Head".
static int find_head_bone(const Model *model)
{
    if (!model->skeleton.bones || model->skeleton.boneCount == 0) return -1;

    int best = -1;
    size_t best_len = 0;

    for (unsigned int i = 0; i < model->skeleton.boneCount; i++)
    {
        const char *name = model->skeleton.bones[i].name;
        if (!name || !name[0]) continue;

        if (!name_has(name, g_head_names, (int)(sizeof(g_head_names)/sizeof(g_head_names[0]))))
            continue;

        size_t len = strlen(name);
        if (best < 0 || len < best_len) { best = (int)i; best_len = len; }
    }

    return best;
}

// Где кость стоит в модели, когда модель никто не двигал: складываем
// переносы по цепочке родителей в привязочной позе.
static Vector3 bone_rest_position(const Model *model, int bone)
{
    Vector3 sum = { 0 };

    const Transform *pose = model->skeleton.bindPose;
    if (!pose) return sum;

    // 64 уровня вложенности — заведомо больше, чем у любой модели с руками
    // и ногами. Ограничение нужно, чтобы битый файл не зациклил игру.
    for (int depth = 0; bone >= 0 && depth < 64; depth++)
    {
        sum.x += pose[bone].translation.x;
        sum.y += pose[bone].translation.y;
        sum.z += pose[bone].translation.z;

        bone = model->skeleton.bones[bone].parent;
    }

    return sum;
}

TCctvHead tcctv_find_head(const Model *model)
{
    TCctvHead h;
    memset(&h, 0, sizeof(h));

    if (!model) return h;

    // Габариты модели — запасной вариант и одновременно общий ориентир.
    BoundingBox bb = { .min = { 1e9f, 1e9f, 1e9f }, .max = { -1e9f, -1e9f, -1e9f } };
    bool any = false;

    for (int i = 0; i < model->meshCount; i++)
    {
        const Mesh *m = &model->meshes[i];
        if (!m->vertices || m->vertexCount <= 0) continue;

        for (int v = 0; v < m->vertexCount; v++)
        {
            float x = m->vertices[v*3 + 0];
            float y = m->vertices[v*3 + 1];
            float z = m->vertices[v*3 + 2];

            if (x < bb.min.x) bb.min.x = x;
            if (y < bb.min.y) bb.min.y = y;
            if (z < bb.min.z) bb.min.z = z;
            if (x > bb.max.x) bb.max.x = x;
            if (y > bb.max.y) bb.max.y = y;
            if (z > bb.max.z) bb.max.z = z;
            any = true;
        }
    }

    if (!any) return h;

    float height = bb.max.y - bb.min.y;
    if (height < 0.2f) return h;

    // Центр по горизонтали — центр габаритов: голова стоит над туловищем.
    h.cx = (bb.min.x + bb.max.x)*0.5f;
    h.cz = (bb.min.z + bb.max.z)*0.5f;

    // Запасной вариант: верхние 26% тела. У моделей без шляпы это ровно
    // голова с шеей, у моделей со шляпой — шляпа. Поэтому ниже попробуем
    // кости и уточним.
    h.y0 = bb.max.y - height*0.26f;
    h.y1 = bb.max.y;
    h.radius = (bb.max.x - bb.min.x)*0.5f*0.55f;

    if (h.radius < 0.08f) h.radius = 0.08f;

    // ---- Уточнение по костям ------------------------------------------------
    //  Кость головы знает, где голова на самом деле. Это важно: у модели в
    //  высокой шляпе «верхние 26%» — это шляпа, а лицо заметно ниже, и
    //  пикселизация красила бы поля шляпы вместо лица.
    //
    //  Позицию берём из ПРИВЯЗОЧНОЙ позы, складывая переносы по цепочке
    //  родителей. Матрицы скелета (boneMatrices) для этого не годятся: они
    //  хранят поворот относительно привязки, а не место кости в модели.
    {
        int head_bone = find_head_bone(model);

        if (head_bone >= 0)
        {
            Vector3 p = bone_rest_position(model, head_bone);

            if (isfinite(p.y) && p.y > 0.2f)
            {
                // Кость головы стоит в ОСНОВАНИИ головы (это шея), а не в её
                // середине. Проверено по геометрии: у модели лицо занимает
                // от 1.55 до 1.79 м при росте 2.05, то есть ровно 1/8.5
                // роста вверх от кости. Поэтому пятно идёт ВВЕРХ от кости,
                // а не поровну в обе стороны: иначе мозаика уезжает на
                // плечи, а лицо остаётся открытым.
                float head_h = height/8.5f;

                h.cx = p.x;
                h.cz = p.z;                        // лицо там же, где кость
                h.y0 = p.y;
                h.y1 = p.y + head_h;
                h.radius = head_h*0.55f;
            }
        }
    }

    h.ready = true;

    return h;
}

// Есть ли в имени кости одно из слов (без учёта регистра, подстрокой).
// Своя реализация: strcasestr — это POSIX, а сборка у нас C11.
static bool name_has(const char *name, const char *const *words, int count)
{
    for (int w = 0; w < count; w++)
    {
        const char *needle = words[w];
        size_t nl = strlen(needle);

        for (const char *p = name; *p; p++)
        {
            size_t k = 0;
            while (k < nl && p[k] && lower_char(p[k]) == lower_char(needle[k])) k++;
            if (k == nl) return true;
        }
    }

    return false;
}

// -----------------------------------------------------------------------------
//  Uniform'ы и включение
// -----------------------------------------------------------------------------
TCctvLocs tcctv_locations(Shader shader)
{
    TCctvLocs l = { -1, -1, -1, -1 };

    if (!shader.locs || shader.id == 0) return l;

    // Имена совпадают с форсунками в шейдере мира (см. t_shaders.c).
    l.loc_min  = GetShaderLocation(shader, "cctvMin");
    l.loc_size = GetShaderLocation(shader, "cctvSize");
    l.loc_step = GetShaderLocation(shader, "cctvStep");
    l.loc_mask = GetShaderLocation(shader, "cctvMask");

    return l;
}

void tcctv_apply_locs(TCctvLocs locs, TCctvHead head, float step, bool on)
{
    if (step < 0.001f) step = 0.001f;

    // min — нижняя граница головы в координатах МОДЕЛИ, но сравнивать будем
    // с локальной координатой вершины. Масштаб модели в этом не участвует:
    // и min, и вершины — в одних и тех же «метрах модели».
    // sizev — ПОЛУразмеры в клетках. Значит «минимум» — это нижний левый
    // угол пятна, то есть центр минус полуразмер. Считать минимумом сам
    // центр (как было сначала) сдвигало мозаику на пол-головы вбок: пятно
    // уезжало на волосы, а лицо оставалось открытым.
    float sizev[3] = { 1.0f, 1.0f, 1.0f };
    tcctv_box_cells(&head, step, sizev);

    float cy = (head.y0 + head.y1)*0.5f;

    float minv[3] = {
        head.cx - sizev[0]*step,
        cy      - sizev[1]*step,
        head.cz - sizev[2]*step
    };

    float stepv  = step;
    int   mask   = on ? 1 : 0;

    if (locs.loc_min  != -1) rlSetUniform(locs.loc_min,  minv,  SHADER_UNIFORM_VEC3, 1);
    if (locs.loc_size != -1) rlSetUniform(locs.loc_size, sizev, SHADER_UNIFORM_VEC3, 1);
    if (locs.loc_step != -1) rlSetUniform(locs.loc_step, &stepv, SHADER_UNIFORM_FLOAT, 1);
    if (locs.loc_mask != -1) rlSetUniform(locs.loc_mask, &mask, SHADER_UNIFORM_INT, 1);
}

void tcctv_begin(Shader shader, Matrix world_to_local, TCctvHead head,
                 Vector3 head_world, Camera3D cam)
{
    (void)world_to_local;
    (void)head_world;
    (void)cam;
    (void)shader;
}

void tcctv_end(Shader shader)
{
    (void)shader;
}

int tcctv_cells_across(const TCctvHead *head, float step)
{
    if (!head || step <= 0.0001f) return 0;

    float hh = head->y1 - head->y0;
    if (hh < 0.01f) return 0;

    int n = (int)(hh/step + 0.5f);

    return n;
}

// Сколько клеток занимает голова. Куб — это половина ширины головы в
// каждую сторону от центра и полная высота головы.
void tcctv_box_cells(const TCctvHead *head, float step, float out[3])
{
    if (!head || !out) return;

    if (step < 0.001f) step = 0.001f;

    float w = head->radius;
    float hh = (head->y1 - head->y0)*0.5f;

    // ПОЛУразмеры, в клетках: шейдер считает пятно эллипсоидом
    // (d - half)^2/half^2 < 1. Плюс полклетки запаса: иначе край головы
    // приходится ровно на границу и остаётся непиксельная полоска.
    out[0] = 2.0f*w/step + 0.5f;
    out[1] = 2.0f*hh/step + 0.5f;
    out[2] = out[0];
}

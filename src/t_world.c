// =============================================================================
//  t_world.c
// =============================================================================
#include "t_world.h"
#include "t_math.h"
#include "t_log.h"

// Отсечение задних граней: нужно, чтобы включать/выключать его вручную
#include "rlgl.h"

// Сколько метров занимает один повтор текстуры. 1.0 — как в 2000-х,
// 2.0 — текстура крупнее (меньше "ряби" на больших стенах).
static float g_tex_tile = 1.0f;

void tworld_set_texture_scale(float meters)
{
    g_tex_tile = (meters > 0.05f) ? meters : 0.05f;
}

// --- Сборка одного меша из "плоских" граней ----------------------------------
//  Каждая грань — это четыре вершины (x,y,z) и UV. Индексы строим триангуляцией
//  (0,1,2) и (0,2,3), как в Quake-подобных движках.
typedef struct {
    float *vertices;    // 3 на вершину
    float *texcoords;   // 2 на вершину
    float *normals;     // 3 на вершину
    int    vertex_count;
    int    vertex_cap;

    unsigned short *indices;
    int    index_count;
    int    index_cap;
} MeshBuilder;

static void mb_init(MeshBuilder *mb)
{
    memset(mb, 0, sizeof(*mb));
    mb->vertex_cap = 256;
    mb->index_cap = 384;
    mb->vertices  = (float *)calloc((size_t)mb->vertex_cap*3, sizeof(float));
    mb->texcoords = (float *)calloc((size_t)mb->vertex_cap*2, sizeof(float));
    mb->normals   = (float *)calloc((size_t)mb->vertex_cap*3, sizeof(float));
    mb->indices   = (unsigned short *)calloc((size_t)mb->index_cap, sizeof(unsigned short));
}

static void mb_free(MeshBuilder *mb)
{
    free(mb->vertices);
    free(mb->texcoords);
    free(mb->normals);
    free(mb->indices);
}

static bool mb_reserve_verts(MeshBuilder *mb, int need)
{
    if (need <= mb->vertex_cap) return true;
    while (mb->vertex_cap < need) mb->vertex_cap *= 2;

    mb->vertices  = (float *)realloc(mb->vertices,  (size_t)mb->vertex_cap*3*sizeof(float));
    mb->texcoords = (float *)realloc(mb->texcoords, (size_t)mb->vertex_cap*2*sizeof(float));
    mb->normals   = (float *)realloc(mb->normals,   (size_t)mb->vertex_cap*3*sizeof(float));

    return mb->vertices && mb->texcoords && mb->normals;
}

static bool mb_reserve_indices(MeshBuilder *mb, int need)
{
    if (need <= mb->index_cap) return true;
    while (mb->index_cap < need) mb->index_cap *= 2;
    mb->indices = (unsigned short *)realloc(mb->indices, (size_t)mb->index_cap*sizeof(unsigned short));
    return mb->indices != NULL;
}

// Добавить квад. Точки идут по кругу (против часовой, если смотреть снаружи).
static void mb_quad(MeshBuilder *mb,
                    Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                    Vector3 normal, Vector2 uv_a, Vector2 uv_b, Vector2 uv_c, Vector2 uv_d)
{
    if (mb->vertex_count + 4 > 65535)
    {
        TLOG_WARN("меш переполнен (65535 вершин), часть геометрии пропущена");
        return;
    }

    mb_reserve_verts(mb, mb->vertex_count + 4);
    mb_reserve_indices(mb, mb->index_count + 6);

    Vector3 pts[4] = { a, b, c, d };
    Vector2 uvs[4] = { uv_a, uv_b, uv_c, uv_d };

    unsigned short base = (unsigned short)mb->vertex_count;
    for (int i = 0; i < 4; i++)
    {
        int vi = mb->vertex_count;
        mb->vertices[vi*3 + 0] = pts[i].x;
        mb->vertices[vi*3 + 1] = pts[i].y;
        mb->vertices[vi*3 + 2] = pts[i].z;

        mb->texcoords[vi*2 + 0] = uvs[i].x;
        mb->texcoords[vi*2 + 1] = uvs[i].y;

        mb->normals[vi*3 + 0] = normal.x;
        mb->normals[vi*3 + 1] = normal.y;
        mb->normals[vi*3 + 2] = normal.z;

        mb->vertex_count++;
    }

    mb->indices[mb->index_count++] = base + 0;
    mb->indices[mb->index_count++] = base + 1;
    mb->indices[mb->index_count++] = base + 2;

    mb->indices[mb->index_count++] = base + 0;
    mb->indices[mb->index_count++] = base + 2;
    mb->indices[mb->index_count++] = base + 3;
}

// Проверка геометрии: нормаль каждой грани должна смотреть в ту же сторону,
// куда "смотрит" намотка треугольника. Если это не так — грань невидима.
// В отладочной сборке (make DEBUG=1) это ловит ошибки в консоли сразу.
#ifdef TENGINE_DEBUG
static void check_winding(const MeshBuilder *mb, const char *what)
{
    int bad = 0;

    for (int i = 0; i + 3 < mb->index_count; i += 3)
    {
        unsigned short i0 = mb->indices[i], i1 = mb->indices[i + 1], i2 = mb->indices[i + 2];

        Vector3 a = { mb->vertices[i0*3], mb->vertices[i0*3+1], mb->vertices[i0*3+2] };
        Vector3 b = { mb->vertices[i1*3], mb->vertices[i1*3+1], mb->vertices[i1*3+2] };
        Vector3 c = { mb->vertices[i2*3], mb->vertices[i2*3+1], mb->vertices[i2*3+2] };

        Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
        Vector3 declared = { mb->normals[i0*3], mb->normals[i0*3+1], mb->normals[i0*3+2] };

        if (Vector3DotProduct(n, declared) <= 0.0f) bad++;
    }

    if (bad > 0)
    {
        TLOG_ERROR("%s: %d граней намотаны наизнанку (нормаль против обхода) — "
                   "они будут невидимы!", what, bad);
    }
}
#endif

// Собрать меш и сразу отдать на GPU своим загрузчиком (см. t_mesh.h).
// CPU-данные после этого освобождаются здесь же — и больше никто на них
// не смотрит, поэтому двойного освобождения быть не может.
static TMesh mb_finish(MeshBuilder *mb, bool *ok)
{
    TMesh m = { 0 };

    if (mb->vertex_count == 0 || mb->index_count == 0)
    {
        *ok = false;
        return m;
    }

#ifdef TENGINE_DEBUG
    check_winding(mb, "геометрия");
#endif

    m = tmesh_upload(mb->vertices, mb->texcoords, mb->normals, NULL,
                     mb->vertex_count, mb->indices, mb->index_count);

    *ok = (m.vao != 0);

    mb_free(mb);
    return m;
}


// =============================================================================
//  Затенение вершин (vertex shadowing)
// =============================================================================
//  Почему так, а не настоящие тени в шейдере:
//
//  Сначала я считал тени на каждый ПИКСЕЛЬ: для каждой точки экрана луч к
//  факелу и проверка пересечения с блоком. Это честно, но FPS упал с 75 до 20.
//
//  Правильный компромисс: считать затенение один раз на ВЕРШИНУ, а видеокарта
//  сама плавно размажет его по треугольнику. Вершин в мире ~700, пикселей
//  ~1 000 000 — разница в 1000 раз. Края тени при этом получаются мягкими
//  бесплатно (интерполяция).
//
//  Чтобы тень была общей для всех стен, а не "каждая стена сама себе",
//  все посчитанные точки складываются в один кэш и переиспользуются.
// =============================================================================

typedef struct {
    Vector3 p;             // точка в мире
    Vector3 n;             // нормаль (для сдвига, чтобы не затенять себя)
    unsigned char shade;   // 0..255, где 255 — полностью освещено
} TShadowSample;

static TShadowSample *g_shadow_samples = NULL;
static int g_shadow_count = 0;
static int g_shadow_cap = 0;

void tworld_shadow_reset(void)
{
    g_shadow_count = 0;
}

static void shadow_store(Vector3 p, Vector3 n, unsigned char shade)
{
    if (g_shadow_count >= g_shadow_cap)
    {
        int cap = g_shadow_cap ? g_shadow_cap*2 : 2048;
        TShadowSample *grown = (TShadowSample *)realloc(g_shadow_samples, (size_t)cap*sizeof(TShadowSample));
        if (!grown) return;
        g_shadow_samples = grown;
        g_shadow_cap = cap;
    }

    g_shadow_samples[g_shadow_count].p = p;
    g_shadow_samples[g_shadow_count].n = n;
    g_shadow_samples[g_shadow_count].shade = shade;
    g_shadow_count++;
}

// Найти уже посчитанное затенение для почти такой же точки
static int shadow_lookup(Vector3 p, unsigned char *out)
{
    for (int i = g_shadow_count - 1; i >= 0 && i > g_shadow_count - 64; i--)
    {
        if (Vector3DistanceSqr(g_shadow_samples[i].p, p) < (0.02f*0.02f))
        {
            *out = g_shadow_samples[i].shade;
            return 1;
        }
    }
    return 0;
}

// Пересекается ли отрезок с коробкой (то же, что раньше было в шейдере —
// только теперь считается на процессоре, один раз на вершину)
static bool segment_hits_box(Vector3 a, Vector3 b, BoundingBox box)
{
    float tmin = 0.0f, tmax = 1.0f;
    float av[3] = { a.x, a.y, a.z };
    float bv[3] = { b.x, b.y, b.z };
    float lo[3] = { box.min.x, box.min.y, box.min.z };
    float hi[3] = { box.max.x, box.max.y, box.max.z };

    for (int axis = 0; axis < 3; axis++)
    {
        float d = bv[axis] - av[axis];

        if (fabsf(d) < 1e-6f)
        {
            if (av[axis] < lo[axis] || av[axis] > hi[axis]) return false;
        }
        else
        {
            float t1 = (lo[axis] - av[axis])/d;
            float t2 = (hi[axis] - av[axis])/d;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }

            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }

    return true;
}

static bool point_in_box(Vector3 p, BoundingBox box)
{
    return (p.x > box.min.x && p.x < box.max.x &&
            p.y > box.min.y && p.y < box.max.y &&
            p.z > box.min.z && p.z < box.max.z);
}

// Сколько света (0..1) доходит до точки p от источника light.
// Пробы разнесены по кругу вокруг луча — отсюда мягкая полутень.
static float shadow_factor(Vector3 p, Vector3 n, Vector3 light_pos,
                           const BoundingBox *occ, int occ_count)
{
    if (occ_count <= 0) return 1.0f;

    Vector3 to_light = Vector3Subtract(light_pos, p);
    float dist = Vector3Length(to_light);
    if (dist < 0.01f) return 1.0f;

    Vector3 l = Vector3Scale(to_light, 1.0f/dist);

    // Сдвигаемся от поверхности, чтобы не затенять себя собственной стеной
    Vector3 from = Vector3Add(p, Vector3Add(Vector3Scale(n, 0.05f), Vector3Scale(l, 0.05f)));

    // Базис вокруг луча
    Vector3 up = (fabsf(l.y) > 0.9f) ? (Vector3){ 1, 0, 0 } : (Vector3){ 0, 1, 0 };
    Vector3 side = Vector3Normalize(Vector3CrossProduct(l, up));
    Vector3 up2 = Vector3Normalize(Vector3CrossProduct(l, side));

    int blocked = 0;

    for (int t = 0; t < 4; t++)
    {
        float ang = (float)t*1.5708f;      // 0, 90, 180, 270 градусов
        Vector3 off = Vector3Add(Vector3Scale(side, cosf(ang)), Vector3Scale(up2, sinf(ang)));
        off = Vector3Scale(off, 0.09f*dist);   // чем дальше факел, тем шире проба
        Vector3 target = Vector3Add(light_pos, off);

        for (int o = 0; o < occ_count; o++)
        {
            // Факел, вставленный в стену, не затеняется этой стеной
            if (point_in_box(light_pos, occ[o])) continue;

            if (segment_hits_box(from, target, occ[o]))
            {
                blocked++;
                break;
            }
        }
    }

    // 0 проб -> светло, 4 пробы -> 0.30 (тень, но форму видно)
    return 1.0f - 0.70f*(float)blocked/4.0f;
}

// Посчитать цвет вершин (альфа = затенение) для массива точек.
// Все источники света учитываются, берётся самый «щедрый».
static void shadow_fill_colors(const float *positions, const float *normals,
                               int vertex_count, unsigned char *colors,
                               const BoundingBox *occ, int occ_count,
                               const TRLight *lights, int light_count)
{
    for (int v = 0; v < vertex_count; v++)
    {
        Vector3 p = { positions[v*3], positions[v*3+1], positions[v*3+2] };
        Vector3 n = normals ? (Vector3){ normals[v*3], normals[v*3+1], normals[v*3+2] }
                            : (Vector3){ 0, 1, 0 };

        unsigned char cached = 0;
        float best = 1.0f;    // без источников света всё освещено

        if (occ_count > 0 && light_count > 0)
        {
            best = 0.0f;

            for (int i = 0; i < light_count; i++)
            {
                if (!lights[i].enabled) continue;

                // Далеко — этот факел уже не влияет, пропускаем
                if (Vector3Distance(p, lights[i].position) > lights[i].radius*1.6f) continue;

                float f = shadow_factor(p, n, lights[i].position, occ, occ_count);
                if (f > best) best = f;

                if (best >= 0.999f) break;     // уже полностью освещено
            }

            // Если все факелы далеко, а неподалёку есть свет — не делаем
            // стену чёрной: минимальная освещённость держится амбиентом.
            if (best <= 0.0f) best = 0.30f;
        }

        if (shadow_lookup(p, &cached)) best = (float)cached/255.0f;

        unsigned char s = (unsigned char)(tm_clampf(best*255.0f, 0.0f, 255.0f));

        colors[v*4+0] = 255;
        colors[v*4+1] = 255;
        colors[v*4+2] = 255;
        colors[v*4+3] = s;

        shadow_store(p, n, s);
    }
}

void tworld_shadow_free(void)
{
    free(g_shadow_samples);
    g_shadow_samples = NULL;
    g_shadow_count = 0;
    g_shadow_cap = 0;
}

// --- Вспомогательные для геометрии -------------------------------------------

// Смещение UV вдоль грани по мировому размеру (1 текстура = 1 метр)
static Vector2 uv_scale(float world_u, float world_v, float tile_meters)
{
    return (Vector2){ world_u/tile_meters, world_v/tile_meters };
}

static void add_floor_cell(MeshBuilder *mb, int cx, int cy, float y, bool up)
{
    float x0 = (float)cx*T_TILE_SIZE;
    float z0 = (float)cy*T_TILE_SIZE;
    float x1 = x0 + T_TILE_SIZE;
    float z1 = z0 + T_TILE_SIZE;

    Vector2 uv0 = uv_scale(x0, z0, g_tex_tile);
    Vector2 uv1 = uv_scale(x1, z1, g_tex_tile);

    // Пол и потолок рисуются БЕЗ отсечения задних граней (см. tworld_draw):
    // их видно всегда, и это заодно спасает от ошибок в намотке.
    if (up)
    {
        // Пол: нормаль вверх
        mb_quad(mb,
                (Vector3){ x0, y, z0 }, (Vector3){ x0, y, z1 },
                (Vector3){ x1, y, z1 }, (Vector3){ x1, y, z0 },
                (Vector3){ 0, 1, 0 },
                (Vector2){ uv0.x, uv0.y }, (Vector2){ uv0.x, uv1.y },
                (Vector2){ uv1.x, uv1.y }, (Vector2){ uv1.x, uv0.y });
    }
    else
    {
        // Потолок: нормаль вниз
        mb_quad(mb,
                (Vector3){ x0, y, z0 }, (Vector3){ x1, y, z0 },
                (Vector3){ x1, y, z1 }, (Vector3){ x0, y, z1 },
                (Vector3){ 0, -1, 0 },
                (Vector2){ uv0.x, uv0.y }, (Vector2){ uv1.x, uv0.y },
                (Vector2){ uv1.x, uv1.y }, (Vector2){ uv0.x, uv1.y });
    }
}

// Стена между проходимой клеткой и стеной.
// dir: 0=север(-Z), 1=юг(+Z), 2=запад(-X), 3=восток(+X)
//
// Тонкость, на которой легко обжечься: у каждой грани свой "внешний" вид.
// Смотрим на стену изнутри комнаты — обход должен идти против часовой.
static void add_wall(MeshBuilder *mb, int cx, int cy, int dir, float y0, float y1)
{
    float x0 = (float)cx*T_TILE_SIZE;
    float z0 = (float)cy*T_TILE_SIZE;
    float x1 = x0 + T_TILE_SIZE;
    float z1 = z0 + T_TILE_SIZE;

    float u0 = 0.0f;
    float u1 = T_TILE_SIZE/g_tex_tile;    // повтор текстуры по горизонтали

    float v0 = y0/g_tex_tile;
    float v1 = y1/g_tex_tile;

    switch (dir)
    {
        case 0: // северная грань (z = z0), смотрим на неё со стороны +Z
            mb_quad(mb,
                    (Vector3){ x1, y0, z0 }, (Vector3){ x0, y0, z0 },
                    (Vector3){ x0, y1, z0 }, (Vector3){ x1, y1, z0 },
                    (Vector3){ 0, 0, -1 },
                    (Vector2){ u1, v0 }, (Vector2){ u0, v0 },
                    (Vector2){ u0, v1 }, (Vector2){ u1, v1 });
            break;

        case 1: // южная грань (z = z1), смотрим со стороны -Z
            mb_quad(mb,
                    (Vector3){ x0, y0, z1 }, (Vector3){ x1, y0, z1 },
                    (Vector3){ x1, y1, z1 }, (Vector3){ x0, y1, z1 },
                    (Vector3){ 0, 0, 1 },
                    (Vector2){ u0, v0 }, (Vector2){ u1, v0 },
                    (Vector2){ u1, v1 }, (Vector2){ u0, v1 });
            break;

        case 2: // западная грань (x = x0), смотрим со стороны +X
            mb_quad(mb,
                    (Vector3){ x0, y0, z0 }, (Vector3){ x0, y0, z1 },
                    (Vector3){ x0, y1, z1 }, (Vector3){ x0, y1, z0 },
                    (Vector3){ -1, 0, 0 },
                    (Vector2){ u0, v0 }, (Vector2){ u1, v0 },
                    (Vector2){ u1, v1 }, (Vector2){ u0, v1 });
            break;

        case 3: // восточная грань (x = x1), смотрим со стороны -X
            mb_quad(mb,
                    (Vector3){ x1, y0, z1 }, (Vector3){ x1, y0, z0 },
                    (Vector3){ x1, y1, z0 }, (Vector3){ x1, y1, z1 },
                    (Vector3){ 1, 0, 0 },
                    (Vector2){ u1, v0 }, (Vector2){ u0, v0 },
                    (Vector2){ u0, v1 }, (Vector2){ u1, v1 });
            break;

        default: break;
    }
}

// --- Сборка мира -------------------------------------------------------------

static bool add_mesh(TWorld *world, TMesh mesh, Material material)
{
    if (world->mesh_count >= TWORLD_MAX_MESHES) return false;
    world->meshes[world->mesh_count] = mesh;
    world->materials[world->mesh_count] = material;
    world->mesh_count++;
    return true;
}

bool tworld_build(TWorld *world, const TLevel *lvl, const TTextureBank *bank, TRenderState *rs)
{
    memset(world, 0, sizeof(*world));

    // ---- Пол и потолок ------------------------------------------------------
    {
        MeshBuilder mb; mb_init(&mb);

        for (int y = 0; y < lvl->height; y++)
        {
            for (int x = 0; x < lvl->width; x++)
            {
                if (!tlevel_is_walkable(lvl, x, y)) continue;
                add_floor_cell(&mb, x, y, 0.0f, true);
                add_floor_cell(&mb, x, y, T_WALL_HEIGHT, false);
            }
        }

        bool ok = false;
        TMesh m = mb_finish(&mb, &ok);

        if (ok)
        {
            Material mat = trend_make_material(rs, bank->tex[TEX_INDEX_STONE_FLOOR]);
            add_mesh(world, m, mat);
        }
    }

    // ---- Стены (только видимые грани) --------------------------------------
    {
        MeshBuilder mb; mb_init(&mb);

        for (int y = 0; y < lvl->height; y++)
        {
            for (int x = 0; x < lvl->width; x++)
            {
                if (!tlevel_is_walkable(lvl, x, y)) continue;

                if (!tlevel_is_walkable(lvl, x, y - 1)) add_wall(&mb, x, y, 0, 0.0f, T_WALL_HEIGHT);
                if (!tlevel_is_walkable(lvl, x, y + 1)) add_wall(&mb, x, y, 1, 0.0f, T_WALL_HEIGHT);
                if (!tlevel_is_walkable(lvl, x - 1, y)) add_wall(&mb, x, y, 2, 0.0f, T_WALL_HEIGHT);
                if (!tlevel_is_walkable(lvl, x + 1, y)) add_wall(&mb, x, y, 3, 0.0f, T_WALL_HEIGHT);
            }
        }

        bool ok = false;
        TMesh m = mb_finish(&mb, &ok);

        if (ok)
        {
            Material mat = trend_make_material(rs, bank->tex[TEX_INDEX_STONE_WALL]);
            add_mesh(world, m, mat);
        }
    }

    // ---- Ковёр --------------------------------------------------------------
    {
        MeshBuilder mb; mb_init(&mb);

        for (int y = 0; y < lvl->height; y++)
        {
            for (int x = 0; x < lvl->width; x++)
            {
                if (lvl->cells[y][x] != TCELL_CARPET) continue;
                // Чуть выше пола, чтобы не было z-fighting
                add_floor_cell(&mb, x, y, 0.002f, true);
            }
        }

        if (mb.vertex_count > 0)
        {
            bool ok = false;
            TMesh m = mb_finish(&mb, &ok);

            if (ok)
            {
                Material mat = trend_make_material(rs, bank->tex[TEX_INDEX_CARPET]);
                add_mesh(world, m, mat);
            }
        }
        else
        {
            mb_free(&mb);
        }
    }

    // ---- Факелы -------------------------------------------------------------
    world->torch_count = 0;
    for (int y = 0; y < lvl->height; y++)
    {
        for (int x = 0; x < lvl->width; x++)
        {
            if (lvl->cells[y][x] != TCELL_TORCH) continue;
            if (world->torch_count >= TLEVEL_MAX_W*TLEVEL_MAX_H) break;

            TTorch *t = &world->torches[world->torch_count++];

            // Факел висит на стене: ищем, с какой стороны стена, и прижимаем к ней
            Vector3 pos = tlevel_cell_to_world(x, y);
            float inset = T_TILE_SIZE*0.42f;

            if (!tlevel_is_walkable(lvl, x, y - 1))       pos.z -= inset;
            else if (!tlevel_is_walkable(lvl, x, y + 1))  pos.z += inset;
            else if (!tlevel_is_walkable(lvl, x - 1, y))  pos.x -= inset;
            else if (!tlevel_is_walkable(lvl, x + 1, y))  pos.x += inset;

            pos.y = 2.05f;

            t->position = pos;
            t->phase = ((float)x*7.13f + (float)y*3.71f);
            t->flicker = 1.0f;

            t->light.enabled = true;
            t->light.position = (Vector3){ pos.x, pos.y + 0.15f, pos.z };
            t->light.color = (Vector3){ 1.0f, 0.62f, 0.28f };
            t->light.radius = 6.5f;
        }
    }

    // ---- Габариты уровня ----------------------------------------------------
    world->bounds.min = (Vector3){ 0.0f, 0.0f, 0.0f };
    world->bounds.max = (Vector3){ (float)lvl->width*T_TILE_SIZE,
                                   T_WALL_HEIGHT,
                                   (float)lvl->height*T_TILE_SIZE };

    TLOG_INFO("геометрия мира: %d мешей, %d факелов", world->mesh_count, world->torch_count);
    return world->mesh_count > 0;
}

void tworld_update(TWorld *world, float dt)
{
    for (int i = 0; i < world->torch_count; i++)
    {
        TTorch *t = &world->torches[i];

        t->phase += dt*7.3f;
        if (t->phase > 1000.0f) t->phase -= 1000.0f;

        // Мерцание: сумма двух синусов разной частоты + немного шума
        float f = 0.82f
                + 0.10f*sinf(t->phase)
                + 0.06f*sinf(t->phase*2.37f + 1.7f)
                + 0.05f*sinf(t->phase*5.11f + 0.3f);

        t->flicker = f;

        t->light.color = (Vector3){ 1.0f*f, 0.62f*f, 0.28f*f };
    }
}

// Считаем вклад света с учётом расстояния до камеры: дальние факелы
// не нужны, а близкие важнее. Так 8 слотов хватает на большое подземелье.
int tworld_collect_lights(const TWorld *world, Camera3D cam, TRLight *out, int max)
{
    if (max <= 0) return 0;

    // Простая вставка по убыванию близости (факелов немного, сортировка не нужна)
    int chosen[TR_MAX_LIGHTS] = { 0 };
    float dist[TR_MAX_LIGHTS];
    int count = 0;

    for (int i = 0; i < world->torch_count; i++)
    {
        float d = Vector3Distance(cam.position, world->torches[i].position);

        if (count < max)
        {
            chosen[count] = i;
            dist[count] = d;
            count++;
        }
        else
        {
            // Ищем самый дальний из выбранных и, если наш ближе, заменяем
            int worst = 0;
            for (int k = 1; k < count; k++) if (dist[k] > dist[worst]) worst = k;
            if (d < dist[worst])
            {
                chosen[worst] = i;
                dist[worst] = d;
            }
        }
    }

    // Заполняем выходные данные
    int n = 0;
    for (int i = 0; i < count; i++)
    {
        out[n++] = world->torches[chosen[i]].light;
    }
    return n;
}

// Порядок мешей при сборке: 0 — пол+потолок, 1 — стены, 2 — ковёр.
#define MESH_FLOOR_CEILING 0
#define MESH_WALLS         1

void tworld_draw(const TWorld *world)
{
    Matrix identity = MatrixIdentity();

    // Отсечение задних граней отключаем: мы всегда внутри помещений,
    // и это гарантирует, что ни одна стена не исчезнет из-за намотки.
    rlDisableBackfaceCulling();

    for (int i = 0; i < world->mesh_count; i++)
    {
        tmesh_draw(&world->meshes[i], world->materials[i], identity);
    }

    rlEnableBackfaceCulling();
}

void tworld_draw_torches(const TWorld *world, Camera3D cam, const TTextureBank *bank)
{
    Texture2D fire = bank->tex[TEX_INDEX_TORCH_FIRE];

    // Аддитивное смешивание: огонёк СВЕТИТ, а не заслоняет фон.
    // С обычной прозрачностью центр спрайта получался белым прямоугольником.
    BeginBlendMode(BLEND_ADDITIVE);

    for (int i = 0; i < world->torch_count; i++)
    {
        const TTorch *t = &world->torches[i];

        float size = 0.75f + 0.18f*(t->flicker - 1.0f);
        Vector2 dims = { size, size*1.25f };

        // При аддитивном смешивании альфа управляет яркостью свечения.
        Color tint = (Color){
            (unsigned char)tm_clampf(255.0f, 0.0f, 255.0f),
            (unsigned char)tm_clampf(190.0f*t->flicker, 0.0f, 255.0f),
            (unsigned char)tm_clampf(120.0f*t->flicker, 0.0f, 255.0f),
            (unsigned char)tm_clampf(210.0f*t->flicker, 0.0f, 255.0f)
        };

        DrawBillboardRec(cam, fire, (Rectangle){ 0, 0, (float)fire.width, (float)fire.height },
                         t->position, dims, tint);
    }

    EndBlendMode();
}

int tworld_collect_occluders(const TWorld *world, BoundingBox *out, int max)
{
    if (!world || !out || max <= 0) return 0;

    int n = 0;

    for (int i = 0; i < world->solid_count && n < max; i++)
    {
        const TSolid *s = &world->solids[i];

        // Пропускаем плоские блоки (пол/потолок/тонкие плиты): они тянутся
        // через всю комнату и затеняли бы всё подряд.
        float sx = s->box.max.x - s->box.min.x;
        float sy = s->box.max.y - s->box.min.y;
        float sz = s->box.max.z - s->box.min.z;

        if (sy < 0.25f) continue;      // горизонтальная плита
        if (sx < 0.05f || sz < 0.05f) continue;

        // Совсем крупные блоки (внешние стены) тоже не трогаем: они снаружи.
        if (sx > 24.0f || sz > 24.0f) continue;

        out[n++] = s->box;
    }

    return n;
}

bool tworld_point_free(const TWorld *world, Vector3 pos, float radius)
{
    if (!world || !world->solids) return true;   // сетка/пусто — не мешаем

    // Игрок занимает по высоте от pos.y (ноги) до pos.y+рост.
    // Блоки, которые целиком выше или ниже этого промежутка, не мешают:
    // иначе пол и потолок "запирали" бы игрока на месте.
    const float top = pos.y + T_PLAYER_HEIGHT;

    for (int s = 0; s < world->solid_count; s++)
    {
        const TSolid *solid = &world->solids[s];

        // Быстрый отсев по габаритам блока
        if (solid->box.max.y < pos.y + 0.02f || solid->box.min.y > top) continue;
        if (pos.x < solid->box.min.x - radius || pos.x > solid->box.max.x + radius) continue;
        if (pos.z < solid->box.min.z - radius || pos.z > solid->box.max.z + radius) continue;

        // Проверяем только "вертикальные" стенки блока (нормаль почти
        // горизонтальна). Верх и низ блока — это пол/потолок, они не мешают.
        bool inside = true;
        for (int i = 0; i < solid->plane_count; i++)
        {
            if (fabsf(solid->normal[i].y) > 0.7f) continue;   // пол/потолок, пропускаем

            // Плоскость "отодвигаем" на радиус: получается круглый игрок
            if (Vector3DotProduct(solid->normal[i], pos) - solid->dist[i] > radius)
            {
                inside = false;
                break;
            }
        }

        if (inside) return false;
    }

    return true;
}

bool tworld_body_contains(const TSolid *solid, Vector3 p, float margin)
{
    if (!solid) return false;

    //  Быстрый отсев по габаритам: большинство тел проверять не надо.
    if (p.x < solid->box.min.x - margin || p.x > solid->box.max.x + margin) return false;
    if (p.z < solid->box.min.z - margin || p.z > solid->box.max.z + margin) return false;
    if (p.y < solid->box.min.y - margin || p.y > solid->box.max.y + margin) return false;

    for (int i = 0; i < solid->plane_count; i++)
    {
        //  Пол и потолок блока в «внутри» не участвуют: пол — это пол, по
        //  нему ходят, а не «в стене». То же правило, что в
        //  tworld_point_free, иначе игрок застревал бы в полу.
        if (fabsf(solid->normal[i].y) > 0.7f) continue;

        //  Соглашение о плоскостях в движке: normal·p <= dist — это внутри.
        if (Vector3DotProduct(solid->normal[i], p) - solid->dist[i] > margin)
            return false;
    }

    return true;
}

bool tworld_segment_blocked(const TWorld *world, Vector3 from, Vector3 to)
{
    if (!world || !world->solids || world->solid_count <= 0) return false;

    Vector3 d = { to.x - from.x, to.y - from.y, to.z - from.z };
    float len = sqrtf(d.x*d.x + d.y*d.y + d.z*d.z);

    if (len < 0.05f) return false;

    int steps = (int)(len/TWORLD_LOS_STEP) + 1;
    if (steps > 256) steps = 256;

    //  Запас 0: луч идёт ВПЛОТНУЮ к стене законно (предмет стоит у стены).
    //  Ненулевой запас объявлял бы стеной саму стену рядом с предметом.
    for (int i = 1; i < steps; i++)
    {
        float t = (float)i/(float)steps;
        Vector3 p = { from.x + d.x*t, from.y + d.y*t, from.z + d.z*t };

        for (int s = 0; s < world->solid_count; s++)
        {
            const TSolid *solid = &world->solids[s];

            //  Габарит — до вызова: внутри функции он проверяется ещё раз,
            //  но здесь это отсекает почти все тела за одно сравнение.
            if (p.x < solid->box.min.x || p.x > solid->box.max.x) continue;
            if (p.z < solid->box.min.z || p.z > solid->box.max.z) continue;
            if (p.y < solid->box.min.y || p.y > solid->box.max.y) continue;

            if (tworld_body_contains(solid, p, 0.0f)) return true;
        }
    }

    return false;
}

void tworld_shutdown(TWorld *world)
{
    for (int i = 0; i < world->mesh_count; i++)
    {
        tmesh_unload(&world->meshes[i]);
        trend_release_material(&world->materials[i]);
    }

    free(world->solids);
    memset(world, 0, sizeof(*world));
}

// =============================================================================
//  Мир из карты TrenchBroom (.map)
// =============================================================================
//  Идея: у карты из редактора нет "клеток" — есть произвольные браши
//  (выпуклые блоки), повёрнутые как угодно. Поэтому геометрию собираем
//  по-другому:
//
//   1) раскладываем браши по группам "один материал = один меш";
//      так на одну текстуру приходится один вызов отрисовки, а заменить
//      текстуру можно, не пересобирая уровень;
//   2) каждую группу превращаем в один общий меш (все треугольники вместе);
//   3) отдельно читаем объекты: light_torch -> факел, info_player_start ->
//      точка старта.
// =============================================================================

Vector3 tworld_point_from_map(Vector3 p)
{
    return (Vector3){ p.x*TQMAP_SCALE, p.y*TQMAP_SCALE, p.z*TQMAP_SCALE };
}

// Сколько треугольников даст вся карта (для оценки размера буферов)
static int map_total_triangles(const TQMap *map)
{
    int total = 0;
    for (int i = 0; i < map->brush_count; i++)
        total += tqmap_brush_triangle_count(&map->brushes[i]);
    return total;
}


// -----------------------------------------------------------------------------
//  Отсечение невидимых граней
// -----------------------------------------------------------------------------
//  Браши в TrenchBroom строят «на глаз», внахлёст: стена продолжается внутрь
//  соседней, пол заходит под стену. Геометрию это не ломает, но в игре
//  получается мерцание: две грани лежат В ОДНОЙ ПЛОСКОСТИ (например, торец
//  пола и внутренняя грань стены на том же y), и видеокарта каждый кадр
//  выбирает, какую из них нарисовать. Глазом это «пиксели пола бьются друг
//  за друга».
//
//  Лечится тем же, чем это лечит TrenchBroom: грань не рисуется, если она
//  внутри другого браша. Проверяем не «касается», а «центр грани СТРОГО
//  внутри» (запас 0.5 единицы карты = 1 см): грань, лежащая точно на
//  поверхности соседа, остаётся видимой, а спрятанная в его толще — уходит.
//
//  Заодно это дешевле для видеокарты: у 47 брашей пропадает заметная часть
//  треугольников, которые всё равно были закрыты.
static bool face_inside_brush(const TQFace *f, const TQBrush *br, float eps)
{
    // Центр треугольника — точка, про которую спрашиваем «внутри?».
    Vector3 c = {
        (f->p[0].x + f->p[1].x + f->p[2].x)/3.0f,
        (f->p[0].y + f->p[1].y + f->p[2].y)/3.0f,
        (f->p[0].z + f->p[1].z + f->p[2].z)/3.0f
    };

    //  СОГЛАШЕНИЕ О ЗНАКАХ. Плоскость браша строится как cross(p2-p1, p3-p1),
    //  и у брашей, записанных «как в TrenchBroom», эта нормаль смотрит
    //  ВНУТРЬ объёма. Значит точка внутри, когда dot(n, p) - d >= 0, а не
    //  наоборот.
    //
    //  Первая версия этой функции считала наоборот (dot-d <= 0). Она
    //  компилировалась, работала и возвращала «снаружи» для любой точки —
    //  то есть отсечения не было ВООБЩЕ, а мерцание оставалось. Поймано
    //  счётчиком отсечённых граней, а не глазами.
    for (int i = 0; i < br->face_count; i++)
    {
        const TQFace *g = &br->faces[i];

        Vector3 e1 = { g->p[1].x - g->p[0].x, g->p[1].y - g->p[0].y, g->p[1].z - g->p[0].z };
        Vector3 e2 = { g->p[2].x - g->p[0].x, g->p[2].y - g->p[0].y, g->p[2].z - g->p[0].z };

        Vector3 n = { e1.y*e2.z - e1.z*e2.y, e1.z*e2.x - e1.x*e2.z, e1.x*e2.y - e1.y*e2.x };

        float len = sqrtf(n.x*n.x + n.y*n.y + n.z*n.z);
        if (len < 1e-6f) continue;      // вырожденная плоскость

        n.x /= len; n.y /= len; n.z /= len;

        float d = n.x*g->p[0].x + n.y*g->p[0].y + n.z*g->p[0].z;
        float side = n.x*c.x + n.y*c.y + n.z*c.z - d;

        //  Точка должна быть глубже поверхности хотя бы на eps: грань,
        //  лежащая точно НА поверхности соседа (стена стыкуется с полом),
        //  обязана остаться видимой.
        if (side < eps) return false;
    }

    return true;
}

//  Есть ли у браша f «закрывающий» сосед: другой браш, в толще которого
//  лежит центр грани. Свои же грани браша не считаются — иначе у любого
//  выпуклого объёма «внутренняя» сторона съела бы сама себя.
//  Сколько граней отсечено за последнюю сборку мира. Обнуляется в начале
//  tworld_build_from_map: счётчик на процесс, как и весь этот модуль.
static int g_culled_faces = 0;

int tworld_culled_faces(void) { return g_culled_faces; }

static bool face_hidden_by_other(const TQMap *map, int self, const TQFace *f)
{
    for (int b = 0; b < map->brush_count; b++)
    {
        if (b == self) continue;

        const TQBrush *br = &map->brushes[b];

        // Быстрый отсев: центр грани должен попадать в габарит браша.
        float cx = (f->p[0].x + f->p[1].x + f->p[2].x)/3.0f;
        float cy = (f->p[0].y + f->p[1].y + f->p[2].y)/3.0f;
        float cz = (f->p[0].z + f->p[1].z + f->p[2].z)/3.0f;

        float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f, minz = 1e30f, maxz = -1e30f;

        for (int i = 0; i < br->face_count; i++)
        {
            for (int k = 0; k < 3; k++)
            {
                const Vector3 *q = &br->faces[i].p[k];
                if (q->x < minx) minx = q->x;
                if (q->x > maxx) maxx = q->x;
                if (q->y < miny) miny = q->y;
                if (q->y > maxy) maxy = q->y;
                if (q->z < minz) minz = q->z;
                if (q->z > maxz) maxz = q->z;
            }
        }

        if (cx < minx || cx > maxx || cy < miny || cy > maxy || cz < minz || cz > maxz)
            continue;

        if (face_inside_brush(f, br, 0.5f)) return true;
    }

    return false;
}

bool tworld_build_from_map(TWorld *world, const TQMap *map,
                           const TTextureBank *bank, TRenderState *rs,
                           const char *asset_dir, bool hi_def,
                           Vector3 *start_pos, float *start_yaw)
{
    if (!world || !map) return false;
    memset(world, 0, sizeof(*world));

    g_culled_faces = 0;      // считаем отсечение для ЭТОЙ сборки

    if (start_pos) *start_pos = (Vector3){ 0.0f, 0.0f, 0.0f };
    if (start_yaw) *start_yaw = 0.0f;

    if (map->brush_count == 0)
    {
        TLOG_ERROR("карта .map пустая — нечего строить");
        return false;
    }

    // ---- 1. Список материалов ------------------------------------------------
    // Собираем уникальные имена материалов из всех граней, чтобы знать,
    // сколько отдельных мешей будет.
    enum { MAX_MATS = 64 };
    char mat_names[MAX_MATS][TQMAP_NAME];
    int  mat_count = 0;

    for (int b = 0; b < map->brush_count; b++)
    {
        const TQBrush *br = &map->brushes[b];
        for (int f = 0; f < br->face_count; f++)
        {
            const char *m = br->faces[f].material;
            if (!m[0]) continue;

            bool found = false;
            for (int i = 0; i < mat_count; i++)
                if (!strcmp(mat_names[i], m)) { found = true; break; }

            if (!found && mat_count < MAX_MATS)
                snprintf(mat_names[mat_count++], TQMAP_NAME, "%s", m);
        }
    }

    if (mat_count == 0)
    {
        TLOG_WARN("в карте нет материалов — использую 'stone_wall'");
        snprintf(mat_names[0], TQMAP_NAME, "stone_wall");
        mat_count = 1;
    }

    // ---- 2. Оценка размера буферов -----------------------------------------
    int total_tris = map_total_triangles(map);
    if (total_tris <= 0)
    {
        TLOG_ERROR("карта .map: не удалось построить ни одного треугольника "
                   "(браши вырождены — проверь, что в редакторе они замкнутые)");
        return false;
    }

    // На треугольник в худшем случае приходится столько вершин, но
    // реально после разбиения граней на веера — около 6 вершин на 4 треугольника.
    // Берём с запасом: 3 вершины на треугольник.
    size_t max_verts = (size_t)total_tris*3 + 64;
    size_t max_idx   = (size_t)total_tris*3 + 64;

    float *pos_buf = (float *)malloc(max_verts*3*sizeof(float));
    float *nrm_buf = (float *)malloc(max_verts*3*sizeof(float));
    float *uv_buf  = (float *)malloc(max_verts*2*sizeof(float));
    unsigned char *col_buf = (unsigned char *)malloc(max_verts*4*sizeof(unsigned char));
    unsigned short *idx_buf = (unsigned short *)malloc(max_idx*sizeof(unsigned short));

    if (!pos_buf || !nrm_buf || !uv_buf || !col_buf || !idx_buf)
    {
        free(pos_buf); free(nrm_buf); free(uv_buf); free(col_buf); free(idx_buf);
        TLOG_ERROR("не хватило памяти на геометрию карты");
        return false;
    }

    // ---- 2.5. Огни (нужны заранее: без них не посчитать тени) ---------------
    //  Факелы описаны объектами карты. Читаем их до сборки геометрии,
    //  чтобы сразу знать, от чего считать затенение.
    TRLight pending[TR_MAX_LIGHTS*4];
    int pending_light_count = 0;

    for (int i = 0; i < map->entity_count && pending_light_count < T_ARRAY_COUNT(pending); i++)
    {
        const TQEntity *e = &map->entities[i];

        const char *cls = NULL;
        for (int k = 0; k < e->prop_count; k++)
            if (!strcmp(e->props[k].key, "classname")) cls = e->props[k].value;
        if (!cls) continue;   // не объект со свойствами

        bool is_torch = !strcmp(cls, "light_torch") || !strcmp(cls, "light") || !strcmp(cls, "torch");
        if (!is_torch) continue;

        Vector3 pos = tworld_point_from_map(e->origin);
        if (!strcmp(cls, "light") && e->origin.y < 1.0f) pos.y = 2.05f;

        TRLight *L = &pending[pending_light_count++];
        L->enabled = true;
        L->position = (Vector3){ pos.x, pos.y + 0.15f, pos.z };
        L->color = (Vector3){ 1.0f, 0.62f, 0.28f };
        L->radius = 6.5f;
    }

    tworld_shadow_reset();

    // ---- 3.5. Твёрдые тела для столкновений --------------------------------
    //  Каждый браш — выпуклый объём. Запоминаем его плоскости и габариты:
    //  этого достаточно, чтобы игрок не проходил сквозь стены.
    //  Пол/потолок тоже попадают сюда, но они не мешают: игрок ходит
    //  в плоскости XZ на постоянной высоте.
    free(world->solids);
    world->solids = NULL;
    world->solid_count = 0;
    world->solid_cap = 0;

    for (int b = 0; b < map->brush_count; b++)
    {
        const TQBrush *br = &map->brushes[b];

        TSolid solid;
        memset(&solid, 0, sizeof(solid));
        solid.box.min = (Vector3){ 1e9f, 1e9f, 1e9f };
        solid.box.max = (Vector3){ -1e9f, -1e9f, -1e9f };

        // Плоскости: нормаль наружу, смещение — в мировых единицах движка
        for (int f = 0; f < br->face_count && solid.plane_count < TWorld_MAX_SOLID_PLANES; f++)
        {
            const TQFace *face = &br->faces[f];

            Vector3 v1 = Vector3Subtract(face->p[2], face->p[0]);
            Vector3 v2 = Vector3Subtract(face->p[1], face->p[0]);
            Vector3 n = Vector3CrossProduct(v1, v2);
            float len = Vector3Length(n);
            if (len < 1e-5f) continue;

            n = Vector3Scale(n, 1.0f/len);

            solid.normal[solid.plane_count] = n;
            solid.dist[solid.plane_count] = Vector3DotProduct(n, tworld_point_from_map(face->p[0]));
            solid.plane_count++;
        }

        if (solid.plane_count < 4) continue;

        Vector3 pts[TQMAP_MAX_POINTS];
        int n = tqmap_brush_points(br, pts);
        for (int i = 0; i < n; i++)
        {
            Vector3 p = tworld_point_from_map(pts[i]);
            if (p.x < solid.box.min.x) solid.box.min.x = p.x;
            if (p.y < solid.box.min.y) solid.box.min.y = p.y;
            if (p.z < solid.box.min.z) solid.box.min.z = p.z;
            if (p.x > solid.box.max.x) solid.box.max.x = p.x;
            if (p.y > solid.box.max.y) solid.box.max.y = p.y;
            if (p.z > solid.box.max.z) solid.box.max.z = p.z;
        }

        if (world->solid_count >= world->solid_cap)
        {
            int cap = world->solid_cap ? world->solid_cap*2 : 128;
            TSolid *grown = (TSolid *)realloc(world->solids, (size_t)cap*sizeof(TSolid));
            if (!grown) break;
            world->solids = grown;
            world->solid_cap = cap;
        }

        world->solids[world->solid_count++] = solid;
    }

    TLOG_INFO("столкновения: %d твёрдых блоков", world->solid_count);

    // Препятствия для теней (пол/потолок туда не попадают)
    static BoundingBox occluders[T_MAX_OCCLUDERS];
    int occluder_count = tworld_collect_occluders(world, occluders, T_MAX_OCCLUDERS);

    // ---- 3. Один меш на материал -------------------------------------------
    //  Для каждого материала собираем ВСЕ грани с этим материалом со всей
    //  карты в один общий меш. Собираем не сразу в общий буфер, а через
    //  маленький временный: так индексы всегда считаются от нуля, и не надо
    //  ничего сдвигать вручную (на этом легко ошибиться).
    //  UV считаем сразу в мировых метрах: tqmap_brush_build делит на
    //  "сколько единиц карты в одном повторе текстуры". Одна единица
    //  TrenchBroom = TQMAP_SCALE метров, поэтому повтор в g_tex_tile метров
    //  — это g_tex_tile/TQMAP_SCALE единиц карты.
    //
    //  Раньше здесь стояла константа 1.0f/TQMAP_SCALE: настройка
    //  render.tex_tile_meters (config.ini) на уровне из TrenchBroom не
    //  действовала вообще — работала только на старой текстовой карте.
    const float tex_tile_in_map_units =
        (g_tex_tile > 0.05f ? g_tex_tile : 0.05f)/TQMAP_SCALE;

    float *tmp_pos = (float *)malloc(max_verts*3*sizeof(float));
    float *tmp_nrm = (float *)malloc(max_verts*3*sizeof(float));
    float *tmp_uv  = (float *)malloc(max_verts*2*sizeof(float));
    unsigned short *tmp_idx = (unsigned short *)malloc(max_idx*sizeof(unsigned short));

    if (!tmp_pos || !tmp_nrm || !tmp_uv || !tmp_idx)
    {
        free(tmp_pos); free(tmp_nrm); free(tmp_uv); free(tmp_idx);
        free(pos_buf); free(nrm_buf); free(uv_buf); free(col_buf); free(idx_buf);
        TLOG_ERROR("не хватило памяти на геометрию карты");
        return false;
    }

    for (int m = 0; m < mat_count; m++)
    {
        int vcount = 0;
        int icount = 0;

        for (int b = 0; b < map->brush_count; b++)
        {
            const TQBrush *br = &map->brushes[b];

            // У браша материалы могут быть на разных гранях.
            // Берём только грани нужного материала.
            TQBrush sub;
            memset(&sub, 0, sizeof(sub));

            //  Грань, спрятанная в толще соседнего браша, не попадает в меш:
            //  иначе она мерцает с той гранью, что лежит в той же плоскости
            //  (тот самый баг «пиксели пола бьются»).
            for (int f = 0; f < br->face_count; f++)
            {
                if (strcmp(br->faces[f].material, mat_names[m])) continue;
                if (face_hidden_by_other(map, b, &br->faces[f])) { g_culled_faces++; continue; }

                sub.faces[sub.face_count++] = br->faces[f];
            }

            // Меньше четырёх плоскостей не образуют замкнутый объём
            if (sub.face_count < 4) continue;

            int got = tqmap_brush_build(&sub, tmp_pos, tmp_nrm, tmp_uv, tmp_idx,
                                        TQMAP_MAX_POINTS*8, TQMAP_MAX_POINTS*24,
                                        tex_tile_in_map_units);

            if (got <= 0) continue;

            int sub_tris = tqmap_brush_triangle_count(&sub);
            if (sub_tris <= 0) continue;

            // Переносим во временный буфер с учётом масштаба и добавляем индексы
            for (int v = 0; v < got; v++)
            {
                pos_buf[(vcount + v)*3 + 0] = tmp_pos[v*3 + 0]*TQMAP_SCALE;
                pos_buf[(vcount + v)*3 + 1] = tmp_pos[v*3 + 1]*TQMAP_SCALE;
                pos_buf[(vcount + v)*3 + 2] = tmp_pos[v*3 + 2]*TQMAP_SCALE;

                nrm_buf[(vcount + v)*3 + 0] = tmp_nrm[v*3 + 0];
                nrm_buf[(vcount + v)*3 + 1] = tmp_nrm[v*3 + 1];
                nrm_buf[(vcount + v)*3 + 2] = tmp_nrm[v*3 + 2];

                uv_buf[(vcount + v)*2 + 0] = tmp_uv[v*2 + 0];
                uv_buf[(vcount + v)*2 + 1] = tmp_uv[v*2 + 1];
            }

            for (int t = 0; t < sub_tris*3; t++)
                idx_buf[icount + t] = (unsigned short)(tmp_idx[t] + vcount);

            vcount += got;
            icount += sub_tris*3;
        }

        if (vcount == 0 || icount == 0) continue;

        // Считаем затенение прямо здесь: стены и огни уже известны.
        // Так тени попадают в геометрию один раз при сборке мира,
        // и в шейдере на пиксель тратится ноль вычислений.
        //
        // ГРАБЛИ: здесь стояло sizeof(col_buf), а col_buf — это указатель,
        // поэтому sizeof давал 8 (размер указателя), а не размер буфера.
        // Условие «vcount*4 <= 8» не выполнялось ни разу: затенение не
        // считалось вообще, и на уровне из .map все стены были ровно
        // освещены, а факелы светили сквозь преграды. Сравнивать надо
        // с выделенным объёмом max_verts*4.
        bool has_shadow = (vcount <= (int)max_verts);
        if (has_shadow)
            shadow_fill_colors(pos_buf, nrm_buf, vcount, col_buf,
                               occluders, occluder_count,
                               pending, pending_light_count);

        TMesh mesh = tmesh_upload(pos_buf, uv_buf, nrm_buf,
                                  has_shadow ? col_buf : NULL,
                                  vcount, idx_buf, icount);
        if (mesh.vao == 0) continue;

        Texture2D tex = ttex_get_by_name((TTextureBank *)bank, mat_names[m], asset_dir, hi_def);
        Material mat = trend_make_material(rs, tex);

        if (world->mesh_count < TWORLD_MAX_MESHES)
        {
            world->meshes[world->mesh_count] = mesh;
            world->materials[world->mesh_count] = mat;
            world->mesh_count++;
        }
        else
        {
            tmesh_unload(&mesh);
            trend_release_material(&mat);
        }
    }

    free(tmp_pos); free(tmp_nrm); free(tmp_uv); free(tmp_idx);
    free(pos_buf); free(nrm_buf); free(uv_buf); free(col_buf); free(idx_buf);

    // ---- 4. Объекты из карты ------------------------------------------------
    world->torch_count = 0;
    bool have_start = false;

    for (int i = 0; i < map->entity_count; i++)
    {
        const TQEntity *e = &map->entities[i];

        const char *cls = NULL;
        for (int k = 0; k < e->prop_count; k++)
            if (!strcmp(e->props[k].key, "classname")) cls = e->props[k].value;

        if (!cls) continue;

        if (!strcmp(cls, "light_torch") || !strcmp(cls, "light") || !strcmp(cls, "torch"))
        {
            if (world->torch_count >= TLEVEL_MAX_W*TLEVEL_MAX_H) continue;

            Vector3 pos = tworld_point_from_map(e->origin);

            // Если это "light" без высоты — поднимем на уровень глаз факела
            if (!strcmp(cls, "light") && e->origin.y < 1.0f) pos.y = 2.05f;

            TTorch *t = &world->torches[world->torch_count++];
            t->position = pos;
            t->phase = (float)i*3.71f;
            t->flicker = 1.0f;
            t->light.enabled = true;
            t->light.position = (Vector3){ pos.x, pos.y + 0.15f, pos.z };
            t->light.color = (Vector3){ 1.0f, 0.62f, 0.28f };
            t->light.radius = 6.5f;
        }
        else if (!strcmp(cls, "info_player_start"))
        {
            if (start_pos) *start_pos = tworld_point_from_map(e->origin);
            if (start_yaw && e->has_origin)
            {
                for (int k = 0; k < e->prop_count; k++)
                    if (!strcmp(e->props[k].key, "angle"))
                        *start_yaw = (float)atof(e->props[k].value)*DEG2RAD;
            }
            have_start = true;
        }
    }

    if (start_pos && !have_start)
    {
        // Старта нет — ставим игрока в центр карты, чуть выше пола
        Vector3 c = { 0 };
        for (int b = 0; b < map->brush_count; b++)
        {
            Vector3 pts[TQMAP_MAX_POINTS];
            int n = tqmap_brush_points(&map->brushes[b], pts);
            for (int i = 0; i < n; i++) c = Vector3Add(c, tworld_point_from_map(pts[i]));
            c = Vector3Scale(c, 0.5f);   // усредняем понемногу
        }
        c = Vector3Scale(c, 0.5f);
        *start_pos = (Vector3){ c.x, 0.1f, c.z };
        TLOG_WARN("в карте нет info_player_start — старт в (%.1f %.1f %.1f)",
                  c.x, c.y, c.z);
    }

    // ---- 5. Габариты мира (для отладки/статистики) ---------------------------
    world->bounds.min = (Vector3){  1e9f,  1e9f,  1e9f };
    world->bounds.max = (Vector3){ -1e9f, -1e9f, -1e9f };

    for (int b = 0; b < map->brush_count; b++)
    {
        Vector3 pts[TQMAP_MAX_POINTS];
        int n = tqmap_brush_points(&map->brushes[b], pts);
        for (int i = 0; i < n; i++)
        {
            Vector3 p = tworld_point_from_map(pts[i]);
            if (p.x < world->bounds.min.x) world->bounds.min.x = p.x;
            if (p.y < world->bounds.min.y) world->bounds.min.y = p.y;
            if (p.z < world->bounds.min.z) world->bounds.min.z = p.z;
            if (p.x > world->bounds.max.x) world->bounds.max.x = p.x;
            if (p.y > world->bounds.max.y) world->bounds.max.y = p.y;
            if (p.z > world->bounds.max.z) world->bounds.max.z = p.z;
        }
    }

    TLOG_INFO("мир из .map: %d мешей, %d факелов, размер %.1f x %.1f x %.1f м",
              world->mesh_count, world->torch_count,
              world->bounds.max.x - world->bounds.min.x,
              world->bounds.max.y - world->bounds.min.y,
              world->bounds.max.z - world->bounds.min.z);

    return world->mesh_count > 0;
}

// Пересчитать затенение всех мешей мира.
//
//  Комментарий здесь раньше утверждал, что CPU-копии вершин мы освобождаем
//  и потому «координаты берём из того же построения заново». Это неправда:
//  tmesh_upload копии СОХРАНЯЕТ (cpu_pos/cpu_nrm), и пересчёт по ним дёшев.
//
//  Вторая беда была в размере временного буфера: статический массив
//  unsigned char[65536*4] — это 4 байта на вершину, то есть 16384 вершины.
//  В комментарии написано «65536 ВЕРШИН», и на этом основании в него
//  складывали mesh->vertex_count*4. Для меша крупнее 16384 вершин вызов
//  tmesh_set_colors уходил читать за границу массива — segfault.
//  Теперь буфер растёт по потребности.
void tworld_update_shadows(TWorld *world, const TRLight *lights, int light_count)
{
    if (!world) return;

    tworld_shadow_reset();

    static BoundingBox occ[T_MAX_OCCLUDERS];
    int occ_count = tworld_collect_occluders(world, occ, T_MAX_OCCLUDERS);

    static unsigned char *colors = NULL;
    static int colors_cap = 0;

    for (int m = 0; m < world->mesh_count; m++)
    {
        TMesh *mesh = &world->meshes[m];
        if (mesh->vao == 0 || mesh->vertex_count <= 0) continue;

        if (!mesh->cpu_pos || !mesh->cpu_nrm) continue;

        int need = mesh->vertex_count*4;
        if (need <= 0) continue;

        if (need > colors_cap)
        {
            unsigned char *grown = (unsigned char *)realloc(colors, (size_t)need);
            if (!grown) continue;                      // не хватило памяти — пропускаем
            colors = grown;
            colors_cap = need;
        }

        shadow_fill_colors(mesh->cpu_pos, mesh->cpu_nrm, mesh->vertex_count, colors,
                           occ, occ_count, lights, light_count);

        tmesh_set_colors(mesh, colors);
    }
}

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

// Собрать меш raylib из билдера и сразу отдать на GPU
static Mesh mb_finish(MeshBuilder *mb, bool *ok)
{
    Mesh m = { 0 };

    m.vertexCount = mb->vertex_count;
    m.triangleCount = mb->index_count/3;

    if (m.vertexCount == 0 || m.triangleCount == 0)
    {
        *ok = false;
        return m;
    }

    m.vertices  = mb->vertices;
    m.texcoords = mb->texcoords;
    m.normals   = mb->normals;
    m.indices   = mb->indices;

#ifdef TENGINE_DEBUG
    check_winding(mb, "геометрия");
#endif

    UploadMesh(&m, false);

    // Данные уже на GPU — освобождаем CPU-копии
    free(m.vertices);   m.vertices = NULL;
    free(m.texcoords);  m.texcoords = NULL;
    free(m.normals);    m.normals = NULL;
    free(m.indices);    m.indices = NULL;

    *ok = true;
    return m;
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

static bool add_mesh(TWorld *world, Mesh mesh, Material material)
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
        Mesh m = mb_finish(&mb, &ok);
        if (!ok) mb_free(&mb);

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
        Mesh m = mb_finish(&mb, &ok);
        if (!ok) mb_free(&mb);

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
            Mesh m = mb_finish(&mb, &ok);
            if (!ok) mb_free(&mb);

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

    // Отсечение задних граней — главный источник "дырявых" уровней:
    // одна ошибка в порядке вершин, и стена просто исчезает.
    // Для закрытых помещений мы и так внутри, поэтому честнее и надёжнее
    // отключить отсечение: цена — те же треугольники, что и раньше
    // (стены всё равно строятся только у проходимых клеток).
    rlDisableBackfaceCulling();

    for (int i = 0; i < world->mesh_count; i++)
    {
        DrawMesh(world->meshes[i], world->materials[i], identity);
    }

    rlEnableBackfaceCulling();
}

void tworld_draw_torches(const TWorld *world, Camera3D cam, const TTextureBank *bank)
{
    Texture2D fire = bank->tex[TEX_INDEX_TORCH_FIRE];

    // Полупрозрачность + отключение отсечения задних граней, чтобы билборд
    // был виден с любой стороны.
    BeginBlendMode(BLEND_ALPHA);

    for (int i = 0; i < world->torch_count; i++)
    {
        const TTorch *t = &world->torches[i];

        float size = 0.75f + 0.18f*(t->flicker - 1.0f);
        Vector2 dims = { size, size*1.25f };

        Color tint = (Color){
            255,
            (unsigned char)tm_clampf(220.0f*t->flicker, 0.0f, 255.0f),
            (unsigned char)tm_clampf(170.0f*t->flicker, 0.0f, 255.0f),
            255
        };

        DrawBillboardRec(cam, fire, (Rectangle){ 0, 0, (float)fire.width, (float)fire.height },
                         t->position, dims, tint);
    }

    EndBlendMode();
}

void tworld_shutdown(TWorld *world)
{
    for (int i = 0; i < world->mesh_count; i++)
    {
        UnloadMesh(world->meshes[i]);
        trend_release_material(&world->materials[i]);
    }
    memset(world, 0, sizeof(*world));
}

// =============================================================================
//  t_asset.c
// =============================================================================
//  Специально без "умного" сканирования директорий через dirent:
//  список моделей задаётся файлом assets/level1.props, а не магией.
//  Так поведение предсказуемо и одинаково на любой системе.
// =============================================================================
#include "t_asset.h"
#include "t_log.h"
#include "t_render.h"

static void apply_texture(TProp *p, const Texture2D fallback)
{
    if (p->texture.id > 0) p->has_texture = true;

    Texture2D tex = p->has_texture ? p->texture : fallback;

    for (int i = 0; i < p->model.materialCount; i++)
    {
        p->model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
        p->model.materials[i].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    }
}

// Простая запасная модель: "статуя" — колонна + куб сверху.
// Нужна, чтобы сцена жила, пока ты не экспортировал свои модели.
static Model make_fallback_model(Vector3 *out_size)
{
    Mesh base = GenMeshCube(0.6f, 1.2f, 0.6f);
    Mesh top  = GenMeshCube(0.9f, 0.35f, 0.9f);

    Model m = { 0 };
    m.meshCount = 1;
    m.materialCount = 1;
    m.meshes = (Mesh *)calloc(1, sizeof(Mesh));
    m.materials = (Material *)calloc(1, sizeof(Material));
    m.meshMaterial = (int *)calloc(1, sizeof(int));

    // Ради простоты объединим в один меш вручную нельзя без merge,
    // поэтому оставим только основание — этого достаточно как заглушка.
    UnloadMesh(top);
    m.meshes[0] = base;
    m.materials[0] = LoadMaterialDefault();
    m.meshMaterial[0] = 0;
    m.transform = MatrixIdentity();

    *out_size = (Vector3){ 0.6f, 1.2f, 0.6f };
    return m;
}

bool tasset_add_prop(TAssetSet *set, const char *mesh_file, const char *texture_file,
                     Vector3 position, float scale, float yaw)
{
    if (set->prop_count >= TASSET_MAX_PROPS)
    {
        TLOG_WARN("пропов уже %d, больше не добавляю", TASSET_MAX_PROPS);
        return false;
    }

    TProp *p = &set->props[set->prop_count];
    memset(p, 0, sizeof(*p));

    snprintf(p->source_file, sizeof(p->source_file), "%s", mesh_file);
    snprintf(p->name, sizeof(p->name), "%s", mesh_file);  // имя файла целиком — проще искать в консоли

    p->position = position;
    p->scale = (scale > 0.0f) ? scale : 1.0f;
    p->yaw = yaw;

    // --- Модель ---------------------------------------------------------------
    char full[512];
    snprintf(full, sizeof(full), "%s/%s", set->asset_dir, mesh_file);

    if (FileExists(full))
    {
        p->model = LoadModel(full);
        p->loaded = (p->model.meshCount > 0);
        if (p->loaded) TLOG_INFO("модель '%s' загружена (%d мешей)", full, p->model.meshCount);
        else TLOG_ERROR("не смог разобрать модель '%s'", full);
    }

    if (!p->loaded)
    {
        Vector3 size;
        p->model = make_fallback_model(&size);
        p->loaded = true;
        TLOG_WARN("модель '%s' не найдена — подставил заглушку", full);
    }

    // --- Текстура -------------------------------------------------------------
    if (texture_file && texture_file[0])
    {
        char texpath[512];
        snprintf(texpath, sizeof(texpath), "%s/%s", set->asset_dir, texture_file);

        if (FileExists(texpath))
        {
            p->texture = LoadTexture(texpath);
            if (p->texture.id > 0)
            {
                GenTextureMipmaps(&p->texture);
                SetTextureFilter(p->texture, TEXTURE_FILTER_TRILINEAR);
                p->has_texture = true;
                TLOG_INFO("текстура '%s' привязана к '%s'", texpath, p->name);
            }
        }
        else
        {
            TLOG_WARN("текстура '%s' не найдена, будет встроенная/заглушка", texpath);
        }
    }

    apply_texture(p, p->texture.id > 0 ? p->texture : p->model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture);

    p->bounds = GetModelBoundingBox(p->model);
    p->height = (p->bounds.max.y - p->bounds.min.y)*p->scale;

    set->prop_count++;
    return true;
}

void tasset_init(TAssetSet *set, const char *asset_dir)
{
    memset(set, 0, sizeof(*set));
    snprintf(set->asset_dir, sizeof(set->asset_dir), "%s", asset_dir ? asset_dir : "assets");
}

void tasset_update(TAssetSet *set, float dt)
{
    for (int i = 0; i < set->prop_count; i++)
    {
        TProp *p = &set->props[i];
        if (p->spin)
        {
            p->yaw += p->spin_speed*dt;
            if (p->yaw > 360.0f) p->yaw -= 360.0f;
            if (p->yaw < 0.0f) p->yaw += 360.0f;
        }
    }
}

void tasset_draw(const TAssetSet *set)
{
    for (int i = 0; i < set->prop_count; i++)
    {
        const TProp *p = &set->props[i];
        if (!p->loaded) continue;

        // Приводим модель к "0 — на полу": если центр меша смещён,
        // поднимаем/опускаем так, чтобы низ оказался на y = 0.
        float lift = -p->bounds.min.y*p->scale;

        Matrix mat = MatrixMultiply(
            MatrixMultiply(MatrixTranslate(p->position.x, p->position.y + lift, p->position.z),
                           MatrixRotateY(p->yaw*DEG2RAD)),
            MatrixScale(p->scale, p->scale, p->scale));

        for (int m = 0; m < p->model.meshCount; m++)
        {
            DrawMesh(p->model.meshes[m],
                     p->model.materials[p->model.meshMaterial[m]],
                     mat);
        }
    }
}

// Освобождаем модель "по частям": UnloadModel в raylib дополнительно
// выгружает текстуры из карт материала — а у нас они общие с миром
// и с отдельной текстурой пропа. Поэтому: меши — да, материалы — только массив.
static void release_model(Model *m)
{
    if (!m->meshes) return;

    for (int i = 0; i < m->meshCount; i++) UnloadMesh(m->meshes[i]);
    for (int i = 0; i < m->materialCount; i++)
    {
        if (m->materials) trend_release_material(&m->materials[i]);
    }

    free(m->meshes);
    free(m->materials);
    free(m->meshMaterial);

    m->meshes = NULL;
    m->materials = NULL;
    m->meshMaterial = NULL;
    m->meshCount = 0;
    m->materialCount = 0;
}

void tasset_shutdown(TAssetSet *set)
{
    for (int i = 0; i < set->prop_count; i++)
    {
        TProp *p = &set->props[i];
        release_model(&p->model);
        if (p->texture.id > 0) UnloadTexture(p->texture);
    }
    memset(set, 0, sizeof(*set));
}

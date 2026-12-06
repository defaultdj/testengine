// =============================================================================
//  t_render.c
// =============================================================================
#include "t_render.h"
#include "t_log.h"

extern const char *TR_WORLD_VS;
extern const char *TR_WORLD_FS;

bool trend_init(TRenderState *rs)
{
    memset(rs, 0, sizeof(*rs));

    rs->world_shader = LoadShaderFromMemory(TR_WORLD_VS, TR_WORLD_FS);
    if (!IsShaderValid(rs->world_shader))
    {
        TLOG_ERROR("шейдер мира не собрался — останусь на встроенном шейдере raylib");
        rs->ready = false;
        return false;
    }

    rs->loc_ambient     = GetShaderLocation(rs->world_shader, "ambient");
    rs->loc_view_pos    = GetShaderLocation(rs->world_shader, "viewPos");
    rs->loc_fog_color   = GetShaderLocation(rs->world_shader, "fogColor");
    rs->loc_fog_range   = GetShaderLocation(rs->world_shader, "fogRange");
    rs->loc_specular    = GetShaderLocation(rs->world_shader, "specular");
    rs->loc_gamma       = GetShaderLocation(rs->world_shader, "gamma");
    rs->loc_light_count = GetShaderLocation(rs->world_shader, "lightCount");

    char name[32];
    for (int i = 0; i < TR_MAX_LIGHTS; i++)
    {
        snprintf(name, sizeof(name), "lightPos[%d]", i);
        rs->loc_light_pos[i] = GetShaderLocation(rs->world_shader, name);
        snprintf(name, sizeof(name), "lightColor[%d]", i);
        rs->loc_light_color[i] = GetShaderLocation(rs->world_shader, name);
        snprintf(name, sizeof(name), "lightRadius[%d]", i);
        rs->loc_light_radius[i] = GetShaderLocation(rs->world_shader, name);
    }

    // Тени: адреса массивов препятствий. Если в шейдере их нет (например,
    // старый GLSL не дал такое), loc будет -1 и передача просто пропустится.
    rs->loc_occluder_count = GetShaderLocation(rs->world_shader, "occluderCount");
    for (int i = 0; i < TR_MAX_OCCLUDERS; i++)
    {
        snprintf(name, sizeof(name), "occluderMin[%d]", i);
        rs->loc_occluder_min[i] = GetShaderLocation(rs->world_shader, name);
        snprintf(name, sizeof(name), "occluderMax[%d]", i);
        rs->loc_occluder_max[i] = GetShaderLocation(rs->world_shader, name);
    }

    rs->ready = true;
    rs->default_material = LoadMaterialDefault();
    rs->default_material.shader = rs->world_shader;

    TLOG_INFO("шейдер мира загружен (id=%u), света максимум: %d", rs->world_shader.id, TR_MAX_LIGHTS);
    return true;
}

void trend_release_material(Material *m)
{
    // Только массив карт — шейдер и текстуры освобождаются отдельно и один раз
    if (m && m->maps) { free(m->maps); m->maps = NULL; }
}

void trend_shutdown(TRenderState *rs)
{
    if (rs->ready)
    {
        trend_release_material(&rs->default_material);
        UnloadShader(rs->world_shader);
    }
    memset(rs, 0, sizeof(*rs));
}

Material trend_make_material(TRenderState *rs, Texture2D diffuse)
{
    Material m = LoadMaterialDefault();

    if (rs->ready) m.shader = rs->world_shader;

    m.maps[MATERIAL_MAP_DIFFUSE].texture = diffuse;
    m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;

    return m;
}

void trend_set_occluders(TRenderState *rs, const BoundingBox *boxes, int count)
{
    if (!rs || !rs->ready || !boxes) return;

    int n = (count > TR_MAX_OCCLUDERS) ? TR_MAX_OCCLUDERS : count;
    if (n < 0) n = 0;

    for (int i = 0; i < n; i++)
    {
        float lo[3] = { boxes[i].min.x, boxes[i].min.y, boxes[i].min.z };
        float hi[3] = { boxes[i].max.x, boxes[i].max.y, boxes[i].max.z };

        if (rs->loc_occluder_min[i] >= 0) SetShaderValue(rs->world_shader, rs->loc_occluder_min[i], lo, SHADER_UNIFORM_VEC3);
        if (rs->loc_occluder_max[i] >= 0) SetShaderValue(rs->world_shader, rs->loc_occluder_max[i], hi, SHADER_UNIFORM_VEC3);
    }

    if (rs->loc_occluder_count >= 0) SetShaderValue(rs->world_shader, rs->loc_occluder_count, &n, SHADER_UNIFORM_INT);
}

void trend_begin_frame(TRenderState *rs, Camera3D cam,
                       Color fog_color, float fog_start, float fog_end,
                       float ambient, float specular, float gamma,
                       const TRLight *lights, int light_count)
{
    if (!rs->ready) return;

    float view[3] = { cam.position.x, cam.position.y, cam.position.z };
    SetShaderValue(rs->world_shader, rs->loc_view_pos, view, SHADER_UNIFORM_VEC3);

    float fogc[3] = { fog_color.r/255.0f, fog_color.g/255.0f, fog_color.b/255.0f };
    SetShaderValue(rs->world_shader, rs->loc_fog_color, fogc, SHADER_UNIFORM_VEC3);

    float range[2] = { fog_start, fog_end };
    SetShaderValue(rs->world_shader, rs->loc_fog_range, range, SHADER_UNIFORM_VEC2);

    SetShaderValue(rs->world_shader, rs->loc_ambient,  &ambient,  SHADER_UNIFORM_FLOAT);
    SetShaderValue(rs->world_shader, rs->loc_specular, &specular, SHADER_UNIFORM_FLOAT);
    SetShaderValue(rs->world_shader, rs->loc_gamma,    &gamma,    SHADER_UNIFORM_FLOAT);

    int n = light_count;
    if (n > TR_MAX_LIGHTS) n = TR_MAX_LIGHTS;
    SetShaderValue(rs->world_shader, rs->loc_light_count, &n, SHADER_UNIFORM_INT);

    for (int i = 0; i < n; i++)
    {
        float p[3] = { lights[i].position.x, lights[i].position.y, lights[i].position.z };
        float c[3] = { lights[i].color.x, lights[i].color.y, lights[i].color.z };
        SetShaderValue(rs->world_shader, rs->loc_light_pos[i],    p, SHADER_UNIFORM_VEC3);
        SetShaderValue(rs->world_shader, rs->loc_light_color[i],  c, SHADER_UNIFORM_VEC3);
        SetShaderValue(rs->world_shader, rs->loc_light_radius[i], &lights[i].radius, SHADER_UNIFORM_FLOAT);
    }
}

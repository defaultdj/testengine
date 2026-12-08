// =============================================================================
//  t_render.c
// =============================================================================
#include "t_render.h"
#include "t_log.h"

// rlSetUniformMatrix — это rlgl, а не raylib.h. В тестах его объявляет
// заглушка, поэтому пропущенный include виден только в настоящей сборке.
#include "rlgl.h"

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

    rs->loc_capture        = GetShaderLocation(rs->world_shader, "capture");
    rs->loc_capture_rect   = GetShaderLocation(rs->world_shader, "captureRect");
    rs->loc_capture_screen = GetShaderLocation(rs->world_shader, "captureScreen");
    rs->loc_capture_aspect = GetShaderLocation(rs->world_shader, "captureAspect");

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

void trend_apply_mesh_matrices(Material *mat, Matrix matModel, Matrix mvp)
{
    if (!mat || !mat->shader.locs) return;

    int loc_mvp = mat->shader.locs[SHADER_LOC_MATRIX_MVP];
    int loc_model = mat->shader.locs[SHADER_LOC_MATRIX_MODEL];
    int loc_normal = mat->shader.locs[SHADER_LOC_MATRIX_NORMAL];

    if (loc_mvp != -1) rlSetUniformMatrix(loc_mvp, mvp);
    if (loc_model != -1) rlSetUniformMatrix(loc_model, matModel);
    if (loc_normal != -1)
        rlSetUniformMatrix(loc_normal, MatrixTranspose(MatrixInvert(matModel)));
}

void trend_set_capture(TRenderState *rs, bool on, Rectangle rect,
                       float screen_w, float screen_h)
{
    if (!rs || !rs->ready) return;

    int flag = on ? 1 : 0;
    float r[4] = { rect.x, rect.y, rect.width, rect.height };
    float sc[2] = { screen_w, screen_h };

    if (rs->loc_capture != -1)
        SetShaderValue(rs->world_shader, rs->loc_capture, &flag, SHADER_UNIFORM_INT);

    if (rs->loc_capture_rect != -1)
        SetShaderValue(rs->world_shader, rs->loc_capture_rect, r, SHADER_UNIFORM_VEC4);

    if (rs->loc_capture_screen != -1)
        SetShaderValue(rs->world_shader, rs->loc_capture_screen, sc, SHADER_UNIFORM_VEC2);

    // Отношение сторон ЭКРАНА: снимок рисуется в квадратную текстуру, и её
    // проекция считается по aspect 1.0 — без этой поправки лицо в пятне
    // растягивается по горизонтали ровно на aspect экрана.
    float aspect = (screen_h > 0.5f) ? (screen_w/screen_h) : 1.0f;
    if (rs->loc_capture_aspect != -1)
        SetShaderValue(rs->world_shader, rs->loc_capture_aspect, &aspect, SHADER_UNIFORM_FLOAT);
}

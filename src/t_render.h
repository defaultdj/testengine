// =============================================================================
//  t_render.h — свет, туман, шейдер мира
// =============================================================================
//  Движок рисует мир своим шейдером (а не встроенным в raylib), потому что
//  нам нужны: туман с плавным затуханием, несколько источников света
//  (факелы), блик на металле и лёгкая виньетка. Всё это — один шейдер,
//  исходник которого вшит в бинарь (t_shaders.c), так что потерять файл нельзя.
// =============================================================================
#ifndef T_RENDER_H
#define T_RENDER_H

#include "t_common.h"

#define TR_MAX_LIGHTS 8

// Сколько блоков-препятствий может учитывать тень.
// Каждый — коробка (min/max), шейдер проверяет отрезок "стена -> факел".
#define TR_MAX_OCCLUDERS 64

typedef struct TRLight {
    bool    enabled;
    Vector3 position;
    Vector3 color;      // 0..1, уже с учётом яркости
    float   radius;     // дальше этого свет не действует
} TRLight;

typedef struct TRenderState {
    Shader   world_shader;
    int      loc_ambient;
    int      loc_view_pos;
    int      loc_fog_color;
    int      loc_fog_range;
    int      loc_specular;
    int      loc_gamma;
    int      loc_light_count;
    int      loc_light_pos[TR_MAX_LIGHTS];
    int      loc_light_color[TR_MAX_LIGHTS];
    int      loc_light_radius[TR_MAX_LIGHTS];

    // Тени от стен
    int      loc_occluder_count;
    int      loc_occluder_min[TR_MAX_OCCLUDERS];
    int      loc_occluder_max[TR_MAX_OCCLUDERS];
    bool     ready;

    // «Материал по умолчанию» для процедурных мешей
    Material default_material;
} TRenderState;

// Загрузить шейдер мира. Возвращает false, если GLSL не собрался —
// тогда движок откатится на встроенный шейдер raylib и предупредит.
bool trend_init(TRenderState *rs);
void trend_shutdown(TRenderState *rs);

// Каждый кадр: залить в шейдер туман, свет, позицию камеры.
void trend_begin_frame(TRenderState *rs, Camera3D cam,
                       Color fog_color, float fog_start, float fog_end,
                       float ambient, float specular, float gamma,
                       const TRLight *lights, int light_count);

// Передать шейдеру препятствия для теней (коробки в мировых координатах).
void trend_set_occluders(TRenderState *rs, const BoundingBox *boxes, int count);

// Материал, который умеет рисовать наш шейдер (для процедурной геометрии).
Material trend_make_material(TRenderState *rs, Texture2D diffuse);

// Освободить материал, НЕ трогая шейдер и текстуры.
// Важно: raylib-овский UnloadMaterial выгружает и шейдер, и все текстуры
// из карт — а у нас шейдер и текстуры общие для десятков материалов.
// Поэтому освобождаем только сам массив карт.
void trend_release_material(Material *m);

#endif // T_RENDER_H

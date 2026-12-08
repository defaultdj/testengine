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

    bool     ready;

    // Снимок маленькой области экрана (пятно на лице).
    int      loc_capture;
    int      loc_capture_rect;
    int      loc_capture_screen;
    int      loc_capture_aspect;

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

// Материал, который умеет рисовать наш шейдер (для процедурной геометрии).
Material trend_make_material(TRenderState *rs, Texture2D diffuse);

// Поставить шейдеру мира матрицы места материала — как это делает raylib
// в DrawMesh. Нужно тем, кто рисует вручную через rlgl (наши люди): без
// этого позиция/нормали в шейдере нулевые, свет не считается и человек
// превращается в чёрное пятно.
//
//  Пустые (нулевые) матрицы не выставляем: это заведомо неверное место.
void trend_apply_mesh_matrices(Material *mat, Matrix matModel, Matrix mvp);

// Включить/выключить «снимаем маленькое окошко экрана».
//
//  rect — область в пикселях экрана, screen_w/h — размер экрана. При
//  включении шейдер рисует в цель только эту область, растянув её на всю
//  цель: из 32x32 получается честный кусочек кадра вокруг головы.
void trend_set_capture(TRenderState *rs, bool on, Rectangle rect,
                       float screen_w, float screen_h);

// Освободить материал, НЕ трогая шейдер и текстуры.
// Важно: raylib-овский UnloadMaterial выгружает и шейдер, и все текстуры
// из карт — а у нас шейдер и текстуры общие для десятков материалов.
// Поэтому освобождаем только сам массив карт.
void trend_release_material(Material *m);

#endif // T_RENDER_H

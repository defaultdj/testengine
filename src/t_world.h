// =============================================================================
//  t_world.h — геометрия уровня: стены, пол, потолок, факелы
// =============================================================================
//  Как строим геометрию (важно понимать):
//   - Пол и потолок делаем одним большим мешем (одна плоскость на клетку).
//   - Стены — только те грани, которые видны из проходимых клеток.
//     Это тот же приём, что "culling" в Doom: невидимые стены не рисуем.
//   - У каждой грани UV подгоняются под размер мировых метров, чтобы
//     текстура не растягивалась: 1 квадрат текстуры = 1 метр.
//   - Факелы — билборды (всегда повёрнуты к камере) + точечный свет.
// =============================================================================
#ifndef T_WORLD_H
#define T_WORLD_H

#include "t_common.h"
#include "t_level.h"
#include "t_render.h"
#include "t_textures.h"
#include "t_mesh.h"

#define TWORLD_MAX_MESHES 256

typedef struct TTorch {
    Vector3 position;
    float   flicker;       // текущее случайное колебание яркости
    float   phase;
    TRLight light;
} TTorch;

typedef struct TWorld {
    TMesh    meshes[TWORLD_MAX_MESHES];
    Material materials[TWORLD_MAX_MESHES];
    int      mesh_count;

    TTorch   torches[TLEVEL_MAX_W*TLEVEL_MAX_H];
    int      torch_count;

    BoundingBox bounds;
} TWorld;

// Собрать геометрию по уровню. bank нужен для текстур, rs — для шейдера.
// Настройка плотности текстуры (вызывать до tworld_build)
void tworld_set_texture_scale(float meters);

bool tworld_build(TWorld *world, const TLevel *lvl, const TTextureBank *bank, TRenderState *rs);

// Обновить мерцание факелов (dt в секундах)
void tworld_update(TWorld *world, float dt);

// Подготовить свет для шейдера: заполняет массив огней факелами.
int  tworld_collect_lights(const TWorld *world, Camera3D cam, TRLight *out, int max);

// Нарисовать пол/стены/потолок
void tworld_draw(const TWorld *world);

// Нарисовать факелы (билборды) — после стен, чтобы не просвечивали
void tworld_draw_torches(const TWorld *world, Camera3D cam, const TTextureBank *bank);

void tworld_shutdown(TWorld *world);

#endif // T_WORLD_H

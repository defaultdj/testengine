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
#include "t_qmap.h"

#define TWORLD_MAX_MESHES 256

// Во сколько раз уменьшать карту из TrenchBroom.
// В Quake одна единица — это примерно дюйм/1.9 см, а у нас 1 единица = 1 метр.
// Поэтому стена толщиной 16 в редакторе становится 0.3 м.
#define TQMAP_SCALE  (1.0f/50.0f)

//  Через сколько метров ставить пробы на луче видимости. 0.5 м: браши
//  (стены) в игре толще 0.3 м, поэтому проба не перескакивает стену
//  целиком. Мельче — дороже без пользы, крупнее — луч «проскакивает» угол.
#define TWORLD_LOS_STEP 0.5f

// Пересчёт точки из координат TrenchBroom в мировые координаты движка.
// Оси: X -> X, Z -> Z, Y -> Y. Никаких переворотов — так удобнее сверять
// позиции с редактором (WASD-координаты совпадают с сеткой).
Vector3 tworld_point_from_map(Vector3 p);

typedef struct TTorch {
    Vector3 position;
    float   flicker;       // текущее случайное колебание яркости
    float   phase;
    TRLight light;
} TTorch;

// Твёрдый блок для столкновений: набор плоскостей (выпуклый объём).
// Для карты из TrenchBroom сетки клеток нет, поэтому стены проверяются
// "по-настоящему": точка внутри всех плоскостей блока = точка в стене.
#define TWorld_MAX_SOLID_PLANES 32

typedef struct TSolid {
    Vector3 normal[TWorld_MAX_SOLID_PLANES];
    float   dist[TWorld_MAX_SOLID_PLANES];
    int     plane_count;
    BoundingBox box;      // для быстрого отсева: далеко — даже не считаем
} TSolid;

typedef struct TWorld {
    TMesh    meshes[TWORLD_MAX_MESHES];
    Material materials[TWORLD_MAX_MESHES];
    int      mesh_count;

    // Твёрдые тела (только для карт из .map). Лежат в куче: их бывает много.
    TSolid  *solids;
    int      solid_count;
    int      solid_cap;

    TTorch   torches[TLEVEL_MAX_W*TLEVEL_MAX_H];
    int      torch_count;

    BoundingBox bounds;
} TWorld;

// Собрать геометрию по уровню. bank нужен для текстур, rs — для шейдера.
// Настройка плотности текстуры (вызывать до tworld_build)
void tworld_set_texture_scale(float meters);

bool tworld_build(TWorld *world, const TLevel *lvl, const TTextureBank *bank, TRenderState *rs);

// Собрать мир из карты TrenchBroom (.map).
//   asset_dir — где искать textures/ (для материалов из .map)
//   start_pos / start_yaw — сюда вернётся точка старта игрока
// Каждый материал карты становится отдельным мешем, поэтому текстуры
// остаются независимыми от геометрии: поменял PNG — поменялся вид стены.
bool tworld_build_from_map(TWorld *world, const TQMap *map,
                           const TTextureBank *bank, TRenderState *rs,
                           const char *asset_dir, bool hi_def,
                           Vector3 *start_pos, float *start_yaw);

// Обновить мерцание факелов (dt в секундах)
void tworld_update(TWorld *world, float dt);

// Подготовить свет для шейдера: заполняет массив огней факелами.
int  tworld_collect_lights(const TWorld *world, Camera3D cam, TRLight *out, int max);

// Нарисовать пол/стены/потолок
void tworld_draw(const TWorld *world);

// Нарисовать факелы (билборды) — после стен, чтобы не просвечивали
void tworld_draw_torches(const TWorld *world, Camera3D cam, const TTextureBank *bank);

// Габариты стен для теней: возвращает число коробок (не больше max).
// Пол и потолок в список не попадают — они не должны затенять комнату.
int tworld_collect_occluders(const TWorld *world, BoundingBox *out, int max);

// --- Затенение вершин --------------------------------------------------------
//  Тени считаются один раз на вершину (а не на пиксель) и записываются
//  в альфу цвета вершины. Подробности — в t_world.c.
void tworld_shadow_reset(void);
void tworld_shadow_free(void);

// Пересчитать затенение у всех мешей мира. Вызывать после загрузки мира
// и когда меняется набор огней (например, зажгли новый факел).
void tworld_update_shadows(TWorld *world, const TRLight *lights, int light_count);

// Свободна ли точка для игрока (круг радиуса radius в плоскости XZ).
// Для карт из .map проверяет по брашам; если их нет — всё считается свободным.
bool tworld_point_free(const TWorld *world, Vector3 pos, float radius);

//  Сколько граней отсечено как спрятанные в толще соседних брашей.
//
//  Нужно тесту: отсечение лечит мерцание («две грани в одной плоскости»), и
//  если оно однажды перестанет срабатывать, карта останется валидной, а
//  игра снова начнёт мерцать. Счётчик — единственный признак, который это
//  видно без видеокарты.
int tworld_culled_faces(void);

//  Пересекает ли ОТРЕЗОК между двумя точками какое-нибудь твёрдое тело.
//
//  Это ответ на вопрос «между мной и предметом есть стена?» для карт из
//  TrenchBroom, где сетки клеток НЕТ: там стены — это браши (TSolid), и по
//  ним же считается столкновение игрока. Показывать мир одним способом,
//  а видимость считать другим — значит однажды получить рамку сквозь стену
//  (или, как вышло на деле, рамку, которая появляется только вплотную).
//
//  Считаем ПРИРАЩЕНИЯМИ по отрезку, а не точным пересечением с плоскостями:
//  шаг TINTER_LOS_STEP (0.5 м), и этого хватает — стены в игре толще.
//  Точное пересечение дало бы «луч прошёл через щель между брашами», то есть
//  ту же самую ошибку с другой стороны.
bool tworld_segment_blocked(const TWorld *world, Vector3 from, Vector3 to);

//  Внутри ли точка твёрдого тела (с запасом margin по каждой стенке).
//  Отдельно наружу: этим пользуется и столкновение игрока, и луч видимости,
//  и тест. Два разных «внутри» в одном движке — это баг, который ждёт.
bool tworld_body_contains(const TSolid *solid, Vector3 p, float margin);

void tworld_shutdown(TWorld *world);

#endif // T_WORLD_H

// =============================================================================
//  t_player.h — игрок от первого лица: движение, столкновения, покачивание
// =============================================================================
#ifndef T_PLAYER_H
#define T_PLAYER_H

#include "t_common.h"
#include "t_level.h"

// Функция проверки "свободна ли точка". Нужна, чтобы игрок одинаково
// работал и на старой сетке клеток, и на карте из TrenchBroom (.map),
// где сетки нет вообще.
typedef bool (*TCollideFn)(const void *ctx, Vector3 pos, float radius);

typedef struct TPlayer {
    Vector3 position;      // позиция "ног" (y = 0 на полу)
    float   yaw;           // поворот влево-вправо, радианы (0 = -Z)
    float   pitch;         // наклон вверх-вниз, радианы
    float   eye_height;    // высота камеры над ногами
    float   radius;        // радиус "капсулы" для столкновений

    Vector3 velocity;      // м/с, только по XZ
    float   bob_phase;     // фаза покачивания головы
    float   bob_amount;    // насколько сейчас качается (0..1)

    // Шаги: счётчик набегает при ходьбе, main.c по нему играет звук.
    // Ноль после «шаг прозвучал» — так звук не зависит от частоты кадров.
    float   step_accum;    // 0..1, дошло до 1 — пора шагнуть
    bool    step_due;      // true — только что доли набежали

    // Служебное
    float   walk_speed;
    float   run_multiplier;
    float   head_bob_amplitude;
} TPlayer;

void tplayer_init(TPlayer *p, Vector3 start, float yaw);
void tplayer_set_eye_height(TPlayer *p, float h);

// Камера, которую надо отдать в BeginMode3D
Camera3D tplayer_camera(const TPlayer *p, float fov);

// Поворот мышью: dx/dy в пикселях, sensitivity в радианах на пиксель.
void tplayer_look(TPlayer *p, float dx, float dy, float sensitivity, bool invert_y);

// Шаг движения. move (x,z) — намерение в локальных осях (-1..1).
// dt в секундах. Уровень нужен для столкновений.
void tplayer_update(TPlayer *p, TLevel *lvl, Vector2 move, bool run, float dt);

// То же движение, но проверку столкновений даёт вызывающий код.
// ctx — то, что передаётся в collide первым аргументом.
void tplayer_update_with(TPlayer *p, TCollideFn collide, const void *ctx,
                         Vector2 move, bool run, float dt);

// Телепорт (используется при застревании/старте)
void tplayer_teleport(TPlayer *p, Vector3 pos, float yaw);

// Проверка: может ли цилиндр радиуса r стоять в точке pos
bool tplayer_position_free(const TLevel *lvl, Vector3 pos, float radius);

#endif // T_PLAYER_H

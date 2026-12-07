// =============================================================================
//  t_player.c
// =============================================================================
#include "t_player.h"
#include "t_math.h"

void tplayer_init(TPlayer *p, Vector3 start, float yaw)
{
    memset(p, 0, sizeof(*p));
    p->position = start;
    p->yaw = yaw;
    p->pitch = 0.0f;
    p->eye_height = 1.62f;
    p->radius = 0.28f;
    p->walk_speed = 3.4f;
    p->run_multiplier = 1.7f;
    p->head_bob_amplitude = 0.018f;
}

void tplayer_set_eye_height(TPlayer *p, float h)
{
    p->eye_height = h;
}

// Проверка свободна ли точка: игрок — круг радиуса r в плоскости XZ.
// Стена — квадрат клетки. Достаточно проверить расстояние до ближайшей стены
// по осям: это даёт скруглённые углы, как в старых играх (и это приятно).
bool tplayer_position_free(const TLevel *lvl, Vector3 pos, float radius)
{
    float half = T_TILE_SIZE*0.5f;

    int cx, cy;
    tlevel_world_to_cell(pos, &cx, &cy);

    // Проверяем 3x3 вокруг игрока — быстрее и надёжнее одного индекса
    for (int dy = -1; dy <= 1; dy++)
    {
        for (int dx = -1; dx <= 1; dx++)
        {
            int tx = cx + dx, ty = cy + dy;
            if (tlevel_is_walkable(lvl, tx, ty)) continue;

            // Ближайшая точка квадрата стены
            float minx = (float)tx*T_TILE_SIZE;
            float minz = (float)ty*T_TILE_SIZE;
            float maxx = minx + T_TILE_SIZE;
            float maxz = minz + T_TILE_SIZE;
            T_UNUSED(half);

            float nearest_x = tm_clampf(pos.x, minx, maxx);
            float nearest_z = tm_clampf(pos.z, minz, maxz);

            float ddx = pos.x - nearest_x;
            float ddz = pos.z - nearest_z;

            if (ddx*ddx + ddz*ddz < radius*radius) return false;
        }
    }
    return true;
}

// Обёртка: проверка по сетке клеток (старый формат карты)
static bool collide_level(const void *ctx, Vector3 pos, float radius)
{
    return tplayer_position_free((const TLevel *)ctx, pos, radius);
}

// Пытаемся сдвинуться на delta; если нельзя — пробуем по осям отдельно
// (скольжение вдоль стен). Это классический приём.
static Vector3 try_move(TCollideFn collide, const void *ctx,
                        Vector3 pos, Vector3 delta, float radius)
{
    Vector3 candidate = pos;

    // Полный шаг
    candidate.x = pos.x + delta.x;
    candidate.z = pos.z + delta.z;
    candidate.y = pos.y;
    if (collide(ctx, candidate, radius)) return candidate;

    // Только по X
    candidate = pos;
    candidate.x = pos.x + delta.x;
    if (collide(ctx, candidate, radius))
    {
        // По Z не идём, но скользим вдоль стены
        return candidate;
    }

    // Только по Z
    candidate = pos;
    candidate.z = pos.z + delta.z;
    if (collide(ctx, candidate, radius)) return candidate;

    // Никуда не можем — стоим
    return pos;
}

void tplayer_update(TPlayer *p, TLevel *lvl, Vector2 move, bool run, float dt)
{
    tplayer_update_with(p, collide_level, lvl, move, run, dt);
}

void tplayer_update_with(TPlayer *p, TCollideFn collide, const void *ctx,
                         Vector2 move, bool run, float dt)
{
    // Ограничим dt, чтобы при лагах игрок не проскочил сквозь стену
    if (dt > 0.1f) dt = 0.1f;

    // Направление "вперёд" по yaw. yaw = 0 -> смотрим в -Z.
    float forward_x = sinf(p->yaw);
    float forward_z = -cosf(p->yaw);
    float right_x = cosf(p->yaw);
    float right_z = sinf(p->yaw);

    float wish_x = forward_x*move.y + right_x*move.x;
    float wish_z = forward_z*move.y + right_z*move.x;

    float wish_len = sqrtf(wish_x*wish_x + wish_z*wish_z);
    if (wish_len > 1.0f)
    {
        wish_x /= wish_len;
        wish_z /= wish_len;
        wish_len = 1.0f;
    }

    float speed = p->walk_speed*(run ? p->run_multiplier : 1.0f);

    // Плавное ускорение/торможение: 12 — "отзывчивость", подобрана на ощупь
    float accel = 12.0f;
    float target_vx = wish_x*speed;
    float target_vz = wish_z*speed;

    p->velocity.x = tm_lerp(p->velocity.x, target_vx, tm_clamp01(accel*dt));
    p->velocity.z = tm_lerp(p->velocity.z, target_vz, tm_clamp01(accel*dt));

    Vector3 delta = { p->velocity.x*dt, 0.0f, p->velocity.z*dt };
    p->position = try_move(collide, ctx, p->position, delta, p->radius);

    // Покачивание головы: чем быстрее реально едем, тем сильнее качает
    float real_speed = sqrtf(p->velocity.x*p->velocity.x + p->velocity.z*p->velocity.z);
    float target_bob = tm_clamp01(real_speed/(p->walk_speed*1.2f));
    p->bob_amount = tm_lerp(p->bob_amount, target_bob, tm_clamp01(8.0f*dt));

    p->bob_phase += real_speed*dt*2.2f;
    if (p->bob_phase > 2.0f*PI) p->bob_phase -= 2.0f*PI;

    // Шаги: по одному на каждые ~0,75 м пути. Считаем накоплением, чтобы
    // при разном FPS шаги не ускорялись и не превращались в очередь.
    p->step_due = false;
    if (real_speed > 0.35f)
    {
        p->step_accum += real_speed*dt/1.55f;    // 1.55 м на два шага
        if (p->step_accum >= 1.0f)
        {
            p->step_accum = 0.0f;
            p->step_due = true;
        }
    }
    else
    {
        p->step_accum = 0.0f;
    }
}

void tplayer_look(TPlayer *p, float dx, float dy, float sensitivity, bool invert_y)
{
    p->yaw += dx*sensitivity;

    float sign = invert_y ? -1.0f : 1.0f;
    p->pitch -= dy*sensitivity*sign;

    // Наклон ограничен, чтобы шея не отваливалась
    const float limit = 88.0f*DEG2RAD;
    p->pitch = tm_clampf(p->pitch, -limit, limit);

    p->yaw = tm_wrap_angle(p->yaw);
}

Camera3D tplayer_camera(const TPlayer *p, float fov)
{
    // Покачивание: вертикаль на двойной частоте, горизонталь на одинарной
    float bob_y = sinf(p->bob_phase*2.0f)*p->head_bob_amplitude*p->bob_amount;
    float bob_x = cosf(p->bob_phase)*p->head_bob_amplitude*0.6f*p->bob_amount;

    float right_x = cosf(p->yaw);
    float right_z = sinf(p->yaw);

    Vector3 eye = {
        p->position.x + right_x*bob_x,
        p->position.y + p->eye_height + bob_y,
        p->position.z + right_z*bob_x
    };

    float cp = cosf(p->pitch);
    Vector3 dir = {
        sinf(p->yaw)*cp,
        sinf(p->pitch),
        -cosf(p->yaw)*cp
    };

    Camera3D cam = { 0 };
    cam.position = eye;
    cam.target = (Vector3){ eye.x + dir.x, eye.y + dir.y, eye.z + dir.z };
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy = fov;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}

void tplayer_teleport(TPlayer *p, Vector3 pos, float yaw)
{
    p->position = pos;
    p->yaw = yaw;
    p->velocity = (Vector3){ 0.0f, 0.0f, 0.0f };
    p->bob_amount = 0.0f;
}

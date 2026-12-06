// =============================================================================
//  t_common.h — общие включает/типы для всего движка
// =============================================================================
//  Правило проекта: каждый .c включает только этот заголовок (и свои модули).
//  Так проще: все базовые типы и математика raylib уже тут.
// =============================================================================
#ifndef T_COMMON_H
#define T_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// Проверки в рантайме (намотка граней, размеры буферов).
// Включается сборкой: make DEBUG=1
#if defined(TENGINE_DEBUG)
    #include <assert.h>
#endif

// raymath в проекте используем как "static inline": тогда математика
// живёт внутри каждого .o и не конфликтует ни с системной raylib, ни с вендорной.
#define RAYMATH_STATIC_INLINE
#include "raylib.h"
#include "raymath.h"

#if defined(__GNUC__)
    #define T_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
    #define T_PRINTF(fmt, args)
#endif

#define T_ARRAY_COUNT(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define T_UNUSED(x) ((void)(x))

// Единый "часовой пояс" мира: 1 единица = 1 метр.
#define T_TILE_SIZE      2.0f    // сторона клетки карты, м
#define T_WALL_HEIGHT    3.2f    // высота потолка, м
#define T_PLAYER_HEIGHT  1.8f    // рост игрока, м (для столкновений)
#define T_MAX_OCCLUDERS  64      // сколько стен учитывать при расчёте теней

#endif // T_COMMON_H

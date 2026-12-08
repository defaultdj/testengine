// =============================================================================
//  t_math.h — мелкая математика: сглаживание, шум, ГСЧ
// =============================================================================
#ifndef T_MATH_H
#define T_MATH_H

#include "t_common.h"

float tm_clampf(float v, float lo, float hi);
float tm_clamp01(float v);
float tm_smoothstep(float edge0, float edge1, float x);
float tm_lerp(float a, float b, float t);
float tm_move_towards(float from, float to, float max_delta);
float tm_wrap_angle(float a);                 // в диапазон [-PI, PI]
float tm_approach_angle(float from, float to, float max_delta);

// Детерминированный ГСЧ (xorshift32): нужен для тестов и для "случайных"
// на вид, но повторяемых деталей (трещины, пятна на текстурах).
typedef struct TMRng { uint32_t state; } TMRng;
void  tm_rng_seed(TMRng *rng, uint32_t seed);
uint32_t tm_rng_u32(TMRng *rng);
float tm_rng_float(TMRng *rng);               // [0, 1)
float tm_rng_range(TMRng *rng, float lo, float hi);
int   tm_rng_int(TMRng *rng, int lo, int hi); // включительно

// Шум для процедурных текстур: value noise + fbm
float tm_hash2(int x, int y, uint32_t seed);
float tm_noise2(float x, float y, uint32_t seed);
float tm_fbm2(float x, float y, int octaves, uint32_t seed);

#endif // T_MATH_H

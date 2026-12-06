// =============================================================================
//  t_math.c
// =============================================================================
#include "t_math.h"

float tm_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

float tm_clamp01(float v)
{
    return tm_clampf(v, 0.0f, 1.0f);
}

float tm_smoothstep(float edge0, float edge1, float x)
{
    if (edge0 == edge1) return (x < edge0) ? 0.0f : 1.0f;
    float t = tm_clamp01((x - edge0)/(edge1 - edge0));
    return t*t*(3.0f - 2.0f*t);
}

float tm_lerp(float a, float b, float t)
{
    return a + (b - a)*t;
}

float tm_move_towards(float from, float to, float max_delta)
{
    float d = to - from;
    if (fabsf(d) <= max_delta) return to;
    return from + (d > 0.0f ? max_delta : -max_delta);
}

float tm_wrap_angle(float a)
{
    const float two_pi = 2.0f*PI;
    while (a >  PI) a -= two_pi;
    while (a < -PI) a += two_pi;
    return a;
}

float tm_approach_angle(float from, float to, float max_delta)
{
    float d = tm_wrap_angle(to - from);
    if (fabsf(d) <= max_delta) return to;
    return from + (d > 0.0f ? max_delta : -max_delta);
}

// --- ГСЧ --------------------------------------------------------------------
void tm_rng_seed(TMRng *rng, uint32_t seed)
{
    // 0 — плохое состояние для xorshift, подменяем
    rng->state = seed ? seed : 0x9E3779B9u;
}

uint32_t tm_rng_u32(TMRng *rng)
{
    uint32_t x = rng->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng->state = x;
    return x;
}

float tm_rng_float(TMRng *rng)
{
    // 24 старших бита -> [0,1)
    return (float)(tm_rng_u32(rng) >> 8)*(1.0f/16777216.0f);
}

float tm_rng_range(TMRng *rng, float lo, float hi)
{
    return lo + (hi - lo)*tm_rng_float(rng);
}

int tm_rng_int(TMRng *rng, int lo, int hi)
{
    if (hi <= lo) return lo;
    return lo + (int)(tm_rng_u32(rng) % (uint32_t)(hi - lo + 1));
}

// --- Шум --------------------------------------------------------------------
float tm_hash2(int x, int y, uint32_t seed)
{
    uint32_t h = (uint32_t)x*374761393u + (uint32_t)y*668265263u + seed*362437u;
    h = (h ^ (h >> 13))*1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFFu)*(1.0f/16777216.0f);
}

static float tm_fade(float t) { return t*t*(3.0f - 2.0f*t); }

float tm_noise2(float x, float y, uint32_t seed)
{
    float fx = floorf(x), fy = floorf(y);
    int ix = (int)fx, iy = (int)fy;
    float tx = tm_fade(x - fx), ty = tm_fade(y - fy);

    float a = tm_hash2(ix,     iy,     seed);
    float b = tm_hash2(ix + 1, iy,     seed);
    float c = tm_hash2(ix,     iy + 1, seed);
    float d = tm_hash2(ix + 1, iy + 1, seed);

    return tm_lerp(tm_lerp(a, b, tx), tm_lerp(c, d, tx), ty);
}

float tm_fbm2(float x, float y, int octaves, uint32_t seed)
{
    float sum = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; i++)
    {
        sum  += amp*tm_noise2(x*freq, y*freq, seed + (uint32_t)i*131u);
        norm += amp;
        amp  *= 0.5f;
        freq *= 2.0f;
    }
    return (norm > 0.0f) ? sum/norm : 0.0f;
}

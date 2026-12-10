/* SPDX-License-Identifier: GPL-3.0-only
 * PlayLoop FM: small float math without libm.
 * The FM-1 (JieLi AC79, pi32v2) has a single-precision FPU but no C library: everything the engine
 * and the UI need is here. Per-sample helpers are cheap approximations; the per-hit ones (filter
 * coefficients, envelopes) are accurate to well under 0.1 %. */
#ifndef PL_MATH_H
#define PL_MATH_H
#include <stdint.h>

#define PL_PI 3.14159265f
#define PL_TWO_PI 6.28318531f

static inline __attribute__((always_inline)) float pl_absf(float x) { return x < 0.0f ? -x : x; }
static inline __attribute__((always_inline)) float pl_minf(float a, float b) { return a < b ? a : b; }
static inline __attribute__((always_inline)) float pl_maxf(float a, float b) { return a > b ? a : b; }
static inline __attribute__((always_inline)) int pl_mini(int a, int b) { return a < b ? a : b; }
static inline __attribute__((always_inline)) float pl_clampf(float v, float lo, float hi)
{
    if (!(v >= lo)) v = lo;              /* also catches NaN */
    return v > hi ? hi : v;
}
static inline __attribute__((always_inline)) int pl_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* floor for the ranges used here (|x| < 2^31) */
static inline __attribute__((always_inline)) float pl_floorf(float x)
{
    int32_t i = (int32_t)x;
    float f = (float)i;
    return f > x ? f - 1.0f : f;
}

static inline __attribute__((always_inline)) float pl_wrap01(float x)
{
    x -= (float)(int32_t)x;
    if (x < 0.0f) x += 1.0f;
    return x;
}

/* sin(2*pi*x) for x in [0,1): parabolic with one correction step, ~0.1 % */
static inline __attribute__((always_inline)) float pl_fsin01(float x)
{
    float t = x - 0.5f;
    float a = t < 0.0f ? -t : t;
    float y = -t * (8.0f - 16.0f * a);
    float ay = y < 0.0f ? -y : y;
    return 0.225f * (y * ay - y) + y;
}

/* tanh, rational, exact at 0 and saturating at +-3 */
static inline __attribute__((always_inline)) float pl_ftanh(float x)
{
    float x2;
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* 2^x: rounded to the nearest integer, the rest (-0.5..0.5) by a degree-6 series: ~2e-7 relative.
 * Envelope coefficients are raised to the power of every sample, so they must be this exact. */
static inline __attribute__((always_inline)) float pl_exp2f(float x)
{
    union { float f; uint32_t i; } u;
    int32_t n;
    float f, m;
    if (x < -126.0f) x = -126.0f;
    if (x > 126.0f) x = 126.0f;
    n = (int32_t)(x < 0.0f ? x - 0.5f : x + 0.5f);
    f = x - (float)n;
    m = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * (0.00133336f + f * 0.00015404f)))));
    u.i = (uint32_t)(n + 127) << 23;
    return m * u.f;
}

/* log2(x) for x > 0, ~1e-4 */
static inline __attribute__((always_inline)) float pl_log2f(float x)
{
    union { float f; uint32_t i; } u;
    float e, m, t;
    if (!(x > 0.0f)) return -126.0f;
    u.f = x;
    e = (float)((int32_t)((u.i >> 23) & 255u) - 127);
    u.i = (u.i & 0x007FFFFFu) | 0x3F800000u;
    m = u.f;                                   /* 1..2 */
    t = (m - 1.0f) / (m + 1.0f);               /* atanh series: ln(m) = 2(t + t^3/3 + t^5/5 ..) */
    {
        float t2 = t * t;
        float ln = 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * (0.14285714f + t2 * 0.11111111f))));
        return e + ln * 1.44269504f;
    }
}

static inline __attribute__((always_inline)) float pl_expf(float x)
{
    if (x > -0.01f && x < 0.01f)                 /* small: the series itself, exact to float precision */
        return 1.0f + x * (1.0f + x * (0.5f + x * (0.16666667f + x * 0.041666667f)));
    return pl_exp2f(x * 1.44269504f);
}
static inline __attribute__((always_inline)) float pl_powf(float b, float e) { return pl_exp2f(e * pl_log2f(b)); }

/* sin / cos of radians, range reduced, ~1e-6 (per hit only) */
static inline __attribute__((always_inline)) float pl_sinf(float x)
{
    float q, x2;
    int32_t k;
    q = x * 0.63661977f;                       /* x / (pi/2) */
    k = (int32_t)(q < 0.0f ? q - 0.5f : q + 0.5f);
    x = x - (float)k * 1.57079633f;
    x2 = x * x;
    {
        float s = x * (1.0f + x2 * (-0.16666667f + x2 * (0.0083333333f + x2 * (-0.00019841270f + x2 * 2.7557319e-6f))));
        float c = 1.0f + x2 * (-0.5f + x2 * (0.041666667f + x2 * (-0.0013888889f + x2 * 2.4801587e-5f)));
        switch (k & 3) {
        case 0: return s;
        case 1: return c;
        case 2: return -s;
        default: return -c;
        }
    }
}
static inline __attribute__((always_inline)) float pl_cosf(float x) { return pl_sinf(x + 1.57079633f); }

/* tan for 0 <= x < pi/2 (filter prewarp), via sin/cos */
static inline __attribute__((always_inline)) float pl_tanf(float x)
{
    float c;
    if (x > 1.5607f) x = 1.5607f;
    c = pl_cosf(x);
    return pl_sinf(x) / (c > 1e-6f ? c : 1e-6f);
}

/* one-pole coefficient for a time to -60 dB */
static inline __attribute__((always_inline)) float pl_t60coef(float seconds, float sr)
{
    if (seconds < 0.001f) seconds = 0.001f;
    return pl_expf(-6.908f / (seconds * sr));
}

/* float <-> unsigned only through int32: the AC79's FPU converts signed ints, and nothing links a runtime
 * that would do the unsigned case (the values here are all below 2^31) */
static inline __attribute__((always_inline)) uint32_t pl_f2u(float x) { return (uint32_t)(int32_t)x; }
static inline __attribute__((always_inline)) float pl_u2f(uint32_t u) { return (float)(int32_t)u; }

static inline __attribute__((always_inline)) float pl_lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline __attribute__((always_inline)) float pl_lerplog(float a, float b, float t)   /* for times and frequencies */
{
    if (a <= 0.0f || b <= 0.0f) return pl_lerpf(a, b, t);
    return a * pl_exp2f(t * pl_log2f(b / a));
}

/* xorshift32 shared PRNG (the UI and the randomizer use their own) */
typedef struct { uint32_t s; } pl_rng_t;
static inline __attribute__((always_inline)) uint32_t pl_rng_next(pl_rng_t *r)
{
    uint32_t x = r->s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->s = x ? x : 0x9E3779B9u;
    return r->s;
}
static inline __attribute__((always_inline)) int pl_rng_range(pl_rng_t *r, int lo, int hi)      /* lo..hi inclusive */
{
    uint32_t span = (uint32_t)(hi - lo + 1);
    if (hi <= lo) return lo;
    return lo + (int)(pl_rng_next(r) % span);
}
static inline __attribute__((always_inline)) float pl_rng_unit(pl_rng_t *r)                      /* [0,1) */
{
    return (float)(pl_rng_next(r) >> 8) * (1.0f / 16777216.0f);
}

#endif

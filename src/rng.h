/* Deterministic hashing and random numbers: the whole universe comes from these. */
#pragma once
#include <stdint.h>
#include <math.h>

static inline uint64_t mix64(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static inline uint64_t hash4(uint64_t seed, int32_t a, int32_t b, int32_t c, int32_t d) {
    uint64_t h = mix64(seed + 0x9E3779B97F4A7C15ull);
    h = mix64(h ^ ((uint64_t)(uint32_t)a * 0xD6E8FEB86659FD93ull));
    h = mix64(h ^ ((uint64_t)(uint32_t)b * 0xA0761D6478BD642Full));
    h = mix64(h ^ ((uint64_t)(uint32_t)c * 0xE7037ED1A0B428DBull));
    h = mix64(h ^ ((uint64_t)(uint32_t)d * 0x8EBC6AF09C88C6E3ull));
    return h;
}

typedef struct { uint64_t s; } rng_t;

static inline uint32_t rng_u32(rng_t *r) {
    r->s += 0x9E3779B97F4A7C15ull;
    return (uint32_t)(mix64(r->s) >> 32);
}
/* uniform in [0,1) */
static inline float rng_f(rng_t *r) { return (float)(rng_u32(r) >> 8) * (1.0f / 16777216.0f); }
static inline float rng_range(rng_t *r, float a, float b) { return a + (b - a) * rng_f(r); }
/* log-uniform in [a,b] */
static inline float rng_log(rng_t *r, float a, float b) { return a * powf(b / a, rng_f(r)); }
static inline float rng_normal(rng_t *r) {
    float u = rng_f(r) + 1e-7f, v = rng_f(r);
    return sqrtf(-2.0f * logf(u)) * cosf(6.2831853f * v);
}
static inline int rng_poisson(rng_t *r, float lambda) {
    if (lambda <= 0) return 0;
    if (lambda > 30) {
        int n = (int)(lambda + sqrtf(lambda) * rng_normal(r) + 0.5f);
        return n < 0 ? 0 : n;
    }
    float L = expf(-lambda), p = 1.0f;
    int k = 0;
    do { k++; p *= rng_f(r); } while (p > L);
    return k - 1;
}

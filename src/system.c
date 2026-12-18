#include <math.h>
#include <stdio.h>
#include <string.h>
#include "system.h"
#include "rng.h"

#define TWO_PI 6.28318531f


void system_gen(const star_t *s, system_t *sys) {
    memset(sys, 0, sizeof *sys);
    rng_t r = { s->seed ^ 0x51A7E5ull };
    float M = s->mass, L = s->lum > 1e-7f ? s->lum : 1e-7f;
    sys->hz_in = 0.95f * sqrtf(L);
    sys->hz_out = 1.67f * sqrtf(L);
    /* the snow line was set when the star was young, so use its birth mass */
    float Mb = s->kind == SK_MS ? M : (s->kind == SK_WD ? M * 2.2f : M);
    float snow = 2.7f * Mb * Mb;
    if (snow < 0.15f) snow = 0.15f;
    if (snow > 30) snow = 30;
    sys->snow = snow;

    int target;
    switch (s->kind) {
    case SK_MS:  target = rng_poisson(&r, 2.5f + 4.0f * (M > 1.5f ? 1.5f : M) / 1.5f + 1.0f); break;
    case SK_GIANT: case SK_SUPERGIANT: target = rng_poisson(&r, 3.0f); break;
    case SK_WD:  target = rng_f(&r) < 0.35f ? 1 + rng_poisson(&r, 1.5f) : 0; break;
    case SK_NS:  target = rng_f(&r) < 0.08f ? 1 + (int)(rng_u32(&r) % 3) : 0; break;
    default:     target = rng_f(&r) < 0.03f ? 1 : 0; break;
    }
    if (target > MAXP) target = MAXP;
    rng_t xr = { s->seed ^ 0xCA4B0Eull };          /* a separate stream, so the rest is unchanged */
    int carbon_rich = rng_f(&xr) < 0.1f;            /* a carbon-rich disc: graphite worlds */

    float a = rng_log(&r, 0.025f, 0.35f) * powf(M < 0.1f ? 0.1f : M, 0.4f);
    float engulf = s->radius * 0.00465f * 3.0f;     /* giants swallowed their inner planets */
    if (s->kind == SK_WD) engulf = 1.5f;
    if (a < engulf) a = engulf * 1.2f;
    int first_out = 1;

    for (int k = 0; k < 40 && sys->n < target; k++) {
        if (k > 0) a *= rng_range(&r, 1.35f, 2.3f);
        if (a > 150.0f) break;
        if (s->binary && a > s->c_sep / 3.5f && a < s->c_sep * 3.5f) continue;   /* unstable */
        planet_t *p = &sys->p[sys->n];
        p->seed = mix64(s->seed + (uint64_t)k * 7777u);
        rng_t pr = { p->seed };
        p->a = a;

        /* ---- bulk: what formed here ---- */
        int kind;          /* 0 rocky, 1 volatile-rich (ice giant / mini-Neptune), 2 gas giant */
        float m;
        if (a < snow) {
            if (a < 0.12f && rng_f(&pr) < 0.06f) { kind = 2; m = rng_log(&pr, 60, 1500); }
            else {
                m = expf(rng_normal(&pr) * 1.1f + logf(0.7f)) * (M < 0.5f ? 0.6f : 1.0f);
                if (m < 0.01f) m = 0.01f;
                if (m > 15) m = 15;
                kind = (m > 2.5f && rng_f(&pr) < (m - 2.5f) / 6.0f) ? 1 : 0;
            }
        } else {
            float u = rng_f(&pr), mm = M > 1 ? 1 : M;
            if (first_out) {
                first_out = 0;
                if (u < 0.65f) { kind = 2; m = rng_log(&pr, 40, 2000) * mm; }
                else { kind = 1; m = rng_log(&pr, 6, 40); }
            } else if (u < 0.35f) { kind = 2; m = rng_log(&pr, 30, 1200) * mm; }
            else if (u < 0.75f) { kind = 1; m = rng_log(&pr, 5, 40); }
            else { kind = 0; m = rng_log(&pr, 0.002f, 0.6f); }
            if (kind == 2 && m < 30) kind = 1;
        }
        p->mass = m;

        float albedo = kind == 0 ? 0.3f : kind == 1 ? 0.45f : 0.34f;
        p->teq = 278.6f * powf(L, 0.25f) / sqrtf(a) * powf(1 - albedo, 0.25f);
        if (p->teq < 3) p->teq = 3;

        if (kind == 2) {
            p->radius = 11.2f * powf(m / 318.0f, -0.04f) * (p->teq > 1000 ? 1.25f : 1.0f);
            p->type = p->teq > 900 ? PT_HOTJUP : PT_GASGIANT;
            p->atm = ATM_H2HE; p->tsurf = p->teq * 1.1f; p->pressure = -1;
        } else if (kind == 1) {
            p->radius = powf(m, 0.55f);
            p->type = PT_ICEGIANT;
            p->atm = ATM_H2HE; p->tsurf = p->teq * 1.05f; p->pressure = -1;
        } else {
            p->radius = powf(m, 0.28f) * rng_range(&pr, 0.95f, 1.05f);
            float vesc = sqrtf(m / p->radius);
            float score = vesc / sqrtf(p->teq / 280.0f);
            float pres = 0;
            if (score > 0.4f && m > 0.03f) {
                pres = powf(m, 1.3f) * expf(rng_normal(&pr) * 1.6f);
                if (score < 0.6f) pres *= 0.01f;
            }
            int atm = ATM_NONE;
            if (pres > 0.0005f) {
                if (p->teq > 600) atm = ATM_CO2;
                else if (p->teq < 160) atm = ATM_N2CH4;
                else atm = rng_f(&pr) < 0.4f ? ATM_CO2 : ATM_N2;
            } else pres = 0;
            float dT = 0;
            if (atm == ATM_CO2) dT = 55.0f * powf(pres, 0.55f);
            else if (atm == ATM_N2) dT = 33.0f * powf(pres, 0.55f);
            else if (atm == ATM_N2CH4) dT = 15.0f * powf(pres, 0.5f);
            p->tsurf = p->teq + dT;
            p->pressure = pres;
            p->atm = atm;
            float w0 = a > snow * 0.6f ? rng_range(&pr, 0.3f, 1.0f) : rng_f(&pr) * rng_f(&pr) * 1.1f;
            float boil = 373.0f * powf(pres > 0.006f ? pres : 0.006f, 0.07f);
            if (p->tsurf > 1000) { p->type = PT_LAVA; if (atm != ATM_NONE) p->atm = ATM_STEAM; }
            else if (pres > 20 && p->tsurf > 450) { p->type = PT_VENUS; p->atm = ATM_CO2; }
            else if (pres > 0.006f && p->tsurf > 273 && p->tsurf < boil && w0 > 0.05f) {
                p->water = w0 > 1 ? 1 : w0;
                p->type = p->water > 0.75f ? PT_OCEAN : PT_TERRAN;
            } else if (p->tsurf < 230 && w0 > 0.2f) { p->type = PT_ICE; p->water = w0 > 1 ? 1 : w0; }
            else if (pres < 0.01f) p->type = m < 0.02f ? PT_DWARF : PT_BARREN;
            else p->type = PT_DESERT;
            {   /* rarer kinds, from the separate stream */
                float u = rng_f(&xr);
                int dry = p->type == PT_BARREN || p->type == PT_DESERT || p->type == PT_DWARF;
                if (a < 0.15f && m < 0.6f && m > 0.02f && (dry || p->type == PT_LAVA) && u < 0.4f) {
                    p->type = PT_IRON; p->atm = ATM_NONE; p->pressure = 0; p->tsurf = p->teq;
                } else if (carbon_rich && (dry || p->type == PT_VENUS)) p->type = PT_CARBON;
                else if (dry && p->tsurf > 90 && p->tsurf < 600 && u > 0.88f) p->type = PT_VOLCANIC;
            }

            if ((p->type == PT_TERRAN || p->type == PT_OCEAN) && s->kind == SK_MS && s->age > 0.8f) {
                float u = rng_f(&pr);
                if (s->age > 3.0f && u < 0.02f) { p->life = LIFE_COMPLEX; p->atm = ATM_N2O2; }
                else if (u < 0.15f) p->life = LIFE_MICROBIAL;
            }
        }

        /* ---- orbit and spin ---- */
        p->e = fabsf(rng_normal(&pr)) * 0.04f + (rng_f(&pr) < 0.1f ? rng_f(&pr) * 0.35f : 0);
        if (p->e > 0.6f) p->e = 0.6f;
        p->inc = rng_normal(&pr) * 0.03f;
        p->lan = rng_f(&pr) * TWO_PI;
        p->argp = rng_f(&pr) * TWO_PI;
        p->m0 = rng_f(&pr) * TWO_PI;
        p->period = 365.25f * sqrtf(a * a * a / (M > 0.01f ? M : 0.01f));

        float lock_a = 0.4f * sqrtf(M) * (kind == 0 ? 1.0f : 0.25f);
        p->locked = a < lock_a;
        if (p->locked) { p->day = p->period * 24.0f; p->e *= 0.2f; }
        else p->day = kind == 0 ? rng_log(&pr, 10, 400) : rng_range(&pr, 8, 18);
        p->tilt = fabsf(rng_normal(&pr)) * 15.0f;
        if (rng_f(&pr) < 0.08f) p->tilt = rng_range(&pr, 60, 100);
        if (p->locked) p->tilt *= 0.1f;

        /* ---- moons and rings ---- */
        if (kind == 2) {
            p->moons_major = (uint8_t)(2 + rng_u32(&pr) % 5);
            p->moons = (uint16_t)(p->moons_major + rng_u32(&pr) % 80);
            p->rings = rng_f(&pr) < 0.55f;
        } else if (kind == 1) {
            p->moons_major = (uint8_t)(1 + rng_u32(&pr) % 4);
            p->moons = (uint16_t)(p->moons_major + rng_u32(&pr) % 20);
            p->rings = rng_f(&pr) < 0.35f;
        } else if (m > 0.3f && !p->locked && rng_f(&pr) < 0.35f) {
            p->moons_major = p->moons = rng_f(&pr) < 0.2f ? 2 : 1;
        }
        sys->n++;
    }
    for (int i = 0; i < sys->n; i++) {
        const char *o = name_hook ? name_hook(s->sx, s->sy, s->sz, s->idx, i + 1) : NULL;
        if (o) snprintf(sys->p[i].name, sizeof sys->p[i].name, "%s", o);
        else snprintf(sys->p[i].name, sizeof sys->p[i].name, "%s %c", s->name, 'b' + i);
    }
}

void orbit_point(const planet_t *p, float E, float out[3]) {
    float x = p->a * (cosf(E) - p->e), y = p->a * sqrtf(1 - p->e * p->e) * sinf(E);
    float cw = cosf(p->argp), sw = sinf(p->argp);
    float x1 = x * cw - y * sw, y1 = x * sw + y * cw;
    float ci = cosf(p->inc), si = sinf(p->inc);
    float y2 = y1 * ci, z2 = y1 * si;
    float co = cosf(p->lan), so = sinf(p->lan);
    out[0] = x1 * co - y2 * so;
    out[1] = x1 * so + y2 * co;
    out[2] = z2;
}

void planet_pos(const planet_t *p, double t_days, float out[3]) {
    double ph = fmod(t_days / p->period, 1.0);
    float M = p->m0 + TWO_PI * (float)ph;
    float E = M;
    for (int i = 0; i < 6; i++) E -= (E - p->e * sinf(E) - M) / (1 - p->e * cosf(E));
    orbit_point(p, E, out);
}

const char *planet_type_name(const planet_t *p) {
    switch (p->type) {
    case PT_DWARF: return "Dwarf planet";
    case PT_BARREN: return p->mass > 2 ? "Barren super-Earth" : "Barren world";
    case PT_DESERT: return p->mass > 2 ? "Desert super-Earth" : "Desert world";
    case PT_TERRAN: return p->mass > 2 ? "Terran super-Earth" : "Terran world";
    case PT_OCEAN: return "Ocean world";
    case PT_ICE: return p->mass < 0.02f ? "Icy dwarf" : "Ice world";
    case PT_LAVA: return "Lava world";
    case PT_VENUS: return "Greenhouse world";
    case PT_CARBON: return "Carbon world";
    case PT_IRON: return "Iron world";
    case PT_VOLCANIC: return "Volcanic world";
    case PT_ICEGIANT: return p->mass < 10 ? "Mini-Neptune" : "Ice giant";
    case PT_GASGIANT: return "Gas giant";
    default: return "Hot Jupiter";
    }
}

const char *atm_name(int atm) {
    static const char *n[] = { "none", "CO2", "N2", "N2-O2", "N2-CH4", "H2-He", "steam/CO2" };
    return n[atm];
}

/* Earth Similarity Index (Schulze-Makuch et al. 2011) */
float planet_esi(const planet_t *p) {
    float rad = p->radius, dens = p->mass / (rad * rad * rad), vesc = sqrtf(p->mass / rad);
    float x[4] = { rad, dens, vesc, p->tsurf }, x0[4] = { 1, 1, 1, 288 }, w[4] = { 0.57f, 1.07f, 0.70f, 5.58f };
    float esi = 1;
    for (int i = 0; i < 4; i++) esi *= powf(1 - fabsf((x[i] - x0[i]) / (x[i] + x0[i])), w[i] / 4.0f);
    return esi;
}

void planet_color(const planet_t *p, uint8_t *r, uint8_t *g, uint8_t *b) {
    static const uint8_t c[PT__N][3] = {
        {150, 140, 130}, {160, 155, 150}, {215, 160, 100}, {90, 160, 120}, {60, 120, 230}, {210, 230, 250},
        {255, 110, 40}, {235, 210, 140}, {70, 65, 75}, {175, 170, 165}, {235, 200, 70},
        {120, 190, 230}, {220, 180, 130}, {200, 90, 60}
    };
    if (p->type >= PT_ICEGIANT) {
        float a[3], b[3];
        giant_palette(p, a, b);
        *r = (uint8_t)((a[0] + b[0]) * 127); *g = (uint8_t)((a[1] + b[1]) * 127); *b = (uint8_t)((a[2] + b[2]) * 127);
        return;
    }
    /* each world a little its own colour */
    rng_t q = { p->seed ^ 0xC0108ull };
    float k[3];
    for (int i = 0; i < 3; i++) k[i] = 0.82f + 0.36f * rng_f(&q);
    int v[3];
    for (int i = 0; i < 3; i++) { v[i] = (int)(c[p->type][i] * k[i]); if (v[i] > 255) v[i] = 255; }
    *r = (uint8_t)v[0]; *g = (uint8_t)v[1]; *b = (uint8_t)v[2];
}

int planet_variant(const planet_t *p, int n) { return (int)((p->seed >> 23) % (uint64_t)n); }

void giant_palette(const planet_t *p, float a[3], float b[3]) {
    static const float GAS[7][6] = {
        { 0.62f, 0.42f, 0.28f, 0.93f, 0.86f, 0.74f },   /* Jupiter tan */
        { 0.78f, 0.68f, 0.48f, 0.92f, 0.86f, 0.66f },   /* Saturn gold */
        { 0.55f, 0.32f, 0.38f, 0.90f, 0.72f, 0.70f },   /* rose */
        { 0.35f, 0.48f, 0.40f, 0.78f, 0.84f, 0.70f },   /* sage, ammonia-poor */
        { 0.42f, 0.40f, 0.55f, 0.80f, 0.78f, 0.90f },   /* lavender haze */
        { 0.60f, 0.30f, 0.15f, 0.95f, 0.70f, 0.40f },   /* rust and amber */
        { 0.50f, 0.52f, 0.55f, 0.88f, 0.90f, 0.92f },   /* pale grey */
    };
    static const float ICE[4][6] = {
        { 0.25f, 0.42f, 0.82f, 0.40f, 0.60f, 0.90f },   /* deep blue */
        { 0.42f, 0.66f, 0.85f, 0.55f, 0.80f, 0.88f },   /* cyan */
        { 0.20f, 0.55f, 0.55f, 0.45f, 0.80f, 0.75f },   /* teal */
        { 0.38f, 0.38f, 0.75f, 0.62f, 0.60f, 0.92f },   /* indigo */
    };
    const float *c;
    if (p->type == PT_ICEGIANT) c = ICE[planet_variant(p, 4)];
    else if (p->type == PT_HOTJUP) {
        static const float H[3][6] = { { 0.20f, 0.08f, 0.07f, 0.45f, 0.20f, 0.12f },
                                       { 0.10f, 0.10f, 0.18f, 0.35f, 0.22f, 0.40f },
                                       { 0.30f, 0.12f, 0.05f, 0.70f, 0.40f, 0.15f } };
        c = H[planet_variant(p, 3)];
    } else c = GAS[planet_variant(p, 7)];
    for (int i = 0; i < 3; i++) { a[i] = c[i]; b[i] = c[3 + i]; }
}

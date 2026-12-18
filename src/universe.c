#include <math.h>
#include <stdio.h>
#include <string.h>
#include "universe.h"
#include "rng.h"
#include "deepsky.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

uint32_t galaxy_seed;
const char *(*name_hook)(int32_t sx, int32_t sy, int32_t sz, int idx, int body);
galaxy_t gals[NGAL_MAX];
int ngal = 48;
int cur_gal;
uint32_t universe_seed;
gpoint_t bg_pts[NBG];

static int   n_arms;
static double pitch_k, arm_rot;
static char  arm_names[4][16];
static char  region_buf[40];

/* ---------------- names ---------------- */
static const char *SYL[] = {
    "ka", "vel", "or", "thi", "mar", "sen", "du", "ra", "quo", "lin", "es", "tar",
    "ny", "bel", "cor", "ae", "io", "zan", "phe", "ul", "mon", "dra", "ky", "sol",
    "ven", "ith", "rho", "ga", "nex", "lo", "vi", "ser", "an", "tu", "ce", "xa",
    "bra", "um", "el", "shi", "ko", "ari", "ten", "yr", "qua", "mi", "dol", "fen"
};
#define NSYL ((int)(sizeof SYL / sizeof SYL[0]))

void make_name(uint64_t seed, char *out, int len) {
    rng_t r = { seed ^ 0x5EEDull };
    int n = 2 + (rng_u32(&r) % 3 == 0);
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        const char *s = SYL[rng_u32(&r) % NSYL];
        if ((int)(strlen(out) + strlen(s)) >= len) break;
        strcat(out, s);
    }
    if (out[0] >= 'a' && out[0] <= 'z') out[0] -= 32;
}


/* ---------------- galaxy shape ---------------- */
static inline double smooth(double a, double b, double x) {
    double t = (x - a) / (b - a);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return t * t * (3 - 2 * t);
}

/* 1 on the centre line of a spiral arm, falling to ~0 between arms.
 * Single precision: the RP2350 has a float unit but does doubles in software. */
static float arm_k, arm_r0;
static float arm_strength(double xd, double zd, int *idx) {
    float x = (float)xd, z = (float)zd;
    float r = sqrtf(x * x + z * z);
    if (r < 500) r = 500;
    float th = atan2f(z, x);
    float ph = (th - logf(r * 0.001f) * arm_k - arm_r0) * n_arms * 0.15915494f;
    float k = floorf(ph + 0.5f), f = ph - k;
    if (idx) {
        int i = (int)k % n_arms;
        if (i < 0) i += n_arms;
        *idx = i;
    }
    return expf(-(f * f) * 41.3223f);            /* 1 / (2 * 0.11^2) */
}

float galaxy_arm(double x, double z) { return arm_strength(x, z, NULL); }

static float arm_factor(double x, double z, float r) {
    float w = (float)smooth(3000, 9000, r);
    return (1 - w) + w * (0.3f + 1.4f * arm_strength(x, z, NULL));
}

double galaxy_density(double xd, double yd, double zd) {
    float x = (float)xd, y = (float)yd, z = (float)zd;
    float r = sqrtf(x * x + z * z);
    float rs = sqrtf(r * r + y * y * 2.5f);
    /* the disc term is the sum exp(-(r-26000)/9000 - |y|/700) folded into one exp */
    float disc = 0.004f * expf(-(r - 26000) * (1.0f / 9000) - fabsf(y) * (1.0f / 700)) * arm_factor(xd, zd, r);
    if (r > 45000) disc *= expf(-(r - 45000) * (1.0f / 2500));
    float bulge = rs < 40000 ? 1.5f * expf(-rs * (1.0f / 1100)) : 0;
    float halo = 3e-6f * expf(-rs * (1.0f / 20000));
    return disc + bulge + halo;
}

const char *galaxy_region(double x, double y, double z) {
    double r = sqrt(x * x + z * z);
    double rs = sqrt(r * r + y * y);
    if (rs < 2500) return "Galactic core";
    if (rs < 7000) return "Central bulge";
    if (fabs(y) > 4000 || r > 52000) return r > 52000 ? "Intergalactic void" : "Galactic halo";
    if (r > 44000) return "Outer rim";
    int idx;
    float a = arm_strength(x, z, &idx);
    if (a > 0.45f) snprintf(region_buf, sizeof region_buf, "%s Arm", arm_names[idx]);
    else snprintf(region_buf, sizeof region_buf, "Gap near %s Arm", arm_names[idx]);
    return region_buf;
}

/* ---------------- stellar physics ---------------- */
void temp_color(float T, uint8_t *r, uint8_t *g, uint8_t *b) {
    /* black-body approximation (Tanner Helland fit) */
    float t = T / 100.0f, R, G, B;
    if (t < 10) t = 10;
    if (t <= 66) R = 255; else R = 329.698727f * powf(t - 60, -0.1332047f);
    if (t <= 66) G = 99.4708025f * logf(t) - 161.1195681f; else G = 288.1221695f * powf(t - 60, -0.0755148f);
    if (t >= 66) B = 255; else if (t <= 19) B = 0; else B = 138.5177312f * logf(t - 10) - 305.0447927f;
    *r = (uint8_t)(R < 0 ? 0 : R > 255 ? 255 : R);
    *g = (uint8_t)(G < 0 ? 0 : G > 255 ? 255 : G);
    *b = (uint8_t)(B < 0 ? 0 : B > 255 ? 255 : B);
}

/* Kroupa initial mass function, 0.08 - 120 solar masses */
static float imf(rng_t *r) {
    float u = rng_f(r), v = rng_f(r);
    float a, b, al;
    if (u < 0.761f) { a = 0.08f; b = 0.5f; al = 1.3f; }
    else            { a = 0.5f;  b = 120.0f; al = 2.3f; }
    float e = 1.0f - al;
    return powf(powf(a, e) + v * (powf(b, e) - powf(a, e)), 1.0f / e);
}

static float ms_lum(float m) {
    if (m < 0.43f) return 0.23f * powf(m, 2.3f);
    if (m < 2.0f) return powf(m, 4.0f);
    if (m < 55.0f) return 1.4f * powf(m, 3.5f);
    return 32000.0f * m;
}

typedef struct { float mass, lum, radius, temp; uint8_t kind; } phys_t;

static void evolve(float m, float age, rng_t *r, phys_t *o) {
    float L0 = ms_lum(m);
    float tms = 10.0f * m / L0;                     /* main-sequence lifetime, Gyr */
    o->mass = m;
    if (age < tms) {
        float f = age / tms;
        o->kind = SK_MS;
        o->lum = L0 * (0.75f + 0.5f * f);
        o->radius = (m < 1 ? powf(m, 0.8f) : powf(m, 0.57f)) * (0.92f + 0.2f * f);
        o->temp = 5772.0f * powf(o->lum / (o->radius * o->radius), 0.25f);
        return;
    }
    if (age < tms * 1.12f) {
        if (m < 8) {
            o->kind = SK_GIANT;
            o->lum = rng_log(r, 30, 2500) * powf(m, 0.8f);
            o->temp = rng_range(r, 3400, 5100);
        } else {
            o->kind = SK_SUPERGIANT;
            o->lum = L0 * rng_range(r, 1.0f, 1.6f);
            o->temp = rng_f(r) < 0.6f ? rng_range(r, 3300, 4300) : rng_range(r, 8000, 26000);
            o->mass = m * 0.85f;
        }
        float tt = o->temp / 5772.0f;
        o->radius = sqrtf(o->lum) / (tt * tt);
        return;
    }
    float tcool = age - tms * 1.12f;
    if (m < 8) {
        o->kind = SK_WD;
        o->mass = 0.5f + 0.09f * (m - 1);
        if (o->mass < 0.5f) o->mass = 0.5f;
        if (o->mass > 1.3f) o->mass = 1.3f;
        o->radius = 0.0125f * powf(o->mass / 0.6f, -0.333f);
        o->temp = 9000.0f * powf(tcool + 0.01f, -0.35f);
        if (o->temp > 100000) o->temp = 100000;
        if (o->temp < 3800) o->temp = 3800;
    } else if (m < 25) {
        o->kind = SK_NS;
        o->mass = rng_range(r, 1.2f, 2.0f);
        o->radius = 1.44e-5f;
        o->temp = rng_log(r, 1e5f, 1e6f);
    } else {
        o->kind = SK_BH;
        o->mass = m * rng_range(r, 0.25f, 0.5f);
        if (o->mass < 5) o->mass = 5;
        o->radius = 4.24e-6f * o->mass;       /* event horizon */
        o->temp = 0;
        o->lum = 0;
        return;
    }
    float tt = o->temp / 5772.0f;
    o->lum = o->radius * o->radius * tt * tt * tt * tt;
}

static void spectral(const phys_t *p, char *o) {
    static const struct { char c; float lo, hi; } cls[] = {
        {'O', 30000, 50000}, {'B', 10000, 30000}, {'A', 7500, 10000}, {'F', 6000, 7500},
        {'G', 5200, 6000}, {'K', 3700, 5200}, {'M', 2300, 3700}
    };
    if (p->kind == SK_BH) { strcpy(o, "BH"); return; }
    if (p->kind == SK_NS) { strcpy(o, "NS"); return; }
    if (p->kind == SK_WD) {
        int s = (int)(50400.0f / p->temp + 0.5f);
        snprintf(o, 8, "DA%d", s > 9 ? 9 : s);
        return;
    }
    int i = 0;
    while (i < 6 && p->temp < cls[i].lo) i++;
    float T = p->temp > cls[i].hi ? cls[i].hi : p->temp < cls[i].lo ? cls[i].lo : p->temp;
    int sub = (int)(10.0f * (cls[i].hi - T) / (cls[i].hi - cls[i].lo));
    if (sub > 9) sub = 9;
    const char *lc = p->kind == SK_MS ? "V" : p->kind == SK_GIANT ? "III" : "I";
    snprintf(o, 8, "%c%d %s", cls[i].c, sub, lc);
}

const char *star_kind_name(int kind) {
    switch (kind) {
    case SK_MS: return "Main-sequence star";
    case SK_GIANT: return "Red giant";
    case SK_SUPERGIANT: return "Supergiant";
    case SK_WD: return "White dwarf";
    case SK_NS: return "Neutron star";
    default: return "Black hole";
    }
}

/* ---------------- sectors ---------------- */
int sector_count(int32_t sx, int32_t sy, int32_t sz) {
    double cx = (sx + 0.5) * SECTOR_LY, cy = (sy + 0.5) * SECTOR_LY, cz = (sz + 0.5) * SECTOR_LY;
    double lam = galaxy_density(cx, cy, cz) * SECTOR_LY * SECTOR_LY * SECTOR_LY;
    rng_t r = { hash4(galaxy_seed, sx, sy, sz, -1) };
    int n = rng_poisson(&r, (float)lam);
    return n > SECTOR_MAX ? SECTOR_MAX : n;
}

/* Physics only (no text): what the star field needs. Leaves the generator
 * state in *rp so star_gen can carry on with the names. */
static void star_core(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx, rng_t *rp) {
    memset(s, 0, sizeof *s);
    s->sx = sx; s->sy = sy; s->sz = sz; s->idx = idx;
    s->seed = hash4(galaxy_seed, sx, sy, sz, idx);
    rng_t r = { s->seed };
    s->c_spec[0] = 0;
    s->x = (sx + rng_f(&r)) * SECTOR_LY;
    s->y = (sy + rng_f(&r)) * SECTOR_LY;
    s->z = (sz + rng_f(&r)) * SECTOR_LY;

    float fx = (float)s->x, fy = (float)s->y, fz = (float)s->z;
    float rr = sqrtf(fx * fx + fz * fz), rs = sqrtf(rr * rr + fy * fy);
    float arm = rr > 3000 ? arm_strength(s->x, s->z, NULL) : 0;
    float m = imf(&r);
    float age;
    if (rs < 6000 || fabsf(fy) > 3000) age = rng_range(&r, 7.0f, 12.5f);          /* old bulge / halo */
    else if (rng_f(&r) < 0.3f * arm) age = 0.002f + 0.25f * rng_f(&r) * rng_f(&r);   /* young arm stars */
    else age = rng_range(&r, 0.05f, 12.0f);
    s->age = age;

    phys_t p;
    evolve(m, age, &r, &p);
    s->mass = p.mass; s->lum = p.lum; s->radius = p.radius; s->temp = p.temp; s->kind = p.kind;
    if (p.kind == SK_BH) { s->r = 90; s->g = 60; s->b = 140; }
    else temp_color(p.temp, &s->r, &s->g, &s->b);

    /* companion: multiplicity rises with mass */
    float pbin = 0.25f + 0.35f * (m > 2 ? 1 : m / 2);
    if (rng_f(&r) < pbin && p.kind != SK_BH) {
        float cm = m * rng_range(&r, 0.1f, 1.0f);
        if (cm < 0.08f) cm = 0.08f;
        phys_t c;
        evolve(cm, age, &r, &c);
        s->binary = 1;
        s->c_mass = c.mass; s->c_lum = c.lum; s->c_radius = c.radius; s->c_temp = c.temp; s->c_kind = c.kind;
        s->c_sep = rng_log(&r, 0.05f, 2000.0f);
        if (c.kind == SK_BH) { s->cr = 90; s->cg = 60; s->cb = 140; }
        else temp_color(c.temp, &s->cr, &s->cg, &s->cb);
    }
    *rp = r;

    /* variability, from a separate stream so nothing above changes */
    rng_t v = { s->seed ^ 0x7A11AB1Eull };
    float u = rng_f(&v);
    if (s->kind == SK_NS) {
        if (u < 0.7f) { s->var = VAR_PULSAR; s->var_period = rng_log(&v, 0.0015f, 4.0f) / 86400.0f; }
    } else if ((s->kind == SK_GIANT || s->kind == SK_SUPERGIANT) && s->temp < 3600) {
        if (u < 0.3f) { s->var = VAR_MIRA; s->var_period = rng_range(&v, 80, 600); }
    } else if (s->kind == SK_SUPERGIANT || (s->kind == SK_GIANT && s->mass > 3)) {
        if (u < 0.35f) { s->var = VAR_CEPHEID; s->var_period = rng_log(&v, 1, 60); }
    } else if (s->kind == SK_GIANT && s->mass < 1.2f && age > 9) {
        if (u < 0.2f) { s->var = VAR_RRLYR; s->var_period = rng_range(&v, 0.3f, 0.9f); }
    } else if (s->kind == SK_MS && s->mass < 0.45f) {
        if (u < 0.06f) { s->var = VAR_FLARE; s->var_period = rng_log(&v, 0.5f, 6); }
    }
    if (!s->var && s->binary && rng_f(&v) < 0.05f) { s->var = VAR_ECLIPSE; s->var_period = rng_log(&v, 0.4f, 30); }
}

void star_gen_lite(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx) {
    rng_t r;
    star_core(s, sx, sy, sz, idx, &r);
}

void star_gen(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx) {
    rng_t r;
    star_core(s, sx, sy, sz, idx, &r);
    phys_t p = { s->mass, s->lum, s->radius, s->temp, s->kind };
    spectral(&p, s->spec);
    if (s->binary) {
        phys_t c = { s->c_mass, s->c_lum, s->c_radius, s->c_temp, s->c_kind };
        spectral(&c, s->c_spec);
    }

    uint32_t catnum = (uint32_t)(hash4(galaxy_seed, sx, sy, sz, -7) % 90000u) + 10000u;
    snprintf(s->cat, sizeof s->cat, "PSC %05u-%d", (unsigned)catnum, idx);
    if (s->lum > 5 || rng_u32(&r) % 4 == 0) make_name(s->seed, s->name, 12);
    else strcpy(s->name, s->cat);
    const char *o = name_hook ? name_hook(sx, sy, sz, idx, 0) : NULL;
    if (o) snprintf(s->name, sizeof s->name, "%s", o);
}

/* ---------------- variable stars ---------------- */
const char *var_name(int v) {
    static const char *const N[] = { "", "Cepheid variable", "RR Lyrae variable", "Mira variable",
                                     "Eclipsing binary", "Pulsar", "Flare star" };
    return v >= 0 && v <= VAR_FLARE ? N[v] : "";
}

float var_visual_period(const star_t *s) {
    if (s->var == VAR_PULSAR) {
        float p = s->var_period * 86400.0f;
        return p < 0.2f ? 0.2f : p > 4 ? 4 : p;
    }
    return 1.2f + 1.4f * log10f(s->var_period + 1);
}

float var_dlog(int var, float t) {
    switch (var) {
    case VAR_CEPHEID: return 0.35f * (t < 0.15f ? -0.5f + t / 0.15f : 0.5f - (t - 0.15f) / 0.85f);
    case VAR_RRLYR:   return 0.3f * (t < 0.1f ? -0.5f + t / 0.1f : 0.5f - (t - 0.1f) / 0.9f);
    case VAR_MIRA:    return 0.5f * sinf(t * 6.2831853f);
    case VAR_ECLIPSE: {
        float d = fabsf(t - 0.04f), e = fabsf(t - 0.54f);
        return d < 0.04f ? -0.4f * (1 - d / 0.04f) : e < 0.04f ? -0.12f * (1 - e / 0.04f) : 0;
    }
    case VAR_PULSAR:  return t < 0.08f ? 5.5f : -1.0f;     /* the beam sweeps past */
    case VAR_FLARE:   return t < 0.06f ? 1.3f * (1 - t / 0.06f) : 0;
    default: return 0;
    }
}

/* ---------------- the universe ---------------- */
/* Galaxies sit one to a cell of a 16x16x16 grid of 1.15 Mly cells, in cells
 * picked by a scrambling of the galaxy's number, at a random spot inside the
 * middle 80% of the cell. So the spread is even and random-looking, with no
 * clumping toward home, and no two galaxies are ever closer than ~230 kly
 * (their discs are 100 kly across). Galaxy 0, home, is at the centre. */
#define GCELL 1.15e6
static uint32_t cell_perm(uint32_t i, uint64_t key) {   /* a shuffle of 0..4095 */
    uint32_t l = i >> 6, r = i & 63;
    for (int k = 0; k < 4; k++) {
        uint32_t t = r;
        r = l ^ (uint32_t)(mix64(key + (uint64_t)k * 0x9E37ull + r) & 63);
        l = t;
    }
    return (l << 6) | r;
}

int16_t sc_x, sc_y, sc_z;
uint32_t sc_seed;

uint32_t sc_seed_of(int x, int y, int z) {
    if (!x && !y && !z) return universe_seed;               /* home: as before superclusters */
    return (uint32_t)hash4(universe_seed, x, y, z, -9);
}

int sc_exists(int x, int y, int z) {
    if (!x && !y && !z) return 1;
    return hash4(universe_seed, x, y, z, -11) % 100 >= 33;
}

void sc_jitter(int x, int y, int z, float j[3]) {
    j[0] = j[1] = j[2] = 0;
    if (!x && !y && !z) return;
    rng_t r = { hash4(universe_seed, x, y, z, -10) };
    j[0] = rng_range(&r, -1, 1) * (float)SC_JITTER;
    j[1] = rng_range(&r, -1, 1) * (float)SC_JITTER;
    j[2] = rng_range(&r, -1, 1) * (float)SC_JITTER;
}

void sc_center(int x, int y, int z, double o[3]) {
    float j[3];
    sc_jitter(x, y, z, j);
    o[0] = x * SC_CELL + j[0]; o[1] = y * SC_CELL + j[1]; o[2] = z * SC_CELL + j[2];
}

uint32_t gal_seed(int i) { return i ? (uint32_t)mix64(((uint64_t)sc_seed << 12) + (uint64_t)i) : sc_seed; }

void sc_enter(int x, int y, int z) {
    sc_x = (int16_t)x; sc_y = (int16_t)y; sc_z = (int16_t)z;
    sc_seed = sc_seed_of(x, y, z);
    uint64_t key = mix64(sc_seed * 104729ull + 77);
    const uint32_t home = (8u << 8) | (8u << 4) | 8u;            /* cell (0,0,0) */
    gals[0].x = gals[0].y = gals[0].z = 0;
    for (int i = 1; i < ngal; i++) {
        uint32_t c = cell_perm((uint32_t)i, key);
        if (c == home) c = cell_perm(0, key);                     /* galaxy 0 took the home cell */
        rng_t r = { mix64(key ^ ((uint64_t)i << 20)) };
        int cx = (int)(c >> 8) - 8, cy = (int)((c >> 4) & 15) - 8, cz = (int)(c & 15) - 8;
        gals[i].x = (int16_t)((cx + rng_range(&r, -0.4f, 0.4f)) * GCELL / GAL_UNIT);
        gals[i].y = (int16_t)((cy + rng_range(&r, -0.4f, 0.4f)) * GCELL / GAL_UNIT);
        gals[i].z = (int16_t)((cz + rng_range(&r, -0.4f, 0.4f)) * GCELL / GAL_UNIT);
    }
}

void universe_init(uint32_t useed, int count) {
    universe_seed = useed;
    ngal = count < 1 ? 1 : count > NGAL_MAX ? NGAL_MAX : count;
    sc_enter(0, 0, 0);
    galaxy_enter(0);
}


void gal_color(int i, uint8_t *r, uint8_t *g, uint8_t *b) {
    float warm = (float)(mix64(gal_seed(i) * 3ull + 11) & 1023) / 1023.0f;
    *r = (uint8_t)(200 + 55 * warm); *g = (uint8_t)(200 + 20 * warm); *b = (uint8_t)(255 - 70 * warm);
}

void galaxy_enter(int i) {
    cur_gal = i;
    galaxy_init(gal_seed(i));
}

/* ---------------- whole galaxy ---------------- */
void galaxy_init(uint32_t seed) {
    galaxy_seed = seed;
    dso_init(seed);
    rng_t r = { mix64(seed * 7919ull + 1) };
    n_arms = 2 + (int)(rng_u32(&r) % 3);
    pitch_k = 1.0 / tan(rng_range(&r, 11.0f, 19.0f) * M_PI / 180.0);
    arm_rot = rng_f(&r) * 2 * M_PI;
    arm_k = (float)pitch_k; arm_r0 = (float)arm_rot;
    for (int i = 0; i < 4; i++) make_name(mix64(seed + 100 + i), arm_names[i], 11);

    int i = 0;
    while (i < NBG) {
        double x, y, z;
        float cr, cg, cb;
        if (rng_f(&r) < 0.17f) {                 /* bulge: old, warm light */
            x = rng_normal(&r) * 1900; z = rng_normal(&r) * 1900; y = rng_normal(&r) * 1200;
            cr = 255; cg = rng_range(&r, 185, 215); cb = rng_range(&r, 120, 160);
        } else {                                 /* disc */
            double u1 = rng_f(&r) + 1e-6, u2 = rng_f(&r) + 1e-6;
            double rr = -9000.0 * log(u1 * u2);
            if (rr > 52000) continue;
            double th = rng_f(&r) * 2 * M_PI;
            x = rr * cos(th); z = rr * sin(th);
            double h = -450.0 * log(rng_f(&r) + 1e-6);
            y = rng_f(&r) < 0.5f ? h : -h;
            float a = arm_strength(x, z, NULL);
            double w = smooth(3000, 9000, rr);
            double af = (1 - w) + w * (0.3 + 1.4 * a);
            if (rng_f(&r) * 1.7f > af) continue;
            float t = (float)(a * w);
            if (t > 0.6f && rng_f(&r) < 0.05f) { cr = 255; cg = 110; cb = 150; }   /* glowing nebula */
            else {
                cr = 255 - 105 * t; cg = 225 - 40 * t; cb = 190 + 65 * t;
            }
        }
        bg_pts[i].x = (int16_t)(x / 2);
        bg_pts[i].y = (int16_t)(y / 2);
        bg_pts[i].z = (int16_t)(z / 2);
        bg_pts[i].col = (uint16_t)((((int)cr & 0xF8) << 8) | (((int)cg & 0xFC) << 3) | ((int)cb >> 3));
        i++;
    }
}

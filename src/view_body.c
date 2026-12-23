/* Close-up of a planet or star: a lit, rotating globe with a procedural
 * surface, plus its data sheet. The surface is baked once into a 256x128
 * equirectangular texture; a per-pixel lookup table maps the screen disc onto
 * it, so each frame costs one table walk. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "app.h"
#include "gfx.h"
#include "keys.h"
#include "platform.h"
#include "rng.h"

#define TW 512
#define TH 256
/* The globe is drawn at full resolution, sized to the space above the data
 * sheet; the sheet itself is in UI space. */
static int gr = 78, gcx = 160, gcy = 104, sheet_y = 196, lay_w, lay_h;
#define GR gr                 /* globe radius, px */
#define GCX gcx
#define GCY gcy
#define BK (gr / 78.0f)       /* scale of the fixed-size extras */
static void body_layout(void) {
    int uw = scr_w / ui_s, uh = scr_h / ui_s;
    sheet_y = uh - 124;                                /* UI units */
    int r = 64 * sheet_y / 196;
    if (r > uw / 2 - 10) r = uw / 2 - 10;
    gr = r * ui_s; gcx = scr_w / 2; gcy = (sheet_y * 104 / 196) * ui_s;
    lay_w = scr_w; lay_h = scr_h;
}

typedef struct __attribute__((packed)) { uint16_t u; uint8_t v, shade, rim; } tpix_t;

static uint16_t *tex;
static tpix_t *tab;
static int ntab;
static uint16_t rot;
static float spin_rate = 1.0f;
static float tilt_v, roll_v;      /* how the axis is presented to the viewer */
static uint32_t nseed;
static uint8_t atm_r, atm_g, atm_b;
static int amb;                   /* ambient light (night side glow), 0..255 */
static int ring_on;
static int body_dirty;            /* everything but the turning globe must be redrawn */
static uint8_t ring_r, ring_g, ring_b;

/* ---------------- noise ---------------- */
static inline float lat_val(int x, int y, int z) {
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u ^ nseed;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return (h & 0xFFFF) * (1.0f / 65535.0f);
}

static float vnoise(float x, float y, float z) {
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float fx = x - ix, fy = y - iy, fz = z - iz;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    float a = lat_val(ix, iy, iz),         b = lat_val(ix + 1, iy, iz);
    float c = lat_val(ix, iy + 1, iz),     d = lat_val(ix + 1, iy + 1, iz);
    float e = lat_val(ix, iy, iz + 1),     f = lat_val(ix + 1, iy, iz + 1);
    float g = lat_val(ix, iy + 1, iz + 1), h = lat_val(ix + 1, iy + 1, iz + 1);
    float x1 = a + (b - a) * fx, x2 = c + (d - c) * fx, x3 = e + (f - e) * fx, x4 = g + (h - g) * fx;
    float y1 = x1 + (x2 - x1) * fy, y2 = x3 + (x4 - x3) * fy;
    return y1 + (y2 - y1) * fz;
}

static float fbm(float x, float y, float z, int oct) {
    float s = 0, a = 0.5f, n = 0;
    for (int i = 0; i < oct; i++) {
        s += a * vnoise(x, y, z);
        n += a;
        x = x * 2.03f + 17.1f; y = y * 2.03f + 3.7f; z = z * 2.03f + 9.3f;
        a *= 0.5f;
    }
    return s / n;
}

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothf(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

typedef struct { float r, g, b; } col_t;
static col_t C(float r, float g, float b) { col_t c = { r, g, b }; return c; }
static col_t mixc(col_t a, col_t b, float t) { return C(mixf(a.r, b.r, t), mixf(a.g, b.g, t), mixf(a.b, b.b, t)); }

/* ---------------- surfaces ---------------- */
#define NCRATER 36
static float crater[NCRATER][4];

static col_t surface(const planet_t *p, float x, float y, float z, float lat) {
    float alat = fabsf(lat);
    switch (p->type) {
    case PT_TERRAN: case PT_OCEAN: {
        float h = fbm(x * 1.8f, y * 1.8f, z * 1.8f, 6);
        float sea = p->type == PT_OCEAN ? 0.66f : 0.38f + 0.3f * p->water;
        float ice_lat = clampf((p->tsurf - 235.0f) / 70.0f, 0.25f, 1.0f) * 1.5708f;
        col_t c;
        if (h < sea) {
            float d = smoothf(sea - 0.12f, sea, h);
            static const float SEA[4][6] = { { 0.02f, 0.07f, 0.26f, 0.06f, 0.30f, 0.50f }, { 0.01f, 0.12f, 0.20f, 0.05f, 0.42f, 0.45f },
                                             { 0.03f, 0.05f, 0.18f, 0.12f, 0.22f, 0.48f }, { 0.04f, 0.10f, 0.12f, 0.15f, 0.35f, 0.30f } };
            const float *q = SEA[planet_variant(p, 4)];
            c = mixc(C(q[0], q[1], q[2]), C(q[3], q[4], q[5]), d);
        } else {
            float t = smoothf(sea, sea + 0.25f, h);
            col_t low, high = C(0.48f, 0.42f, 0.36f);
            static const col_t LIFE[6] = { { 0.16f, 0.38f, 0.12f }, { 0.10f, 0.30f, 0.16f }, { 0.35f, 0.18f, 0.30f },
                                           { 0.45f, 0.20f, 0.12f }, { 0.30f, 0.35f, 0.10f }, { 0.12f, 0.25f, 0.32f } };
            if (p->life == LIFE_COMPLEX) low = p->tsurf > 305 ? C(0.55f, 0.45f, 0.25f) : LIFE[planet_variant(p, 6)];
            else if (p->life == LIFE_MICROBIAL) low = C(0.38f, 0.30f, 0.28f);
            else low = C(0.45f, 0.36f, 0.28f);
            c = mixc(low, high, t);
            if (h > sea + 0.22f) c = mixc(c, C(0.9f, 0.9f, 0.92f), smoothf(sea + 0.22f, sea + 0.3f, h));
        }
        float wob = (fbm(x * 4, y * 4, z * 4, 3) - 0.5f) * 0.25f;
        if (alat + wob > ice_lat) c = C(0.9f, 0.93f, 0.97f);
        float cl = fbm(x * 2.6f + 40, y * 5.0f, z * 2.6f, 5);
        float cov = clampf(0.35f + p->pressure * 0.1f, 0.3f, 0.6f);
        float a = smoothf(1 - cov - 0.1f, 1 - cov + 0.12f, cl) * 0.9f;
        return mixc(c, C(0.95f, 0.95f, 0.97f), a);
    }
    case PT_DESERT: {
        float h = fbm(x * 2.2f, y * 2.2f, z * 2.2f, 6);
        static const float DES[4][6] = { { 0.50f, 0.30f, 0.17f, 0.82f, 0.62f, 0.40f }, { 0.55f, 0.20f, 0.10f, 0.85f, 0.45f, 0.25f },
                                         { 0.45f, 0.42f, 0.30f, 0.85f, 0.80f, 0.62f }, { 0.40f, 0.36f, 0.38f, 0.75f, 0.68f, 0.66f } };
        const float *q = DES[planet_variant(p, 4)];
        col_t c = mixc(C(q[0], q[1], q[2]), C(q[3], q[4], q[5]), h);
        float dune = sinf((x + y * 0.3f) * 40 + h * 12) * 0.5f + 0.5f;
        c = mixc(c, C(0.88f, 0.70f, 0.48f), dune * 0.15f);
        if (alat > 1.35f && p->tsurf < 260) c = mixc(c, C(0.92f, 0.9f, 0.88f), 0.8f);
        return c;
    }
    case PT_CARBON: {                 /* graphite plains, tar lowlands, diamond-bright peaks */
        float h = fbm(x * 2.4f, y * 2.4f, z * 2.4f, 6);
        col_t c = mixc(C(0.06f, 0.05f, 0.05f), C(0.30f, 0.28f, 0.30f), h);
        if (h < 0.4f) c = mixc(C(0.10f, 0.06f, 0.03f), c, smoothf(0.32f, 0.4f, h));
        if (h > 0.68f) c = mixc(c, C(0.75f, 0.80f, 0.85f), smoothf(0.68f, 0.76f, h));
        return c;
    }
    case PT_VOLCANIC: {               /* sulfur plains, dark lava flows, glowing vents */
        float h = fbm(x * 2.8f, y * 2.8f, z * 2.8f, 5);
        float r = 1 - fabsf(fbm(x * 4, y * 4, z * 4, 4) - 0.5f) * 2;
        col_t c = mixc(C(0.75f, 0.62f, 0.20f), C(0.95f, 0.88f, 0.50f), h);
        c = mixc(c, C(0.55f, 0.30f, 0.12f), smoothf(0.55f, 0.75f, fbm(x * 6 + 9, y * 6, z * 6, 3)) * 0.6f);
        c = mixc(c, C(0.12f, 0.09f, 0.08f), smoothf(0.8f, 0.9f, r));
        float v = fbm(x * 9 + 3, y * 9, z * 9, 2);
        if (v > 0.74f) c = mixc(c, C(1.0f, 0.4f, 0.1f), smoothf(0.74f, 0.8f, v));
        return c;
    }
    case PT_BARREN: case PT_DWARF: case PT_ICE: case PT_IRON: {
        if (p->type == PT_IRON) {     /* metal-rich: bright, steely, heavily cratered */
            float h = fbm(x * 3, y * 3, z * 3, 5);
            col_t c = mixc(C(0.35f, 0.34f, 0.36f), C(0.72f, 0.70f, 0.68f), h);
            for (int i = 0; i < NCRATER; i++) {
                float d = x * crater[i][0] + y * crater[i][1] + z * crater[i][2], rr = crater[i][3];
                if (d < 1 - rr * rr * 0.6f) continue;
                float ang = acosf(clampf(d, -1, 1)) / rr;
                if (ang < 0.85f) c = C(c.r * 0.6f, c.g * 0.6f, c.b * 0.62f);
                else if (ang < 1.1f) c = C(clampf(c.r * 1.35f, 0, 1), clampf(c.g * 1.3f, 0, 1), clampf(c.b * 1.25f, 0, 1));
            }
            return c;
        }
        int icy = p->type == PT_ICE;
        float h = fbm(x * 2.5f, y * 2.5f, z * 2.5f, 5);
        static const float ROCK[4][3] = { { 1, 1, 1 }, { 1.12f, 0.95f, 0.85f }, { 0.9f, 0.95f, 1.05f }, { 1.08f, 1.0f, 0.82f } };
        static const float ICEC[3][3] = { { 1, 1, 1 }, { 1.05f, 0.92f, 0.90f }, { 0.88f, 0.98f, 1.02f } };
        const float *t = icy ? ICEC[planet_variant(p, 3)] : ROCK[planet_variant(p, 4)];
        col_t c = icy ? mixc(C(0.62f, 0.70f, 0.78f), C(0.93f, 0.95f, 0.98f), h)
                      : mixc(C(0.28f, 0.26f, 0.25f), C(0.62f, 0.58f, 0.55f), h);
        c = C(c.r * t[0], c.g * t[1], c.b * t[2]);
        if (icy) {
            float r = 1 - fabsf(fbm(x * 3, y * 3, z * 3, 4) - 0.5f) * 2;
            if (r > 0.94f) c = mixc(c, C(0.55f, 0.38f, 0.30f), smoothf(0.94f, 0.99f, r));
        }
        for (int i = 0; i < NCRATER; i++) {
            float d = x * crater[i][0] + y * crater[i][1] + z * crater[i][2];
            float rr = crater[i][3];
            if (d < 1 - rr * rr * 0.6f) continue;
            float ang = acosf(clampf(d, -1, 1)) / rr;
            if (ang < 0.85f) c = mixc(c, C(c.r * 0.7f, c.g * 0.7f, c.b * 0.7f), 0.7f);
            else if (ang < 1.1f) c = mixc(c, C(c.r * 1.3f, c.g * 1.3f, c.b * 1.3f), 0.6f);
        }
        return C(clampf(c.r, 0, 1), clampf(c.g, 0, 1), clampf(c.b, 0, 1));
    }
    case PT_LAVA: {
        float h = fbm(x * 2.5f, y * 2.5f, z * 2.5f, 5);
        float r = 1 - fabsf(fbm(x * 3.5f, y * 3.5f, z * 3.5f, 5) - 0.5f) * 2;
        col_t c = mixc(C(0.10f, 0.07f, 0.06f), C(0.25f, 0.18f, 0.15f), h);
        float glow = smoothf(0.86f, 0.98f, r);
        return mixc(c, C(1.0f, 0.45f, 0.08f), glow);
    }
    case PT_VENUS: {
        float n = fbm(x * 1.5f, y * 4.0f, z * 1.5f, 5);
        float band = sinf(lat * 6 + n * 4) * 0.5f + 0.5f;
        return mixc(C(0.80f, 0.68f, 0.42f), C(0.96f, 0.90f, 0.70f), band * 0.6f + n * 0.4f);
    }
    default: {   /* giants: banded atmospheres */
        float turb = fbm(x * 2.5f, y * 2.5f, z * 2.5f, 5);
        float nb = p->type == PT_ICEGIANT ? 5 : 9 + (nseed & 7);
        float band = sinf(lat * nb + turb * 3.2f) * 0.5f + 0.5f;
        float fine = sinf(lat * nb * 3.1f + turb * 6) * 0.5f + 0.5f;
        col_t c;
        {
            float pa[3], pb[3];
            giant_palette(p, pa, pb);
            col_t a = C(pa[0], pa[1], pa[2]), b = C(pb[0], pb[1], pb[2]);
            c = p->type == PT_ICEGIANT ? mixc(a, b, band * 0.5f + fine * 0.15f)
              : p->type == PT_HOTJUP ? mixc(a, b, band) : mixc(a, b, band * 0.8f + fine * 0.2f);
        }
        /* one great storm */
        float sl = 0.35f * ((nseed >> 8 & 1) ? 1 : -1);
        float sx = cosf(sl), sy = sinf(sl);
        float dx = x - sx, dy = (y - sy) * 2.2f, dz = z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < 0.03f) c = mixc(c, p->type == PT_ICEGIANT ? C(0.15f, 0.25f, 0.55f) : C(0.75f, 0.35f, 0.22f), smoothf(0.03f, 0.012f, d2));
        return c;
    }
    }
}

static col_t star_surface(float x, float y, float z) {
    float g = fbm(x * 14, y * 14, z * 14, 3);
    float k = 0.82f + 0.3f * g;
    return C(A.star.r / 255.0f * k, A.star.g / 255.0f * k, A.star.b / 255.0f * k);
}

static void bake(const planet_t *p) {
    for (int v = 0; v < TH; v++) {
        float lat = ((v + 0.5f) / TH - 0.5f) * 3.14159265f;
        float cl = cosf(lat), sl = sinf(lat);
        for (int u = 0; u < TW; u++) {
            float lon = (u + 0.5f) / TW * 6.2831853f;
            float x = cl * cosf(lon), y = sl, z = cl * sinf(lon);
            col_t c = p ? surface(p, x, y, z, lat) : star_surface(x, y, z);
            tex[v * TW + u] = rgb565((int)(clampf(c.r, 0, 1) * 255), (int)(clampf(c.g, 0, 1) * 255),
                                     (int)(clampf(c.b, 0, 1) * 255));
        }
    }
}

static void build_table(int is_star) {
    float L[3] = { -0.55f, 0.30f, 0.78f };
    float ll = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    L[0] /= ll; L[1] /= ll; L[2] /= ll;
    float ct = cosf(tilt_v), st = sinf(tilt_v), cr = cosf(roll_v), sr = sinf(roll_v);
    ntab = 0;
    for (int y = -GR; y <= GR; y++) {
        for (int x = -GR; x <= GR; x++) {
            if (x * x + y * y > GR * GR) continue;
            float nx = (x + 0.5f) / GR, ny = -(y + 0.5f) / GR;
            float q = 1 - nx * nx - ny * ny;
            float nz = q > 0 ? sqrtf(q) : 0;
            float rx = nx * cr + ny * sr, ry = -nx * sr + ny * cr;      /* undo screen roll */
            float by = ry * ct + nz * st, bz = -ry * st + nz * ct, bx = rx;
            float lat = asinf(clampf(by, -1, 1)), lon = atan2f(bz, bx);
            tpix_t *t = &tab[ntab++];
            t->u = (uint16_t)(int)((lon / 6.2831853f + 1.0f) * 65536.0f);
            int v = (int)((lat / 3.14159265f + 0.5f) * TH);
            t->v = (uint8_t)(v < 0 ? 0 : v > TH - 1 ? TH - 1 : v);
            if (is_star) {
                t->shade = (uint8_t)(255 * (0.35f + 0.65f * powf(nz, 0.5f)));
                t->rim = 0;
            } else {
                float d = nx * L[0] + ny * L[1] + nz * L[2];
                float s = d > 0 ? powf(d, 0.85f) : 0;
                t->shade = (uint8_t)(255 * s);
                float rim = powf(1 - nz, 3.0f) * clampf(d + 0.35f, 0, 1);
                t->rim = (uint8_t)(255 * clampf(rim, 0, 1));
            }
        }
    }
}

/* ---------------- setup ---------------- */
static void setup(void) {
    tex = (uint16_t *)arena;
    tab = (tpix_t *)(arena + TW * TH * sizeof(uint16_t));
    ring_on = 0;
    amb = 6;
    atm_r = atm_g = atm_b = 0;
    if (A.sel == 0) {
        nseed = (uint32_t)A.star.seed;
        tilt_v = 0.25f; roll_v = 0;
        bake(NULL);
        build_table(1);
        return;
    }
    planet_t *p = &A.sys.p[A.sel - 1];
    nseed = (uint32_t)p->seed;
    rng_t r = { p->seed ^ 0xC0FFEEull };
    for (int i = 0; i < NCRATER; i++) {
        float x = rng_normal(&r), y = rng_normal(&r), z = rng_normal(&r), l = sqrtf(x * x + y * y + z * z) + 1e-6f;
        crater[i][0] = x / l; crater[i][1] = y / l; crater[i][2] = z / l;
        crater[i][3] = rng_log(&r, 0.03f, 0.25f);
    }
    tilt_v = 0.12f + clampf(p->tilt, 0, 90) * 0.006f;
    roll_v = (p->tilt > 45 ? 0.9f : 0.25f) * (rng_f(&r) < 0.5f ? -1 : 1);
    switch (p->atm) {
    case ATM_N2: case ATM_N2O2: atm_r = 90; atm_g = 150; atm_b = 255; break;
    case ATM_CO2: atm_r = 230; atm_g = 190; atm_b = 120; break;
    case ATM_N2CH4: atm_r = 200; atm_g = 160; atm_b = 90; break;
    case ATM_H2HE: atm_r = 150; atm_g = 180; atm_b = 220; break;
    case ATM_STEAM: atm_r = 255; atm_g = 140; atm_b = 80; break;
    default: break;
    }
    if (p->type == PT_LAVA) amb = 40;
    if (p->type == PT_VOLCANIC) amb = 12;
    if (p->type == PT_HOTJUP) amb = 30;
    if (p->rings) {
        ring_on = 1;
        float t = rng_f(&r);
        ring_r = (uint8_t)(150 + 60 * t); ring_g = (uint8_t)(140 + 50 * t); ring_b = (uint8_t)(120 + 40 * t);
        if (p->type == PT_ICEGIANT) { ring_r = 110; ring_g = 115; ring_b = 125; }
    }
    bake(p);
    build_table(0);
}

/* A planet's baked surface for free flight (its own buffer, so the flight
 * view's arena is untouched). The last one is kept. */
const uint16_t *planet_texture(const planet_t *p, int *w, int *h) {
    static uint16_t *buf;
    static uint64_t key;
    *w = TW; *h = TH;
    if (!buf) { buf = malloc(TW * TH * sizeof(uint16_t)); key = 0; if (!buf) return NULL; }
    if (key == p->seed + 1) return buf;
    key = p->seed + 1;
    uint16_t *keep = tex;
    nseed = (uint32_t)p->seed;
    rng_t r = { p->seed ^ 0xC0FFEEull };
    for (int i = 0; i < NCRATER; i++) {
        float x = rng_normal(&r), y = rng_normal(&r), z = rng_normal(&r), l = sqrtf(x * x + y * y + z * z) + 1e-6f;
        crater[i][0] = x / l; crater[i][1] = y / l; crater[i][2] = z / l;
        crater[i][3] = rng_log(&r, 0.03f, 0.25f);
    }
    tex = buf;
    bake(p);
    tex = keep;
    return buf;
}

void body_enter(void) {
    body_layout();
    rot = 0;
    spin_rate = 1.0f;
    body_dirty = 1;
    plat_wait();
    gfx_clear(C_BLACK);
    gfx_text(CX - 60, CY - 6, "Rendering surface...", C_DIM);
    plat_present(fb);
    setup();
}

void body_key(int k) {
    int n = A.sys.n + 1;
    switch (k) {
    case K_UP:   A.sel = (A.sel + n - 1) % n; body_enter(); break;
    case K_DOWN: A.sel = (A.sel + 1) % n; body_enter(); break;
    case K_ESC:
        if (A.body_ret) { A.body_ret = 0; app_set_view(V_SPACE); }   /* back to free flight, where it came from */
        else A.view = V_SYSTEM;
        break;
    case 'g':    app_set_view(V_MAP); break;
    default: break;
    }
}

/* ---------------- drawing ---------------- */
HOT static void ring_pass(int front, int disc_only) {
    float ct = cosf(tilt_v), st = sinf(tilt_v), cr = cosf(roll_v), sr = sinf(roll_v);
    for (float s = 1.28f; s < 2.0f; s += 0.75f / GR) {
        uint32_t h = (uint32_t)(s * 400) * 2654435761u ^ nseed;
        float dens = ((h >> 20) & 255) / 255.0f;
        if (s > 1.66f && s < 1.71f) dens = 0.05f;      /* a gap */
        dens = 0.25f + 0.75f * dens;
        int steps = (int)(6.2831853f * s * GR * 0.9f);
        float da = 6.2831853f / steps, cd = cosf(da), sd = sinf(da), ca = 1, sa = 0;
        for (int i = 0; i < steps; i++) {
            float bx = ca * s, bz = sa * s;
            float t = ca * cd - sa * sd; sa = sa * cd + ca * sd; ca = t;    /* rotate by da */
            float ry = -bz * st, nz = bz * ct;
            if ((nz >= 0) != front) continue;
            float nx = bx * cr - ry * sr, ny = bx * sr + ry * cr;
            int px = (int)(GCX + 0.5f + nx * GR), py = (int)(GCY + 0.5f - ny * GR);   /* round, not truncate */
            if (disc_only && (px - GCX) * (px - GCX) + (py - GCY) * (py - GCY) > GR * GR) continue;
            float k = dens * 0.42f;
            gfx_add(px, py, (int)(ring_r * k), (int)(ring_g * k), (int)(ring_b * k));
        }
    }
}

HOT static void draw_globe(void) {
    int i = 0;
    uint16_t ro = rot;
    for (int y = -GR; y <= GR; y++) {
        uint16_t *row = &fb[(GCY + y) * SCR_W + GCX];
        for (int x = -GR; x <= GR; x++) {
            if (x * x + y * y > GR * GR) continue;
            tpix_t *t = &tab[i++];
            uint16_t c = tex[t->v * TW + (((uint16_t)(t->u + ro)) >> 7)];   /* TW 512 */
            int r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, b = (c << 3) & 0xF8;
            int s = t->shade + amb;
            if (s > 255) s = 255;
            r = (r * s) >> 8; g = (g * s) >> 8; b = (b * s) >> 8;
            if (t->rim) {
                r += (atm_r * t->rim) >> 8; g += (atm_g * t->rim) >> 8; b += (atm_b * t->rim) >> 8;
                if (r > 255) r = 255;
                if (g > 255) g = 255;
                if (b > 255) b = 255;
            }
            row[x] = rgb565(r, g, b);
        }
    }
}

static void draw_star_extras(void) {
    star_t *s = &A.star;
    if (s->kind == SK_BH) return;
    gfx_glow(GCX, GCY, GR * 0.75f, s->r / 2, s->g / 2, s->b / 2);
}

static void draw_black_hole(void) {
    /* accretion disc seen nearly edge-on, with the lensed far side arching over */
    float ct = cosf(0.15f), st = sinf(0.15f);
    for (int pass = 0; pass < 2; pass++) {
        for (float s = 1.25f; s < 2.6f; s += 0.012f) {
            float heat = clampf(1.6f - s * 0.55f, 0.15f, 1.0f);
            int steps = (int)(6.2831853f * s * 30 * BK);
            for (int i = 0; i < steps; i++) {
                float a = i * 6.2831853f / steps, bx = cosf(a) * s, bz = sinf(a) * s;
                float ny = -bz * st, nz = bz * ct;
                if ((nz >= 0) != pass) continue;
                int px = GCX + (int)(bx * 30 * BK), py = GCY - (int)(ny * 30 * BK);
                float dop = 0.6f + 0.4f * cosf(a);               /* Doppler beaming */
                float k = heat * dop * 0.5f;
                gfx_add(px, py, (int)(255 * k), (int)(170 * k * heat), (int)(90 * k * heat * heat));
                if (!pass) {
                    /* lensed image of the far side, above the shadow */
                    float ly = sqrtf(fmaxf(s * s - bx * bx, 0)) * 0.6f + 1.05f;
                    gfx_add(px, GCY - (int)(ly * 30 * BK), (int)(150 * k), (int)(100 * k), (int)(60 * k));
                    gfx_add(px, GCY + (int)(ly * 22 * BK), (int)(60 * k), (int)(40 * k), (int)(25 * k));
                }
            }
        }
        if (!pass) gfx_disc(GCX, GCY, (int)(30 * BK), C_BLACK);
    }
    gfx_circle(GCX, GCY, (int)(31 * BK), rgb565(255, 200, 140));
}

static void line2(int y, const char *l, uint16_t lc, const char *r, uint16_t rc) {
    gfx_text(4, y, l, lc);
    if (r) gfx_text(CX + 4, y, r, rc);
}

static void sheet_star(int y) {
    star_t *s = &A.star;
    char a[40], b[40];
    line2(y, s->name, C_ACCENT, s->spec, C_TEXT); y += 12;
    snprintf(a, sizeof a, "%s", star_kind_name(s->kind));
    snprintf(b, sizeof b, "Age %.2f Gyr", s->age);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Mass %.3g Msun", s->mass);
    if (s->kind == SK_BH) snprintf(b, sizeof b, "Horizon %.0f km", s->radius * 696000);
    else if (s->radius < 0.001f) snprintf(b, sizeof b, "Radius %.1f km", s->radius * 696000);
    else snprintf(b, sizeof b, "Radius %.3g Rsun", s->radius);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Lum %.3g Lsun", s->lum);
    snprintf(b, sizeof b, "Temp %.0f K", s->temp);
    line2(y, a, C_TEXT, s->kind == SK_BH ? NULL : b, C_TEXT); y += 12;
    if (s->lum > 0) {
        snprintf(a, sizeof a, "HZ %.2f-%.2f AU", A.sys.hz_in, A.sys.hz_out);
        snprintf(b, sizeof b, "Snow line %.2g AU", A.sys.snow);
        line2(y, a, C_GOOD, b, C_TEXT); y += 12;
    }
    snprintf(a, sizeof a, "Planets %d", A.sys.n);
    if (s->binary) snprintf(b, sizeof b, "Comp. %s %.3g AU", s->c_spec, s->c_sep);
    line2(y, a, C_TEXT, s->binary ? b : "Single star", C_TEXT); y += 12;
    snprintf(a, sizeof a, "%s", s->cat);
    if (s->var == VAR_PULSAR) snprintf(b, sizeof b, "Pulsar, %.4g s", s->var_period * 86400.0f);
    else if (s->var) snprintf(b, sizeof b, "%.18s %.3g d", var_name(s->var), s->var_period);
    else snprintf(b, sizeof b, "%.0f,%.0f,%.0f", s->x, s->y, s->z);
    line2(y, a, C_DIM, b, s->var ? C_WARN : C_DIM);
}

static void sheet_planet(int y) {
    planet_t *p = &A.sys.p[A.sel - 1];
    char a[40], b[40];
    int giant = p->type >= PT_ICEGIANT;
    line2(y, p->name, C_ACCENT, planet_type_name(p), C_TEXT); y += 12;
    if (p->mass > 30) {
        snprintf(a, sizeof a, "Mass %.3g Mjup", p->mass / 317.8f);
        snprintf(b, sizeof b, "Radius %.3g Rjup", p->radius / 11.21f);
    } else {
        snprintf(a, sizeof a, "Mass %.3g Mearth", p->mass);
        snprintf(b, sizeof b, "Radius %.3g Rearth", p->radius);
    }
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Gravity %.2f g", p->mass / (p->radius * p->radius));
    snprintf(b, sizeof b, "Density %.2f g/cc", 5.51f * p->mass / (p->radius * p->radius * p->radius));
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Orbit %.3g AU e%.2f", p->a, p->e);
    if (p->period < 2000) snprintf(b, sizeof b, "Year %.1f days", p->period);
    else snprintf(b, sizeof b, "Year %.1f yr", p->period / 365.25f);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    if (p->locked) snprintf(a, sizeof a, "Day: tidally locked");
    else snprintf(a, sizeof a, "Day %.1f h", p->day);
    snprintf(b, sizeof b, "Axial tilt %.0f deg", p->tilt);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "%s %.0f C", giant ? "Cloud tops" : "Surface", p->tsurf - 273.15f);
    snprintf(b, sizeof b, "Equilibrium %.0f K", p->teq);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Air %s", atm_name(p->atm));
    if (p->pressure < 0) snprintf(b, sizeof b, "Pressure: deep");
    else if (p->pressure < 0.001f) snprintf(b, sizeof b, "Pressure: vacuum");
    else snprintf(b, sizeof b, "Pressure %.3g atm", p->pressure);
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    snprintf(a, sizeof a, "Moons %d (%d major)", p->moons, p->moons_major);
    snprintf(b, sizeof b, "Rings: %s", p->rings ? "yes" : "none");
    line2(y, a, C_TEXT, b, C_TEXT); y += 12;
    float esi = planet_esi(p);
    const char *hz = p->a < A.sys.hz_in ? "inside HZ (hot)" : p->a > A.sys.hz_out ? "outside HZ (cold)" : "in habitable zone";
    snprintf(a, sizeof a, "ESI %.2f", esi);
    line2(y, a, esi > 0.8f ? C_GOOD : C_TEXT, hz, p->a >= A.sys.hz_in && p->a <= A.sys.hz_out ? C_GOOD : C_DIM);
    y += 12;
    const char *life = p->life == LIFE_COMPLEX ? "Life: complex biosphere" :
                       p->life == LIFE_MICROBIAL ? "Life: microbial biosignatures" : "Life: none detected";
    gfx_text(4, y, life, p->life ? C_GOOD : C_DIM);
}

static const char *const HELP[] = {
    "CLOSE-UP",
    "{up} / {down}\tprevious / next body",
    "{left} / {right}\tspin slower / faster",
    "{map}\tgalaxy map",
    "Esc\tback",
    NULL
};

void body_frame(void) {
    if (plat_held(K_RIGHT)) spin_rate = clampf(spin_rate * powf(3, A.dt), 0.05f, 40);
    if (plat_held(K_LEFT))  spin_rate = clampf(spin_rate / powf(3, A.dt), 0.05f, 40);
    rot += (uint16_t)(A.dt * spin_rate * 65536.0f / 24.0f);

    /* Only the globe turns. The rest of the picture stays in the framebuffer
     * from frame to frame and is redrawn only when something else changes. */
    static int last_help;
    int bh = A.sel == 0 && A.star.kind == SK_BH, ns = A.sel == 0 && A.star.kind == SK_NS;
    if (A.help != last_help || A.help || ns || A.overlay) body_dirty = 1;
    last_help = A.help;
    if (lay_w != scr_w || lay_h != scr_h) { body_enter(); body_dirty = 1; }   /* the window changed size */
    gfx_full();
    if (!body_dirty) {
        if (!bh) {
            draw_globe();
            if (ring_on) ring_pass(1, 1);
        }
        gfx_uimode();
        return;
    }
    body_dirty = 0;

    gfx_clear(C_BLACK);
    for (int i = 0; i < 120 * ui_s * ui_s; i++) {
        uint32_t h = (uint32_t)(i * 2654435761u) ^ nseed;
        int b = 20 + (h >> 24) % 45;
        gfx_add((h & 0xFFFF) % scr_w, ((h >> 12) & 0xFFFF) % (sheet_y * ui_s - 6), b, b, b + 10);
    }
    if (bh) draw_black_hole();
    else {
        if (A.sel == 0) draw_star_extras();
        if (ring_on) ring_pass(0, 0);
        draw_globe();
        if (ring_on) ring_pass(1, 0);
        if (ns) {
            int a = (int)(60 * BK), c = (int)(100 * BK);
            gfx_line_add(GCX - a, GCY - c, GCX + a, GCY + c, 120, 160, 255);
            gfx_line_add(GCX - a + 1, GCY - c, GCX + a + 1, GCY + c, 60, 80, 160);
        }
    }
    gfx_uimode();
    gfx_shade(0, sheet_y, SCR_W, SCR_H - sheet_y);
    if (A.sel == 0) sheet_star(sheet_y + 2);
    else sheet_planet(sheet_y + 2);
    if (A.help) hud_help(HELP);
}

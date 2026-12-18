/* Free flight through the star field. Nearby stars come from the sector
 * generator; the Milky Way behind them is drawn from the galaxy's sample
 * points as a smoothed glow. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"
#include "prof.h"

#define CACHE_R    2                     /* sectors each side of the camera */
#define CACHE_MAX  2000
#define HAZE_W     80
#define FOCAL      (160.0f / 0.70f)      /* ~70 degree field of view */
#define C_LY_S     31557600.0            /* 1 ly/s in units of c */

typedef struct {
    float x, y, z;                       /* relative to the cache origin */
    float lum;
    uint8_t r, g, b, kind;
    int8_t dx, dy, dz;
    uint8_t idx;
} cstar_t;

static cstar_t *cache;                   /* lives in the arena */
static uint16_t *haze_mem;
static int ncache, cache_ok, cache_gen;
static int32_t csx, csy, csz;            /* sector the cache is centred on */
static double cox, coy, coz;             /* cache origin, ly */
static int under = -1;                   /* star under the reticle */
static int under_far;                    /* ...and which list it is in */

/* Luminous stars further out (up to FAR_R sectors), so the sky has its bright
 * stars. Rebuilt a slice per frame into a second list when the camera moves. */
#define FAR_R    8
#define FAR_N    (2 * FAR_R + 1)
#define FAR_MAX  1200
#define FAR_LUM  1.0f
#define FAR_STEP 160                     /* sectors scanned per frame */
static cstar_t *far_live, *far_build;
static int nfar, nbuild, build_pos = -1;
static int32_t fsx, fsy, fsz, bsx, bsy, bsz;

/* pin-points along the Milky Way, found while the last frame is still being
 * sent to the screen and drawn once it has gone */
typedef struct { int16_t x, y; uint16_t col; } grain_t;
#define GRAIN_MAX 3800
static grain_t *grain;
static int ngrain;
static haze_t mw_haze;
static int8_t order[125][3];             /* sector offsets, nearest first */

static void build_order(void) {
    int n = 0;
    for (int d = 0; d <= 3 * CACHE_R * CACHE_R; d++)
        for (int x = -CACHE_R; x <= CACHE_R; x++)
            for (int y = -CACHE_R; y <= CACHE_R; y++)
                for (int z = -CACHE_R; z <= CACHE_R; z++)
                    if (x * x + y * y + z * z == d) { order[n][0] = x; order[n][1] = y; order[n][2] = z; n++; }
}

static void cache_fill(void) {
    star_t s;
    ncache = 0;
    cox = csx * SECTOR_LY; coy = csy * SECTOR_LY; coz = csz * SECTOR_LY;
    for (int o = 0; o < 125 && ncache < CACHE_MAX; o++) {
        int32_t sx = csx + order[o][0], sy = csy + order[o][1], sz = csz + order[o][2];
        int n = sector_count(sx, sy, sz);
        for (int i = 0; i < n && ncache < CACHE_MAX; i++) {
            star_gen_lite(&s, sx, sy, sz, i);
            cstar_t *c = &cache[ncache++];
            c->x = (float)(s.x - cox); c->y = (float)(s.y - coy); c->z = (float)(s.z - coz);
            c->lum = s.lum + (s.binary ? s.c_lum : 0);
            c->r = s.r; c->g = s.g; c->b = s.b; c->kind = s.kind;
            c->dx = order[o][0]; c->dy = order[o][1]; c->dz = order[o][2];
            c->idx = (uint8_t)i;
        }
    }
    cache_ok = 1;
    cache_gen++;
}

static void cache_update(void) {
    int32_t sx = (int32_t)floor(A.cam.px / SECTOR_LY), sy = (int32_t)floor(A.cam.py / SECTOR_LY),
            sz = (int32_t)floor(A.cam.pz / SECTOR_LY);
    if (!cache_ok || sx != csx || sy != csy || sz != csz) {
        csx = sx; csy = sy; csz = sz;
        cache_fill();
    }
}

static void far_step(int budget) {
    star_t s;
    double ox = bsx * SECTOR_LY, oy = bsy * SECTOR_LY, oz = bsz * SECTOR_LY;
    while (build_pos >= 0 && budget-- > 0) {
        int p = build_pos++;
        int dx = p % FAR_N - FAR_R, dy = (p / FAR_N) % FAR_N - FAR_R, dz = p / (FAR_N * FAR_N) - FAR_R;
        int32_t sx = bsx + dx, sy = bsy + dy, sz = bsz + dz;
        int n = sector_count(sx, sy, sz);
        for (int i = 0; i < n && nbuild < FAR_MAX; i++) {
            star_gen_lite(&s, sx, sy, sz, i);
            float lum = s.lum + (s.binary ? s.c_lum : 0);
            if (lum < FAR_LUM) continue;
            cstar_t *c = &far_build[nbuild++];
            c->x = (float)(s.x - ox); c->y = (float)(s.y - oy); c->z = (float)(s.z - oz);
            c->lum = lum;
            c->r = s.r; c->g = s.g; c->b = s.b; c->kind = s.kind;
            c->dx = (int8_t)dx; c->dy = (int8_t)dy; c->dz = (int8_t)dz;
            c->idx = (uint8_t)i;
        }
        if (build_pos >= FAR_N * FAR_N * FAR_N) {
            cstar_t *t = far_live; far_live = far_build; far_build = t;
            nfar = nbuild;
            fsx = bsx; fsy = bsy; fsz = bsz;
            build_pos = -1;
            cache_gen++;
        }
    }
}

static void far_update(int all) {
    if (build_pos < 0 && (abs(csx - fsx) > 2 || abs(csy - fsy) > 2 || abs(csz - fsz) > 2 || nfar < 0)) {
        bsx = csx; bsy = csy; bsz = csz;
        nbuild = 0;
        build_pos = 0;
    }
    far_step(all ? FAR_N * FAR_N * FAR_N : FAR_STEP);
}

static void cache_star(int i, star_t *s) {
    cstar_t *c = &cache[i];
    star_gen(s, csx + c->dx, csy + c->dy, csz + c->dz, c->idx);
}

static void sel_star(int far, int i, star_t *s) {
    if (!far) { cache_star(i, s); return; }
    cstar_t *c = &far_live[i];
    star_gen(s, fsx + c->dx, fsy + c->dy, fsz + c->dz, c->idx);
}

void space_enter(void) {
    if (!order[1][0] && !order[1][1] && !order[1][2]) build_order();
    cache = (cstar_t *)arena;
    haze_mem = (uint16_t *)(arena + CACHE_MAX * sizeof(cstar_t));
    far_live = (cstar_t *)((uint8_t *)haze_mem + HAZE_W * HAZE_W * 3 * 2);
    far_build = far_live + FAR_MAX;
    grain = (grain_t *)(far_build + FAR_MAX);
    nfar = -1;
    build_pos = -1;
    cache_ok = 0;
    under = -1;
}

void space_place_near(const star_t *s) {
    /* back off from the star along the current view direction */
    double d = 0.004;
    A.cam.px = s->x - A.cam.fw[0] * d;
    A.cam.py = s->y - A.cam.fw[1] * d;
    A.cam.pz = s->z - A.cam.fw[2] * d;
    A.cam.speed = 0;
    A.autopilot = 0;
}

/* ---------------- camera ---------------- */
static void rot2(float *a, float *b, float ang) {
    float c = cosf(ang), s = sinf(ang);
    for (int i = 0; i < 3; i++) {
        float x = a[i], y = b[i];
        a[i] = x * c + y * s;
        b[i] = y * c - x * s;
    }
}

static void normalize(float *v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void orthonormalize(camera_t *c) {
    normalize(c->fw);
    float d = dot3(c->up, c->fw);
    for (int i = 0; i < 3; i++) c->up[i] -= d * c->fw[i];
    normalize(c->up);
    c->rt[0] = c->up[1] * c->fw[2] - c->up[2] * c->fw[1];
    c->rt[1] = c->up[2] * c->fw[0] - c->up[0] * c->fw[2];
    c->rt[2] = c->up[0] * c->fw[1] - c->up[1] * c->fw[0];
}

static void yaw(float a)   { rot2(A.cam.fw, A.cam.rt, a); }
static void pitch(float a) { rot2(A.cam.fw, A.cam.up, a); }
static void roll(float a)  { rot2(A.cam.rt, A.cam.up, a); }

/* ---------------- input ---------------- */
static void lock_target(int far, int i) {
    sel_star(far, i, &A.target);
    A.has_target = 1;
}

static double target_dist(void) {
    double dx = A.target.x - A.cam.px, dy = A.target.y - A.cam.py, dz = A.target.z - A.cam.pz;
    return sqrt(dx * dx + dy * dy + dz * dz);
}

void space_key(int k) {
    switch (k) {
    case K_ENTER:
        if (!A.has_target && under >= 0) lock_target(under_far, under);
        if (A.has_target) {
            if (target_dist() < 0.05) { A.view = V_SYSTEM; system_enter(&A.target); }
            else A.autopilot = 1;
        }
        break;
    case K_TAB: {
        /* cycle through the nearest stars */
        static int nth;
        int best[8], nb = 0;
        float bd[8];
        float cx = (float)(A.cam.px - cox), cy = (float)(A.cam.py - coy), cz = (float)(A.cam.pz - coz);
        for (int i = 0; i < ncache; i++) {
            float dx = cache[i].x - cx, dy = cache[i].y - cy, dz = cache[i].z - cz;
            float d = dx * dx + dy * dy + dz * dz;
            if (d < 1e-6f) continue;
            int j = nb < 8 ? nb++ : 8;
            if (j == 8) { if (d >= bd[7]) continue; j = 7; }
            while (j > 0 && bd[j - 1] > d) { bd[j] = bd[j - 1]; best[j] = best[j - 1]; j--; }
            bd[j] = d; best[j] = i;
        }
        if (nb) { nth = (nth + 1) % nb; lock_target(0, best[nth]); A.autopilot = 0; }
        break;
    }
    case K_ESC: A.has_target = 0; A.autopilot = 0; break;
    case ' ': A.cam.speed = 0; A.autopilot = 0; break;
    case '+': case '=':                  /* a tap steps the speed; holding keeps accelerating */
        A.autopilot = 0;
        A.cam.speed = A.cam.speed < 1e-7 ? 1e-7 : A.cam.speed * 2;
        if (A.cam.speed > 5000) A.cam.speed = 5000;
        break;
    case '-':
        A.autopilot = 0;
        A.cam.speed /= 2;
        if (A.cam.speed < 1e-7) A.cam.speed = 0;
        break;
    case 'g': app_set_view(V_MAP); break;
    default: break;
    }
}

static void steer_to(const double *t, float dt) {
    float d[3] = { (float)(t[0] - A.cam.px), (float)(t[1] - A.cam.py), (float)(t[2] - A.cam.pz) };
    normalize(d);
    float lx = dot3(d, A.cam.rt), ly = dot3(d, A.cam.up), lz = dot3(d, A.cam.fw);
    float max = 1.8f * dt;
    float ya = atan2f(lx, lz), pa = atan2f(ly, lz);
    if (ya > max) ya = max;
    if (ya < -max) ya = -max;
    if (pa > max) pa = max;
    if (pa < -max) pa = -max;
    yaw(ya); pitch(pa);
}

static void update(float dt) {
    float turn = 1.2f * dt;
    int manual = 0;
    if (plat_held(K_LEFT))  { yaw(-turn); manual = 1; }
    if (plat_held(K_RIGHT)) { yaw(turn); manual = 1; }
    if (plat_held(K_UP))    { pitch(turn); manual = 1; }
    if (plat_held(K_DOWN))  { pitch(-turn); manual = 1; }
    if (plat_held('q')) roll(-turn);
    if (plat_held('e')) roll(turn);
    if (plat_held('+') || plat_held('=')) {
        A.autopilot = 0;
        A.cam.speed = (A.cam.speed < 1e-7 ? 1e-7 : A.cam.speed) * pow(5.0, dt);
        if (A.cam.speed > 5000) A.cam.speed = 5000;
    }
    if (plat_held('-')) {
        A.autopilot = 0;
        A.cam.speed /= pow(5.0, dt);
        if (A.cam.speed < 1e-7) A.cam.speed = 0;
    }
    if (manual) A.autopilot = 0;

    if (A.autopilot && A.has_target) {
        double t[3] = { A.target.x, A.target.y, A.target.z };
        double d = target_dist();
        steer_to(t, dt);
        float lz = dot3(A.cam.fw, (float[]){ (float)((t[0] - A.cam.px) / d), (float)((t[1] - A.cam.py) / d),
                                              (float)((t[2] - A.cam.pz) / d) });
        double want = lz > 0.98f ? d * 1.3 : 0;
        A.cam.speed += (want - A.cam.speed) * (dt * 3 > 1 ? 1 : dt * 3);
        if (lz > 0.98f) {
            /* move straight at the target, never past it */
            double step = A.cam.speed * dt;
            if (step > d) step = d;
            A.cam.px += (t[0] - A.cam.px) / d * step;
            A.cam.py += (t[1] - A.cam.py) / d * step;
            A.cam.pz += (t[2] - A.cam.pz) / d * step;
        }
        if (target_dist() < 0.003) {
            A.autopilot = 0;
            A.cam.speed = 0;
            A.view = V_SYSTEM;
            system_enter(&A.target);
            return;
        }
    } else {
        A.cam.px += A.cam.fw[0] * A.cam.speed * dt;
        A.cam.py += A.cam.fw[1] * A.cam.speed * dt;
        A.cam.pz += A.cam.fw[2] * A.cam.speed * dt;
    }
    orthonormalize(&A.cam);
}

/* ---------------- drawing ---------------- */
static inline int project(float x, float y, float z, float *sx, float *sy, float *depth) {
    float cx = x * A.cam.rt[0] + y * A.cam.rt[1] + z * A.cam.rt[2];
    float cy = x * A.cam.up[0] + y * A.cam.up[1] + z * A.cam.up[2];
    float cz = x * A.cam.fw[0] + y * A.cam.fw[1] + z * A.cam.fw[2];
    if (cz <= 0) return 0;
    *sx = 160 + FOCAL * cx / cz;
    *sy = 160 - FOCAL * cy / cz;
    *depth = cz;
    return 1;
}

/* Accumulate the Milky Way into the haze buffer. Touches no framebuffer. */
HOT static void build_milky_way(void) {
    haze_init(&mw_haze, haze_mem, HAZE_W, HAZE_W);
    const float k = (float)HAZE_W / SCR_W;
    float qx = (float)A.cam.px, qy = (float)A.cam.py, qz = (float)A.cam.pz;   /* float is plenty here */
    const float *R = A.cam.rt, *U = A.cam.up, *F = A.cam.fw;
    ngrain = 0;
    for (int i = 0; i < NBG; i++) {
        float x = bg_pts[i].x * 2.0f - qx;
        float y = bg_pts[i].y * 2.0f - qy;
        float z = bg_pts[i].z * 2.0f - qz;
        float cz = x * F[0] + y * F[1] + z * F[2];
        if (cz <= 0) continue;
        float inv = FOCAL / cz;
        float sx = 160 + (x * R[0] + y * R[1] + z * R[2]) * inv;
        float sy = 160 - (x * U[0] + y * U[1] + z * U[2]) * inv;
        if (sx < 0 || sx >= SCR_W || sy < 0 || sy >= SCR_H) continue;
        float d2 = x * x + y * y + z * z;
        float w = 4.0e7f / (d2 + 1.0e8f);           /* softened inverse square */
        uint16_t c = bg_pts[i].col;
        int cr = (c >> 8) & 0xF8, cg = (c >> 3) & 0xFC, cb = (c << 3) & 0xF8;
        haze_add1(&mw_haze, (int)(sx * k), (int)(sy * k), (int)(cr * w), (int)(cg * w), (int)(cb * w));
        if (ngrain < GRAIN_MAX) {                   /* a faint pin-point too, so the band has grain */
            float f = w * 1.5f;
            if (f > 0.6f) f = 0.6f;
            if (f > 0.04f) {
                grain_t *g = &grain[ngrain++];
                g->x = (int16_t)sx; g->y = (int16_t)sy;
                g->col = rgb565((int)(cr * f), (int)(cg * f), (int)(cb * f));
            }
        }
    }
    haze_blur(&mw_haze, 2);
}

HOT static void draw_milky_way(void) {               /* the grain, after the glow */
    for (int i = 0; i < ngrain; i++) {
        uint16_t c = grain[i].col;
        gfx_add(grain[i].x, grain[i].y, (c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8);
    }
}

/* log10 accurate to ~0.01, plenty for a brightness scale */
static inline float fast_log10(float x) {
    union { float f; uint32_t i; } u = { x };
    float e = (float)(int)((u.i >> 23) & 255) - 127;
    u.i = (u.i & 0x007FFFFF) | 0x3F800000;           /* mantissa in [1,2) */
    float m = u.f;
    float l2 = e + (-0.34484843f * m + 2.02466578f) * m - 0.67487759f;
    return l2 * 0.30103f;
}

static float best_e;

HOT static void draw_list(const cstar_t *list, int n, float cx, float cy, float cz, int far) {
    for (int i = 0; i < n; i++) {
        const cstar_t *c = &list[i];
        if (far && abs(fsx + c->dx - csx) <= CACHE_R && abs(fsy + c->dy - csy) <= CACHE_R &&
            abs(fsz + c->dz - csz) <= CACHE_R) continue;          /* already in the near list */
        float x = c->x - cx, y = c->y - cy, z = c->z - cz;
        float sx, sy, dep;
        if (!project(x, y, z, &sx, &sy, &dep)) continue;
        if (sx < -40 || sx > SCR_W + 40 || sy < -40 || sy > SCR_H + 40) continue;
        float d2 = x * x + y * y + z * z;
        if (c->kind == SK_BH) {
            if (d2 < 25) gfx_circle((int)sx, (int)sy, 2, rgb565(90, 60, 140));
        } else {
            float flux = c->lum / (d2 > 1e-10f ? d2 : 1e-10f);
            float b = (fast_log10(flux) + 6.3f) / 3.4f;     /* rough magnitude scale */
            if (b <= 0.03f) continue;
            if (b <= 1) {
                gfx_add((int)sx, (int)sy, (int)(c->r * b), (int)(c->g * b), (int)(c->b * b));
            } else {
                float rad = 0.5f + (b - 1) * 1.6f;
                if (rad > 60) rad = 60;
                gfx_glow(sx, sy, rad, c->r, c->g, c->b);
            }
        }
        float ex = sx - 160, ey = sy - 160, e = ex * ex + ey * ey;
        if (e < best_e) { best_e = e; under = i; under_far = far; }
    }
}

static void draw_stars(void) {
    best_e = 22 * 22;
    under = -1;
    draw_list(cache, ncache, (float)(A.cam.px - cox), (float)(A.cam.py - coy), (float)(A.cam.pz - coz), 0);
    if (nfar > 0)
        draw_list(far_live, nfar, (float)(A.cam.px - fsx * SECTOR_LY), (float)(A.cam.py - fsy * SECTOR_LY),
                  (float)(A.cam.pz - fsz * SECTOR_LY), 1);
}

static void draw_bracket(float sx, float sy, uint16_t col) {
    int x = (int)sx, y = (int)sy, s = 7, l = 3;
    gfx_line(x - s, y - s, x - s + l, y - s, col); gfx_line(x - s, y - s, x - s, y - s + l, col);
    gfx_line(x + s, y - s, x + s - l, y - s, col); gfx_line(x + s, y - s, x + s, y - s + l, col);
    gfx_line(x - s, y + s, x - s + l, y + s, col); gfx_line(x - s, y + s, x - s, y + s - l, col);
    gfx_line(x + s, y + s, x + s - l, y + s, col); gfx_line(x + s, y + s, x + s, y + s - l, col);
}

static void fmt_speed(char *b, int n, double ly_s) {
    double c = ly_s * C_LY_S;
    if (ly_s <= 0) snprintf(b, n, "stopped");
    else if (c < 1) snprintf(b, n, "%.0f km/s", c * 299792.458);
    else if (c < 1000) snprintf(b, n, "%.1f c", c);
    else {
        static const char suf[] = "KMBT";
        int i = 0;
        c /= 1000;
        while (c >= 1000 && i < 3) { c /= 1000; i++; }
        snprintf(b, n, c < 10 ? "%.2f%c c" : c < 100 ? "%.1f%c c" : "%.0f%c c", c, suf[i]);
    }
}

static void draw_hud(void) {
    char buf[40];
    gfx_shade(0, 0, SCR_W, 15);
    static char reg[40];
    static int32_t rsx = 0x7FFFFFFF, rsy, rsz;
    if (rsx != csx || rsy != csy || rsz != csz) {     /* only changes between sectors */
        snprintf(reg, sizeof reg, "%s", galaxy_region(A.cam.px, A.cam.py, A.cam.pz));
        rsx = csx; rsy = csy; rsz = csz;
    }
    gfx_textf(3, 2, C_DIM, "%s", reg);
    double rc = sqrt(A.cam.px * A.cam.px + A.cam.pz * A.cam.pz);
    fmt_dist_ly(buf, sizeof buf, rc);
    gfx_textf(SCR_W - 3 - FONT_W * (int)(strlen(buf) + 5), 2, C_DIM, "core %s", buf);

    /* reticle */
    gfx_line(152, 160, 156, 160, C_DIM); gfx_line(164, 160, 168, 160, C_DIM);
    gfx_line(160, 152, 160, 156, C_DIM); gfx_line(160, 164, 160, 168, C_DIM);

    float cx = (float)(A.cam.px - cox), cy = (float)(A.cam.py - coy), cz = (float)(A.cam.pz - coz);
    static star_t us;
    static int us_i = -1, us_far, us_gen = -1;
    if (!A.has_target && under >= 0) {
        float sx, sy, d;
        if (us_i != under || us_far != under_far || us_gen != cache_gen) {
            sel_star(under_far, under, &us);
            us_i = under; us_far = under_far; us_gen = cache_gen;
        }
        if (project((float)(us.x - A.cam.px), (float)(us.y - A.cam.py), (float)(us.z - A.cam.pz), &sx, &sy, &d))
            draw_bracket(sx, sy, C_DIM);
    }
    (void)cx; (void)cy; (void)cz;

    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    if (A.has_target) {
        star_t *t = &A.target;
        float sx, sy, d;
        if (project((float)(t->x - A.cam.px), (float)(t->y - A.cam.py), (float)(t->z - A.cam.pz), &sx, &sy, &d))
            draw_bracket(sx, sy, C_ACCENT);
        double dist = target_dist();
        fmt_dist_ly(buf, sizeof buf, dist);
        gfx_textf(3, SCR_H - 38, C_ACCENT, "%s", t->name);
        gfx_textf(3 + FONT_W * 19, SCR_H - 38, C_TEXT, "%s%s", t->spec, t->binary ? " +comp." : "");
        gfx_textf(SCR_W - 3 - FONT_W * (int)strlen(buf), SCR_H - 38, C_TEXT, "%s", buf);
        gfx_textf(3, SCR_H - 26, C_DIM, "%s  %.2g Msun  %.3g Lsun", star_kind_name(t->kind), t->mass, t->lum);
        if (A.autopilot) gfx_text(SCR_W - 3 - FONT_W * 9, SCR_H - 26, "AUTOPILOT", C_WARN);
    } else if (under >= 0) {
        star_t s = us;
        double dx = s.x - A.cam.px, dy = s.y - A.cam.py, dz = s.z - A.cam.pz;
        fmt_dist_ly(buf, sizeof buf, sqrt(dx * dx + dy * dy + dz * dz));
        gfx_textf(3, SCR_H - 38, C_TEXT, "%s", s.name);
        gfx_textf(3 + FONT_W * 19, SCR_H - 38, C_DIM, "%s", s.spec);
        gfx_textf(SCR_W - 3 - FONT_W * (int)strlen(buf), SCR_H - 38, C_DIM, "%s", buf);
        gfx_text(3, SCR_H - 26, "ENTER: fly to star   TAB: nearest", C_DIM);
    } else {
        gfx_text(3, SCR_H - 38, "No star in sight", C_DIM);
        gfx_text(3, SCR_H - 26, "TAB: target nearest star", C_DIM);
    }
    fmt_speed(buf, sizeof buf, A.cam.speed);
    gfx_textf(3, SCR_H - 13, C_TEXT, "Speed %s", buf);
    gfx_textf(SCR_W - 3 - FONT_W * 16, SCR_H - 13, C_DIM, "H help  %4.1f fps", A.fps);
}

static const char *const HELP[] = {
    "FREE FLIGHT",
    "Arrows    turn          Q/E  roll",
    "+ / -     faster / slower",
    "Space     stop",
    "TAB       target nearest stars",
    "ENTER     fly to target / enter system",
    "ESC       clear target",
    "G         galaxy map",
    "H         close help",
    NULL
};

void space_frame(void) {
    PROF_START();
    update(A.dt);
    PROF_MARK(PF_MOVE);
    if (A.view != V_SPACE) return;
    cache_update();
    far_update(nfar < 0);
    PROF_MARK(PF_GEN);
    build_milky_way();
    PROF_MARK(PF_MWBUILD);
    haze_blit(&mw_haze, 1.0f);                     /* also clears the screen, chasing the DMA */
    PROF_MARK(PF_GLOW);
    plat_wait();                                   /* the whole framebuffer is ours now */
    PROF_MARK(PF_WAIT);
    draw_milky_way();
    draw_stars();
    PROF_MARK(PF_STARS);
    draw_hud();
    if (A.help) hud_help(HELP);
    PROF_MARK(PF_HUD);
}

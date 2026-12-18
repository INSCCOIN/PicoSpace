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
#include "rng.h"

#define CACHE_R    2                     /* sectors each side of the camera */
#define CACHE_MAX  8000
#define HAZE_H     160                   /* glow cells on the short side; the long side follows the window */
#define HAZE_WMAX  800
#define HAZE_W     (hz_w)
static int hz_w = 80;
#define FOCAL      (focal * scr_w / 320.0f)   /* from the field of view setting, across the window width */
#define C_LY_S     31557600.0            /* 1 ly/s in units of c */
#define NEAR_US    4000                  /* time per frame for new nearby sectors */
#define FAR_US     2500                  /* ...and for the bright distant stars */
#define MAX_SPEED  2.0e7                 /* ly/s, enough to cross to other superclusters */
#define GAL_ENTER  110000.0              /* ly from another galaxy's centre: you are in it */
/* Seamless crossings: a galaxy's own stars fade out between 60 and 110 kly from
 * its core while its distant glow fades in, so handing over to the next galaxy
 * (at 110 kly from it) changes nothing on screen. Superclusters do the same
 * between 12 and 30 Mly from their centre: their galaxies give way to one cloud. */
static inline float sstep(float a, float b, float x) {
    float t = (x - a) / (b - a);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}
static inline float gal_glow_w(float d) { return sstep(60000.0f, 110000.0f, d); }   /* 0 inside, 1 far */
static inline float sc_ind_w(float d) { return 1 - sstep(12.0e6f, 30.0e6f, d); }   /* 1 inside, 0 far */

typedef struct {
    float x, y, z;                       /* relative to the list's origin */
    uint16_t llum;                       /* (log10 L + 6) * 4000 */
    uint8_t var, vph;                    /* variability: type | period code << 3, phase */
    uint8_t r, g, b, kind;
    int8_t dx, dy, dz;
    uint8_t idx;
} cstar_t;

static cstar_t *cache;                   /* lives in the arena */
static uint16_t *haze_mem;
static int ncache, cache_ok, cache_gen;
static int32_t csx, csy, csz;            /* sector the cache is centred on */
static double cox, coy, coz;             /* cache origin, ly */
static uint8_t done[125];                /* which sectors of the cube are in the cache */
static int8_t oid[5][5][5];              /* sector offset -> index in order[] */

enum { U_NEAR, U_FAR, U_DSO, U_GAL, U_PLANET };
static int under = -1;                   /* what is under the reticle (or the mouse pointer) */
static float pick_x, pick_y;              /* where "under" is looked for, full-resolution pixels */
static uint32_t mouse_t;                  /* when the pointer last moved */
static int under_kind;
static dso_t under_d;

/* Luminous stars further out (up to FAR_R sectors), so the sky has its bright
 * stars. Rebuilt a slice per frame into a second list when the camera moves. */
#define FAR_R    8
#define FAR_N    (2 * FAR_R + 1)
#define FAR_MAX  4000
#define FAR_LUM  1.0f
#define FAR_PER  24                      /* the first stars of each sector only */
static cstar_t *far_live, *far_build;
static int nfar, nbuild, build_pos = -1;
static int32_t fsx, fsy, fsz, bsx, bsy, bsz;

/* deep-sky objects in the 7x7 cells of 1000 ly around the camera */
#define DSO_MAX 400
#define DSO_R   3
static dso_t dsl[DSO_MAX];
static int ndsl, dso_ok;
static int32_t dcx, dcz;

/* pin-points along the Milky Way, found while the last frame is still being
 * sent to the screen and drawn once it has gone */
typedef struct { int16_t x, y; uint16_t col; } grain_t;
#define GRAIN_MAX 15000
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
                    if (x * x + y * y + z * z == d) {
                        order[n][0] = x; order[n][1] = y; order[n][2] = z;
                        oid[x + CACHE_R][y + CACHE_R][z + CACHE_R] = (int8_t)n;
                        n++;
                    }
}

/* variable stars blink with a compressed period: 0.15 s * 1.15^code */
static float vrate[32];
static void pack(cstar_t *c, const star_t *s) {
    float L = s->lum + (s->binary ? s->c_lum : 0);
    float v = L > 0 ? (log10f(L) + 6) * 4000 : 0;
    c->llum = (uint16_t)(v < 1 ? (L > 0 ? 1 : 0) : v > 65535 ? 65535 : v);
    c->r = s->r; c->g = s->g; c->b = s->b; c->kind = s->kind;
    c->var = 0; c->vph = (uint8_t)(s->seed >> 40);
    if (s->var) {
        int code = (int)(logf(var_visual_period(s) / 0.15f) / logf(1.15f) + 0.5f);
        c->var = (uint8_t)(s->var | (code < 0 ? 0 : code > 31 ? 31 : code) << 3);
    }
}

static void gen_sector(int o) {
    star_t s;
    int32_t sx = csx + order[o][0], sy = csy + order[o][1], sz = csz + order[o][2];
    int n = sector_count(sx, sy, sz);
    for (int i = 0; i < n && ncache < CACHE_MAX; i++) {
        star_gen_lite(&s, sx, sy, sz, i);
        cstar_t *c = &cache[ncache++];
        c->x = (float)(s.x - cox); c->y = (float)(s.y - coy); c->z = (float)(s.z - coz);
        pack(c, &s);
        c->dx = order[o][0]; c->dy = order[o][1]; c->dz = order[o][2];
        c->idx = (uint8_t)i;
    }
}

/* The camera moved into a neighbouring sector: keep the stars still inside
 * the cube, re-centred, and leave only the new face of sectors to generate. */
static void cache_shift(int ex, int ey, int ez) {
    float fx = (float)(ex * SECTOR_LY), fy = (float)(ey * SECTOR_LY), fz = (float)(ez * SECTOR_LY);
    int n = 0;
    for (int i = 0; i < ncache; i++) {
        cstar_t c = cache[i];
        int nx = c.dx - ex, ny = c.dy - ey, nz = c.dz - ez;
        if (abs(nx) > CACHE_R || abs(ny) > CACHE_R || abs(nz) > CACHE_R) continue;
        c.dx = (int8_t)nx; c.dy = (int8_t)ny; c.dz = (int8_t)nz;
        c.x -= fx; c.y -= fy; c.z -= fz;
        cache[n++] = c;
    }
    ncache = n;
    uint8_t nd[125];
    for (int o = 0; o < 125; o++) {
        int x = order[o][0] + ex, y = order[o][1] + ey, z = order[o][2] + ez;
        nd[o] = abs(x) <= CACHE_R && abs(y) <= CACHE_R && abs(z) <= CACHE_R
                    ? done[oid[x + CACHE_R][y + CACHE_R][z + CACHE_R]] : 0;
    }
    memcpy(done, nd, sizeof done);
}

static void cache_update(void) {
    int32_t sx = (int32_t)floor(A.cam.px / SECTOR_LY), sy = (int32_t)floor(A.cam.py / SECTOR_LY),
            sz = (int32_t)floor(A.cam.pz / SECTOR_LY);
    int changed = 0;
    if (!cache_ok || abs(sx - csx) > CACHE_R || abs(sy - csy) > CACHE_R || abs(sz - csz) > CACHE_R) {
        ncache = 0;
        memset(done, 0, sizeof done);
        cache_ok = 1;
        changed = 1;
    } else if (sx != csx || sy != csy || sz != csz) {
        cache_shift(sx - csx, sy - csy, sz - csz);
        changed = 1;
    }
    csx = sx; csy = sy; csz = sz;
    cox = csx * SECTOR_LY; coy = csy * SECTOR_LY; coz = csz * SECTOR_LY;
    /* new sectors nearest first, as many as fit in the time budget */
    uint32_t t0 = plat_us();
    for (int o = 0; o < 125; o++) {
        if (done[o]) continue;
        if (changed && plat_us() - t0 > NEAR_US) break;
        gen_sector(o);
        done[o] = 1;
        changed = 1;
    }
    if (changed) cache_gen++;
}

static void far_step(int all) {
    star_t s;
    double ox = bsx * SECTOR_LY, oy = bsy * SECTOR_LY, oz = bsz * SECTOR_LY;
    uint32_t t0 = plat_us();
    int steps = 0;
    while (build_pos >= 0 && (all || steps < 8 || (plat_us() - t0 < FAR_US && steps < 600))) {
        steps++;
        int p = build_pos++;
        int dx = p % FAR_N - FAR_R, dy = (p / FAR_N) % FAR_N - FAR_R, dz = p / (FAR_N * FAR_N) - FAR_R;
        int32_t sx = bsx + dx, sy = bsy + dy, sz = bsz + dz;
        int n = sector_count(sx, sy, sz);
        if (n > FAR_PER) n = FAR_PER;
        for (int i = 0; i < n && nbuild < FAR_MAX; i++) {
            star_gen_lite(&s, sx, sy, sz, i);
            float lum = s.lum + (s.binary ? s.c_lum : 0);
            if (lum < FAR_LUM && s.var != VAR_PULSAR) continue;
            cstar_t *c = &far_build[nbuild++];
            c->x = (float)(s.x - ox); c->y = (float)(s.y - oy); c->z = (float)(s.z - oz);
            pack(c, &s);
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
    far_step(all);
}

static void dso_update(void) {
    int32_t cx = (int32_t)floor(A.cam.px / DSO_CELL), cz = (int32_t)floor(A.cam.pz / DSO_CELL);
    if (dso_ok && cx == dcx && cz == dcz) return;
    dcx = cx; dcz = cz; dso_ok = 1;
    ndsl = 0;
    for (int x = -DSO_R; x <= DSO_R; x++)
        for (int z = -DSO_R; z <= DSO_R; z++) ndsl += dso_cell(cx + x, cz + z, dsl + ndsl, DSO_MAX - ndsl);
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

static void reset_lists(void) {
    nfar = -1;
    build_pos = -1;
    cache_ok = 0;
    dso_ok = 0;
    under = -1;
}

void space_enter(void) {
    if (!order[1][0] && !order[1][1] && !order[1][2]) build_order();
    if (!vrate[0]) for (int i = 0; i < 32; i++) vrate[i] = 1.0f / (0.15f * powf(1.15f, (float)i));
    cache = (cstar_t *)arena;
    haze_mem = (uint16_t *)(arena + CACHE_MAX * sizeof(cstar_t));
    far_live = (cstar_t *)((uint8_t *)haze_mem + HAZE_WMAX * HAZE_H * 3 * 2);
    far_build = far_live + FAR_MAX;
    grain = (grain_t *)(far_build + FAR_MAX);
    _Static_assert(CACHE_MAX * sizeof(cstar_t) + HAZE_WMAX * HAZE_H * 6 + 2 * FAR_MAX * sizeof(cstar_t) +
                   GRAIN_MAX * sizeof(grain_t) <= ARENA_BYTES, "free flight does not fit the arena");
    reset_lists();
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

/* ---------------- targets ---------------- */
/* Per-frame galaxy maths in float: the RP2350's FPU has no doubles, and
 * thousands of software-double ops a frame cost milliseconds. */
static float gbase[3];                             /* camera, in the supercluster frame, in GAL_UNITs */
static void gbase_update(void) {
    gbase[0] = (float)((gal_x(cur_gal) + A.cam.px) / GAL_UNIT);
    gbase[1] = (float)((gal_y(cur_gal) + A.cam.py) / GAL_UNIT);
    gbase[2] = (float)((gal_z(cur_gal) + A.cam.pz) / GAL_UNIT);
}
static inline void gal_relf(int i, float *o) {     /* galaxy i relative to the camera, ly */
    o[0] = (gals[i].x - gbase[0]) * (float)GAL_UNIT;
    o[1] = (gals[i].y - gbase[1]) * (float)GAL_UNIT;
    o[2] = (gals[i].z - gbase[2]) * (float)GAL_UNIT;
}

static void gal_rel(int i, double *o) {           /* galaxy i relative to the camera */
    o[0] = gal_x(i) - gal_x(cur_gal) - A.cam.px;
    o[1] = gal_y(i) - gal_y(cur_gal) - A.cam.py;
    o[2] = gal_z(i) - gal_z(cur_gal) - A.cam.pz;
}

/* ---------------- the star system you are flying through ----------------
 * Near a star its planets are drawn in flight, on their orbits, and can be
 * targeted, flown to and followed. Time runs at an adjustable rate (- / =). */
#define LSYS_R  0.03                     /* ly: a star this close shows its planets */
#define AU_LY   (1.0 / 63241.1)
#define RE_LY   6.734e-10                /* an Earth radius, ly */
#define RS_LY   (0.00465 * AU_LY)        /* a solar radius, ly */
static int lsys_on;
static int lidx = -1;                     /* its index in the near star list */
static star_t lstar;
static system_t lsys;
static uint64_t lkey;
static double ft_days;                   /* flight time, for the planets' orbits and spin */
static int trate = 1;
static const float TRATE[] = { 0, 1.0f / 24, 1, 10, 100 };      /* days per second */
static const char *const TRATE_N[] = { "paused", "1 hour/s", "1 day/s", "10 days/s", "100 days/s" };
static int follow;                        /* holding station by the target planet */
static double fdist;                      /* how far from it */
static double tprev[3];
static int tprev_ok;
static int16_t plx[MAXP], ply[MAXP];      /* planets on screen, UI pixels, for their labels; -1 off */

static void planet_world(int i, double *o) {
    float p[3];
    planet_pos(&lsys.p[i], ft_days, p);
    o[0] = lstar.x + p[0] * AU_LY; o[1] = lstar.y + p[2] * AU_LY; o[2] = lstar.z + p[1] * AU_LY;
}

static void cache_star(int i, star_t *s);
static void lsys_update(void) {
    if (A.has_target && A.tkind == T_PLANET) {                       /* keep the system of the planet you follow */
        lidx = -1;
        for (int i = 0; i < ncache; i++) {
            cstar_t *c = &cache[i];
            if (c->idx == lstar.idx && csx + c->dx == lstar.sx && csy + c->dy == lstar.sy && csz + c->dz == lstar.sz) { lidx = i; break; }
        }
        return;
    }
    float cx = (float)(A.cam.px - cox), cy = (float)(A.cam.py - coy), cz = (float)(A.cam.pz - coz);
    int best = -1;
    float bd = (float)(LSYS_R * LSYS_R);
    for (int i = 0; i < ncache; i++) {
        float dx = cache[i].x - cx, dy = cache[i].y - cy, dz = cache[i].z - cz, d = dx * dx + dy * dy + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    lidx = best;
    if (best < 0) { lsys_on = 0; lkey = 0; return; }
    cstar_t *c = &cache[best];
    uint64_t key = ((uint64_t)(uint32_t)(csx + c->dx) * 73856093u) ^ ((uint64_t)(uint32_t)(csy + c->dy) << 20) ^
                   ((uint64_t)(uint32_t)(csz + c->dz) << 40) ^ c->idx ^ galaxy_seed;
    if (key != lkey || !lsys_on) {
        lkey = key;
        cache_star(best, &lstar);
        system_gen(&lstar, &lsys);
    }
    lsys_on = 1;
    double dx = lstar.x - A.cam.px, dy = lstar.y - A.cam.py, dz = lstar.z - A.cam.pz;
    if (dx * dx + dy * dy + dz * dz < 0.003 * 0.003) log_visit(&lstar, &lsys);   /* flown in: a discovery */
}

static void target_pos(double *t) {
    if (A.tkind == T_PLANET) { planet_world(A.tplan, t); return; }
    if (A.tkind == T_STAR) { t[0] = A.target.x; t[1] = A.target.y; t[2] = A.target.z; }
    else if (A.tkind == T_DSO) { t[0] = A.tdso.x; t[1] = A.tdso.y; t[2] = A.tdso.z; }
    else {
        gal_rel(A.tgal, t);
        t[0] += A.cam.px; t[1] += A.cam.py; t[2] += A.cam.pz;
    }
}

static double target_dist(void) {
    double t[3];
    target_pos(t);
    double dx = t[0] - A.cam.px, dy = t[1] - A.cam.py, dz = t[2] - A.cam.pz;
    return sqrt(dx * dx + dy * dy + dz * dz);
}

static double arrive_dist(void) {                 /* where the autopilot stops */
    if (A.tkind == T_PLANET) {
        planet_t *p = &lsys.p[A.tplan];
        return p->radius * RE_LY * (p->rings ? 9 : 5);
    }
    if (A.tkind == T_STAR) {               /* just outside its outermost planet, so the system is in view */
        if (lsys_on && lstar.seed == A.target.seed && lsys.n) {
            float amax = 0;
            for (int i = 0; i < lsys.n; i++) if (lsys.p[i].a > amax) amax = lsys.p[i].a;
            double d = amax * 1.6 * AU_LY, dmin = A.target.radius * RS_LY * 40;
            if (d < dmin) d = dmin;
            return d < 0.003 ? d : 0.003;
        }
        return 0.003;
    }
    if (A.tkind == T_DSO) return A.tdso.radius * (A.tdso.type == DSO_EMIS ? 0.8 : 2.0);
    return GAL_ENTER * 0.98;
}

static void lock_under(void) {
    if (under < 0) return;
    if (under_kind == U_DSO) { A.tdso = under_d; A.tkind = T_DSO; }
    else if (under_kind == U_GAL) { A.tgal = under; A.tkind = T_GALAXY; }
    else if (under_kind == U_PLANET) { A.tplan = under; A.tkind = T_PLANET; tprev_ok = 0; }
    else { sel_star(under_kind == U_FAR, under, &A.target); A.tkind = T_STAR; }
    A.has_target = 1;
    follow = 0;
}

static void target_name(char *b, int n) {
    if (A.tkind == T_PLANET) snprintf(b, n, "%s", lsys.p[A.tplan].name);
    else if (A.tkind == T_STAR) snprintf(b, n, "%s", A.target.name);
    else if (A.tkind == T_DSO) dso_name(&A.tdso, b, n);
    else snprintf(b, n, "%s galaxy", gal_name(A.tgal));
}

/* Crossing into another galaxy: its seed takes over, and the camera's
 * position is re-expressed in its coordinates. */
static void sc_check(void) {
    double p[3] = { gal_x(cur_gal) + A.cam.px, gal_y(cur_gal) + A.cam.py, gal_z(cur_gal) + A.cam.pz };
    if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < 15e6 * 15e6) return;
    double c0[3], c[3], best = 1e300;
    sc_center(sc_x, sc_y, sc_z, c0);
    double u[3] = { c0[0] + p[0], c0[1] + p[1], c0[2] + p[2] };       /* universe frame */
    int bx = sc_x, by = sc_y, bz = sc_z;
    for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) {
        int x = (int)floor(u[0] / SC_CELL + 0.5) + dx, y = (int)floor(u[1] / SC_CELL + 0.5) + dy,
            z = (int)floor(u[2] / SC_CELL + 0.5) + dz;
        if (!sc_exists(x, y, z)) continue;
        sc_center(x, y, z, c);
        double d = (u[0] - c[0]) * (u[0] - c[0]) + (u[1] - c[1]) * (u[1] - c[1]) + (u[2] - c[2]) * (u[2] - c[2]);
        if (d < best) { best = d; bx = x; by = y; bz = z; }
    }
    if (bx == sc_x && by == sc_y && bz == sc_z) return;
    sc_enter(bx, by, bz);
    sc_center(bx, by, bz, c);
    double q[3] = { u[0] - c[0], u[1] - c[1], u[2] - c[2] };
    int g = 0; double gd = 1e300;
    for (int i = 0; i < ngal; i++) {
        double ex = q[0] - gal_x(i), ey = q[1] - gal_y(i), ez = q[2] - gal_z(i), e = ex * ex + ey * ey + ez * ez;
        if (e < gd) { gd = e; g = i; }
    }
    cur_gal = -1;
    galaxy_enter(g);
    A.cam.px = q[0] - gal_x(g); A.cam.py = q[1] - gal_y(g); A.cam.pz = q[2] - gal_z(g);
    reset_lists();
    A.has_target = 0; A.autopilot = 0;
    const char *n = sc_name(bx, by, bz);
    toast("Entering the %s supercluster", n);
}

#define GAL_PASS 250000.0f                 /* ly: a galaxy this close counts as passed, for the journal */
static void galaxy_check(void) {
    sc_check();
    gbase_update();
    place_pass(-1);
    if (A.cam.px * A.cam.px + A.cam.py * A.cam.py + A.cam.pz * A.cam.pz < (double)GAL_PASS * GAL_PASS) place_pass(cur_gal);
    for (int i = 0; i < ngal; i++) {
        if (i == cur_gal) continue;
        float f[3];
        gal_relf(i, f);
        if (f[0] * f[0] + f[1] * f[1] + f[2] * f[2] < GAL_PASS * GAL_PASS) place_pass(i);
        if (f[0] * f[0] + f[1] * f[1] + f[2] * f[2] > (float)(GAL_ENTER * GAL_ENTER)) continue;
        double r[3];
        gal_rel(i, r);
        A.cam.px = -r[0]; A.cam.py = -r[1]; A.cam.pz = -r[2];
        int was_target = A.has_target && A.tkind == T_GALAXY && A.tgal == i;
        galaxy_enter(i);
        reset_lists();
        if (was_target || A.has_target) { A.has_target = 0; A.autopilot = 0; }
        if (was_target) A.cam.speed = 0;
        toast("Entering the %s galaxy", gal_name(i));
        return;
    }
}

/* ---------------- input ---------------- */
static void rename_done(const char *s) {
    name_set(&A.target, 0, s);
    star_gen(&A.target, A.target.sx, A.target.sy, A.target.sz, A.target.idx);
    cache_gen++;
    toast(s[0] ? "Named %s" : "Name reset: %s", A.target.name);
}

static int name_gi;
static void gname_done(const char *s) {
    name_galaxy(name_gi, s);
    toast(s[0] ? "Named the %s galaxy" : "Galaxy name cleared", s);
}

static void bookmark_done(const char *s) { bookmark_add(s[0] ? s : "Bookmark"); }

static void speed_mul(double f) {
    A.autopilot = 0;
    A.cam.speed = A.cam.speed < 1e-7 ? (f > 1 ? 1e-7 * f / 2 : 0) : A.cam.speed * f;
    if (A.cam.speed > MAX_SPEED) A.cam.speed = MAX_SPEED;
    if (A.cam.speed < 1e-7) A.cam.speed = 0;
}

void space_key(int k) {
    switch (k) {
    case K_CLICK:                                  /* target what is under the pointer */
        if (under >= 0) { A.has_target = 0; lock_under(); }
        else if (A.has_target) { A.has_target = 0; A.autopilot = 0; }
        break;
    case K_ENTER:
        if (!A.has_target) lock_under();
        if (A.has_target) {
            if (A.tkind == T_PLANET && target_dist() < arrive_dist() * 4) {   /* close: the full close-up */
                A.star = lstar; A.sys = lsys; A.sel = A.tplan + 1; A.body_ret = 1;
                log_visit(&lstar, &lsys);
                app_set_view(V_BODY);
            } else if (A.tkind == T_STAR && target_dist() < 0.05 && !lsys_on) { A.view = V_SYSTEM; system_enter(&A.target); }
            else if (A.tkind == T_STAR && target_dist() < 0.0035) { A.view = V_SYSTEM; system_enter(&A.target); }
            else { A.autopilot = 1; follow = 0; tprev_ok = 0; }
        }
        break;
    case K_TAB:
        if (lsys_on && lsys.n) {                       /* in a system: its star and planets in turn */
            static int pn;
            int cur = A.has_target && A.tkind == T_PLANET ? A.tplan + 1 : A.has_target && A.tkind == T_STAR && A.target.seed == lstar.seed ? 0 : -1;
            pn = (cur + 1) % (lsys.n + 1);
            if (pn == 0) { A.target = lstar; A.tkind = T_STAR; }
            else { A.tplan = pn - 1; A.tkind = T_PLANET; tprev_ok = 0; }
            A.has_target = 1; A.autopilot = 0; follow = 0;
            break;
        }
        /* fall through */
    {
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
        if (nb) {
            nth = (nth + 1) % nb;
            cache_star(best[nth], &A.target);
            A.tkind = T_STAR; A.has_target = 1; A.autopilot = 0;
        }
        break;
    }
    case K_BS: case 'x': A.has_target = 0; A.autopilot = 0; follow = 0; break;
    case '-': if (trate > 0) trate--; toast("Time: %s", TRATE_N[trate]); break;
    case '=': if (trate < 4) trate++; toast("Time: %s", TRATE_N[trate]); break;
    case ' ': A.cam.speed = 0; A.autopilot = 0; break;
    case 'w': speed_mul(2); break;                /* holding it keeps accelerating */
    case 's': speed_mul(0.5); break;
    case '+': speed_mul(10); break;               /* shift: coarse steps */
    case '_': speed_mul(0.1); break;
    case 'b': {
        char def[24];
        if (A.has_target) target_name(def, sizeof def);
        else snprintf(def, sizeof def, "%s", galaxy_region(A.cam.px, A.cam.py, A.cam.pz));
        ui_input("Bookmark this place as", def, bookmark_done);
        break;
    }
    case 'n':
        if (A.has_target && A.tkind == T_STAR) ui_input("Name this star", A.target.name, rename_done);
        else if (A.has_target && A.tkind == T_GALAXY) { name_gi = A.tgal; ui_input("Name this galaxy", "", gname_done); }
        else if (!A.has_target) { name_gi = cur_gal; ui_input("Name the galaxy you are in", "", gname_done); }
        else toast("Target a star or galaxy to name it");
        break;
    case 'j': app_set_view(V_JOURNAL); break;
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
    if (plat_held(K_LEFT))  { yaw(-turn * dpad(K_LEFT)); manual = 1; }
    if (plat_held(K_RIGHT)) { yaw(turn * dpad(K_RIGHT)); manual = 1; }
    if (plat_held(K_UP))    { pitch(turn * dpad(K_UP)); manual = 1; }
    if (plat_held(K_DOWN))  { pitch(-turn * dpad(K_DOWN)); manual = 1; }
    {   /* mouse: hold the right button to look around, the wheel sets the speed */
        int mx, my, dx, dy, b = plat_mouse(&mx, &my);
        plat_mouse_delta(&dx, &dy);
        if (app_modal()) b = 0, dx = dy = 0;
        if (b & 2) {
            plat_mouse_look(1);
            if (dx || dy) { float ms = 0.0025f * S.msens / 100.0f * 70.0f / S.fov; yaw(dx * ms); pitch((S.minvert ? dy : -dy) * ms); manual = 1; }
        } else {
            plat_mouse_look(0);
            if (dx || dy) mouse_t = plat_ms();
        }
        /* the pointer picks what is under it while it is being used; otherwise the reticle does */
        if (!(b & 2) && mouse_t && plat_ms() - mouse_t < 4000) { pick_x = (float)mx; pick_y = (float)my; }
        else { pick_x = scr_w * 0.5f; pick_y = scr_h * 0.5f; }
        int w = plat_wheel();
        if (w && follow) fdist *= pow(0.8, w);                /* following a planet: the wheel zooms */
        else if (w) speed_mul(pow(2.0, w));
    }
    if (plat_held('q')) roll(-turn);
    if (plat_held('e')) roll(turn);
    if (dt > 0 && plat_held('w')) {
        A.autopilot = 0;
        A.cam.speed = (A.cam.speed < 1e-7 ? 1e-7 : A.cam.speed) * pow(5.0, dt);
        if (A.cam.speed > MAX_SPEED) A.cam.speed = MAX_SPEED;
    }
    if (dt > 0 && plat_held('s')) {
        A.autopilot = 0;
        A.cam.speed /= pow(5.0, dt);
        if (A.cam.speed < 1e-7) A.cam.speed = 0;
    }
    if (plat_held('a') || plat_held('d')) {        /* strafe sideways at the flight speed */
        double v = (A.cam.speed > 0.002 ? A.cam.speed : 0.002) * dt * (plat_held('d') ? 1 : -1);
        A.cam.px += A.cam.rt[0] * v; A.cam.py += A.cam.rt[1] * v; A.cam.pz += A.cam.rt[2] * v;
        manual = 1;
    }
    if (manual) A.autopilot = 0;

    ft_days += dt * TRATE[trate];
    if (A.has_target && A.tkind == T_PLANET) {
        double now[3];
        planet_world(A.tplan, now);
        if (tprev_ok && (A.autopilot || follow)) {        /* keep pace with the planet as it moves */
            A.cam.px += now[0] - tprev[0]; A.cam.py += now[1] - tprev[1]; A.cam.pz += now[2] - tprev[2];
        }
        tprev[0] = now[0]; tprev[1] = now[1]; tprev[2] = now[2]; tprev_ok = 1;
        if (follow) {                                      /* turning orbits it; W/S move in and out */
            double rmin = lsys.p[A.tplan].radius * RE_LY * 1.15;
            if (plat_held('w')) fdist *= pow(0.3, dt);
            if (plat_held('s')) fdist *= pow(3.3, dt);
            if (fdist < rmin) fdist = rmin;
            A.cam.speed = 0;
            orthonormalize(&A.cam);
            A.cam.px = now[0] - A.cam.fw[0] * fdist; A.cam.py = now[1] - A.cam.fw[1] * fdist; A.cam.pz = now[2] - A.cam.fw[2] * fdist;
            galaxy_check();
            return;
        }
    } else follow = 0;

    if (A.autopilot && A.has_target) {
        double t[3];
        target_pos(t);
        double d = target_dist(), stop = arrive_dist();
        steer_to(t, dt);
        float lz = dot3(A.cam.fw, (float[]){ (float)((t[0] - A.cam.px) / d), (float)((t[1] - A.cam.py) / d),
                                              (float)((t[2] - A.cam.pz) / d) });
        double want = lz > 0.98f ? (d - stop) * 1.3 + stop * 0.5 : 0;
        A.cam.speed += (want - A.cam.speed) * (dt * 3 > 1 ? 1 : dt * 3);
        if (lz > 0.98f) {
            /* move straight at the target, never past the stopping point */
            double step = A.cam.speed * dt;
            if (step > d - stop * 0.999) step = d - stop * 0.999;
            if (step < 0) step = 0;
            A.cam.px += (t[0] - A.cam.px) / d * step;
            A.cam.py += (t[1] - A.cam.py) / d * step;
            A.cam.pz += (t[2] - A.cam.pz) / d * step;
        }
        if (target_dist() < stop) {
            A.autopilot = 0;
            A.cam.speed = 0;
            if (A.tkind == T_PLANET) { follow = 1; fdist = target_dist(); }
            if (A.tkind == T_STAR && S.autoenter) {
                A.view = V_SYSTEM;
                system_enter(&A.target);
                return;
            }
        }
    } else {
        A.cam.px += A.cam.fw[0] * A.cam.speed * dt;
        A.cam.py += A.cam.fw[1] * A.cam.speed * dt;
        A.cam.pz += A.cam.fw[2] * A.cam.speed * dt;
    }
    orthonormalize(&A.cam);
    galaxy_check();
}

/* ---------------- drawing ---------------- */
static inline int project(float x, float y, float z, float *sx, float *sy, float *depth) {
    float cx = x * A.cam.rt[0] + y * A.cam.rt[1] + z * A.cam.rt[2];
    float cy = x * A.cam.up[0] + y * A.cam.up[1] + z * A.cam.up[2];
    float cz = x * A.cam.fw[0] + y * A.cam.fw[1] + z * A.cam.fw[2];
    if (cz <= 0) return 0;
    *sx = scr_w * 0.5f + FOCAL * cx / cz;       /* always full-resolution pixels */
    *sy = scr_h * 0.5f - FOCAL * cy / cz;
    *depth = cz;
    return 1;
}

/* Accumulate the Milky Way into the haze buffer. Touches no framebuffer. */
HOT static void build_milky_way(void) {
    hz_w = (HAZE_H * scr_w + scr_h / 2) / scr_h;
    if (hz_w > HAZE_WMAX) hz_w = HAZE_WMAX;
    haze_init(&mw_haze, haze_mem, hz_w, HAZE_H);
    const float k = (float)HAZE_H / scr_h;
    float qx = (float)A.cam.px, qy = (float)A.cam.py, qz = (float)A.cam.pz;   /* float is plenty here */
    const float *R = A.cam.rt, *U = A.cam.up, *F = A.cam.fw;
    const float fo = FOCAL;
    ngrain = 0;
    float cd = sqrtf(qx * qx + qy * qy + qz * qz);
    float fade = (1 - gal_glow_w(cd)) * (1 + 2.0f * sstep(25000.0f, 100000.0f, cd));   /* far outside: a glow instead; brighter on the way, to match it */
    if (fade < 0.004f) return;
    for (int i = 0; i < NBG; i++) {
        float x = bg_pts[i].x * 2.0f - qx;
        float y = bg_pts[i].y * 2.0f - qy;
        float z = bg_pts[i].z * 2.0f - qz;
        float cz = x * F[0] + y * F[1] + z * F[2];
        if (cz <= 0) continue;
        float inv = fo / cz;
        float sx = scr_w * 0.5f + (x * R[0] + y * R[1] + z * R[2]) * inv;
        float sy = scr_h * 0.5f - (x * U[0] + y * U[1] + z * U[2]) * inv;
        if (sx < 0 || sx >= SCR_W || sy < 0 || sy >= SCR_H) continue;
        float d2 = x * x + y * y + z * z;
        float w = fade * 4.0e7f / (d2 + 1.0e8f);    /* softened inverse square */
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
}

/* a soft blob into the haze: centre (x,y) and radius in screen pixels */
static void haze_blob(float sx, float sy, float rad, float v, int r, int g, int b) {
    const float k = (float)HAZE_H / scr_h;
    float hr = rad * k;
    if (hr < 0.8f) {                                  /* smaller than a cell: its light in one point */
        float a = hr * hr * 1.6f + 0.02f;
        if (a > 1) a = 1;
        haze_add(&mw_haze, sx * k, sy * k, r * v * a, g * v * a, b * v * a);
        return;
    }
    haze_splat(&mw_haze, sx * k, sy * k, hr > 26 ? 26 : hr, r * v, g * v, b * v);
}

/* Nebulae and the other galaxies as glows in the haze */
static float sc_wn = 1;                          /* how much our supercluster shows as galaxies */
static void build_nebulae(void) {
    float fo = FOCAL;
    gbase_update();                                  /* the galaxy may have changed in galaxy_check */
    if (S.dso) for (int i = 0; i < ndsl; i++) {
        const dso_t *d = &dsl[i];
        int t = d->type;
        if (t == DSO_OPEN || t == DSO_GLOB) continue;
        float x = d->x - (float)A.cam.px, y = d->y - (float)A.cam.py, z = d->z - (float)A.cam.pz;
        float dist = sqrtf(x * x + y * y + z * z);
        float near = dist < d->radius * 8 ? 1 : 0.6f;
        rng_t r = { d->seed };
        float R = d->radius;
        int nb;
        float br;
        switch (t) {
        case DSO_EMIS: nb = 16; br = 0.30f; break;
        case DSO_REFL: nb = 9; br = 0.22f; break;
        case DSO_SNR: nb = 22; br = 0.26f; break;
        case DSO_DARK: nb = 10; br = 0.3f; break;
        default: nb = d->shape ? 10 : 5; br = 0.5f; break;        /* planetary */
        }
        br *= near;
        /* a tilt for shells and lobes, from the seed */
        float ax = rng_normal(&r), ay = rng_normal(&r), az = rng_normal(&r), al = sqrtf(ax * ax + ay * ay + az * az) + 1e-6f;
        ax /= al; ay /= al; az /= al;
        for (int b = 0; b < nb; b++) {
            float ox, oy, oz, rs = 0.5f;
            int second = 0;
            if (t == DSO_SNR || (t == DSO_PN && d->shape == 1) || (t == DSO_EMIS && d->shape == 2)) {
                /* a shell: knots on a sphere, filaments of two gases */
                float ct = rng_range(&r, -1, 1), ph = rng_f(&r) * 6.2831853f, st = sqrtf(1 - ct * ct);
                if (t == DSO_PN) { ct *= 0.25f; st = sqrtf(1 - ct * ct); }       /* a ring */
                if (t == DSO_SNR && d->shape == 1 && ph > 4.4f) continue;     /* torn open on one side */
                float k = R * (t == DSO_EMIS ? 0.7f : 0.85f);
                ox = st * cosf(ph) * k; oy = ct * k; oz = st * sinf(ph) * k;
                rs = t == DSO_SNR ? 0.32f : 0.3f;
                second = (b & 1);
            } else if (t == DSO_PN && d->shape == 2) {                       /* bipolar: two lobes */
                float s = (b & 1) ? 1.0f : -1.0f, f = 0.3f + 0.7f * rng_f(&r);
                ox = ax * s * R * f + rng_normal(&r) * R * 0.25f;
                oy = ay * s * R * f + rng_normal(&r) * R * 0.25f;
                oz = az * s * R * f + rng_normal(&r) * R * 0.25f;
                rs = 0.35f; second = b < 2;
            } else if (t == DSO_EMIS && d->shape == 1) {                     /* pillars: knots in columns */
                int col = b % 3;
                float cx = cosf(col * 2.1f + d->seed) * R * 0.4f, cz = sinf(col * 2.1f + d->seed) * R * 0.4f, h = rng_f(&r);
                ox = cx + rng_normal(&r) * R * 0.08f; oz = cz + rng_normal(&r) * R * 0.08f; oy = (h - 0.5f) * R * 1.2f;
                rs = 0.28f; second = h > 0.85f;
            } else {                                                         /* a cloud */
                float sp = t == DSO_PN ? 0.35f : t == DSO_REFL ? 0.45f : 0.6f;
                ox = rng_normal(&r) * R * sp; oy = rng_normal(&r) * R * sp * 0.6f; oz = rng_normal(&r) * R * sp;
                second = t == DSO_EMIS ? b % 4 == 3 : t == DSO_PN ? 0 : b % 3 == 2;
                if (t == DSO_DARK) second = b == 0;
            }
            float sx, sy, dep;
            if (!project(x + ox, y + oy, z + oz, &sx, &sy, &dep)) continue;
            float rad = FOCAL * R * rs / dep;
            if (sx < -rad || sx > SCR_W + rad || sy < -rad || sy > SCR_H + rad) continue;
            if (second) haze_blob(sx, sy, rad * (t == DSO_DARK ? 1.3f : 0.8f), br * (t == DSO_DARK ? 0.35f : 0.9f), d->r2, d->g2, d->b2);
            else haze_blob(sx, sy, rad, br, d->r, d->g, d->b);
        }
        if (t == DSO_PN || t == DSO_REFL) {                  /* the star at the heart */
            float sx, sy, dep;
            if (project(x, y, z, &sx, &sy, &dep)) haze_blob(sx, sy, FOCAL * R * 0.08f / dep, 0.5f * near, 220, 235, 255);
        }
    }
    {   /* other superclusters: faint glowing clouds; their places are worked out once per supercluster */
        static int16_t nc[342][3];                   /* offsets from ours, in 10,000 ly */
        static uint8_t nhue[342];
        static int8_t ncell[342][3];
        static uint32_t nkey = 0;
        if (nkey != sc_seed + 1) {
            nkey = sc_seed + 1;
            double c0[3], c[3];
            sc_center(sc_x, sc_y, sc_z, c0);
            int n = 0;
            for (int x = -3; x <= 3; x++) for (int y = -3; y <= 3; y++) for (int z = -3; z <= 3; z++) {
                if (!x && !y && !z) continue;
                ncell[n][0] = (int8_t)x; ncell[n][1] = (int8_t)y; ncell[n][2] = (int8_t)z;
                if (!sc_exists(sc_x + x, sc_y + y, sc_z + z)) { nc[n][0] = INT16_MIN; nhue[n++] = 0; continue; }
                sc_center(sc_x + x, sc_y + y, sc_z + z, c);
                for (int k = 0; k < 3; k++) nc[n][k] = (int16_t)((c[k] - c0[k]) / 1e4);
                nhue[n++] = (uint8_t)sc_seed_of(sc_x + x, sc_y + y, sc_z + z);
            }
        }
        const float k = 1e4f / (float)GAL_UNIT;
        int nbi = -1;
        float nbd = 3.5e7f;
        for (int i = -1; i < 342; i++) {
            float ox, oy, oz;
            uint8_t hue;
            if (i < 0) { ox = oy = oz = 0; hue = (uint8_t)sc_seed; }             /* ours, seen from far out */
            else {
                if (nc[i][0] == INT16_MIN) continue;        /* a void */
                ox = nc[i][0] * k; oy = nc[i][1] * k; oz = nc[i][2] * k; hue = nhue[i];
            }
            float rx = (ox - gbase[0]) * (float)GAL_UNIT, ry = (oy - gbase[1]) * (float)GAL_UNIT, rz = (oz - gbase[2]) * (float)GAL_UNIT;
            float dc = sqrtf(rx * rx + ry * ry + rz * rz);
            if (i >= 0 && dc < nbd) { nbd = dc; nbi = i; }
            float wc = 1 - sc_ind_w(dc);                    /* close by, its galaxies are drawn instead */
            if (wc < 0.01f) continue;
            float sx, sy, dep;
            if (!project(rx, ry, rz, &sx, &sy, &dep)) continue;
            float rad = fo * 7.0e6f / dep;
            if (sx < -rad || sx > SCR_W + rad || sy < -rad || sy > SCR_H + rad) continue;
            float t = hue / 255.0f;
            haze_blob(sx, sy, rad, 0.22f * wc, (int)(150 + 60 * t), (int)(130 + 30 * t), (int)(220 - 80 * t));
            haze_blob(sx, sy, rad * 0.3f, 0.25f * wc, 230, 210, 200);
        }
        /* the nearest other supercluster: its galaxies, as we come near enough to see them */
        static galaxy_t ngx[NGAL_MAX];
        static int nkx = 1 << 30, nky, nkz, nkn;
        sc_wn = 0;
        if (nbi >= 0) {
            int x = sc_x + ncell[nbi][0], y = sc_y + ncell[nbi][1], z = sc_z + ncell[nbi][2];
            if (x != nkx || y != nky || z != nkz || nkn != ngal) {
                sc_layout(x, y, z, ngx, ngal);
                nkx = x; nky = y; nkz = z; nkn = ngal;
            }
            float wi = sc_ind_w(nbd);
            if (wi > 0.01f) {
                uint32_t ns = sc_seed_of(x, y, z);
                float ox = nc[nbi][0] * k - gbase[0], oy = nc[nbi][1] * k - gbase[1], oz = nc[nbi][2] * k - gbase[2];
                for (int i = 0; i < ngal; i++) {
                    float gx = (ox + ngx[i].x) * (float)GAL_UNIT, gy = (oy + ngx[i].y) * (float)GAL_UNIT, gz = (oz + ngx[i].z) * (float)GAL_UNIT;
                    float sx, sy, dep;
                    if (!project(gx, gy, gz, &sx, &sy, &dep)) continue;
                    if (sx < -60 || sx > SCR_W + 60 || sy < -60 || sy > SCR_H + 60) continue;
                    uint8_t gr, gg, gb;
                    gal_color_seed(gal_seed_sc(ns, i), &gr, &gg, &gb);
                    haze_blob(sx, sy, fo * 45000 * 0.4f / dep, 0.6f * wi, gr, gg, gb);
                }
            }
        }
        sc_wn = sc_ind_w(sqrtf(gbase[0] * gbase[0] + gbase[1] * gbase[1] + gbase[2] * gbase[2]) * (float)GAL_UNIT);
    }
    /* galaxies: a core and a tilted disc of blobs; ours too once we are far outside it */
    if (sc_wn < 0.01f) return;                       /* our supercluster is one cloud from here */
    for (int i = 0; i < ngal; i++) {
        float rp[3];
        gal_relf(i, rp);
        float x = rp[0], y = rp[1], z = rp[2];
        float gw = gal_glow_w(sqrtf(x * x + y * y + z * z)) * sc_wn;   /* inside it, its stars are drawn instead */
        if (gw < 0.01f) continue;
        {   /* cheap rejection before any per-galaxy setup */
            float sx0, sy0, d0;
            if (!project(x, y, z, &sx0, &sy0, &d0)) continue;
            if (sx0 < -400 || sx0 > SCR_W + 400 || sy0 < -400 || sy0 > SCR_H + 400) continue;
        }
        uint8_t gr, gg, gb;
        gal_color(i, &gr, &gg, &gb);
        float n[3] = { 0, 1, 0 }, u[3], v[3];       /* every disc lies in the X-Z plane */
        if (i == cur_gal) { n[0] = 0; n[1] = 1; n[2] = 0; }
        float a[3] = { fabsf(n[0]) < 0.9f ? 1.0f : 0.0f, fabsf(n[0]) < 0.9f ? 0.0f : 1.0f, 0 };
        u[0] = n[1] * a[2] - n[2] * a[1]; u[1] = n[2] * a[0] - n[0] * a[2]; u[2] = n[0] * a[1] - n[1] * a[0];
        normalize(u);
        v[0] = n[1] * u[2] - n[2] * u[1]; v[1] = n[2] * u[0] - n[0] * u[2]; v[2] = n[0] * u[1] - n[1] * u[0];
        float sx, sy, dep;
        if (!project(x, y, z, &sx, &sy, &dep)) continue;
        float R = 45000;
        if (sx < -400 || sx > SCR_W + 400 || sy < -400 || sy > SCR_H + 400) continue;
        int gm = i == cur_gal ? cur_morph : gal_morph(i);
        rng_t q = { gal_seed(i) * 0x9E3779B97F4A7C15ull + 7 };
        if (gm == GM_ELLIPTICAL) {                                             /* one smooth glow */
            haze_blob(sx, sy, fo * R * 0.55f / dep, (0.5f) * gw, gr, gg, gb);
            haze_blob(sx, sy, fo * R * 0.22f / dep, (0.6f) * gw, 255, 220, 170);
            continue;
        }
        haze_blob(sx, sy, fo * R * (gm == GM_LENTICULAR ? 0.4f : gm == GM_IRREGULAR ? 0.15f : 0.3f) / dep,
                  (gm == GM_RING ? 0.45f : 0.6f) * gw, 255, 225, 180);                 /* the warm core */
        if (fo * R / dep < 3) continue;                                       /* too small for a disc */
        int nb = gm == GM_RING ? 14 : gm == GM_IRREGULAR ? 6 : 8;
        float qa = rng_f(&q) * 6.2831853f;
        for (int b = 0; b < nb; b++) {
            float an = b * 6.2831853f / nb + qa, rr = R * (gm == GM_RING ? 0.6f : 0.5f), sz = gm == GM_RING ? 0.4f : 0.3f, bb = 0.2f;
            if (gm == GM_IRREGULAR) { an = rng_f(&q) * 6.2831853f; rr = R * rng_range(&q, 0.1f, 0.6f); sz = rng_range(&q, 0.15f, 0.35f); bb = 0.3f; }
            if (gm == GM_RING) { sz = 0.2f; bb = 0.22f; }
            if (gm == GM_LENTICULAR) { rr = R * 0.4f; bb = 0.12f; }
            float ca = cosf(an) * rr, sa = sinf(an) * rr;
            float px = x + u[0] * ca + v[0] * sa, py = y + u[1] * ca + v[1] * sa, pz = z + u[2] * ca + v[2] * sa;
            if (!project(px, py, pz, &sx, &sy, &dep)) continue;
            haze_blob(sx, sy, fo * R * sz / dep, (bb) * gw, gr, gg, gb);
        }
        if (gm == GM_BARRED) for (int b = -1; b <= 1; b += 2) {               /* the bar */
            float ca = cosf(qa) * R * 0.2f * b, sa = sinf(qa) * R * 0.2f * b;
            float px = x + u[0] * ca + v[0] * sa, py = y + u[1] * ca + v[1] * sa, pz = z + u[2] * ca + v[2] * sa;
            if (project(px, py, pz, &sx, &sy, &dep)) haze_blob(sx, sy, fo * R * 0.15f / dep, (0.4f) * gw, 255, 220, 170);
        }
    }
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
    float l2 = e + (-0.34484843f * m + 2.02466578f) * m - 1.67487759f;
    return l2 * 0.30103f;
}

static float best_e, boff, now_s;

/* a point of light: lg is log10 of its luminosity (Lsun), d2 its distance squared */
static inline void draw_point(float sx, float sy, float lg, float d2, int r, int g, int b) {
    float bb = (lg + boff - fast_log10(d2 > 1e-10f ? d2 : 1e-10f)) * (1 / 3.4f);
    if (bb <= 0.03f) return;
    if (bb <= 1) gfx_add((int)sx, (int)sy, (int)(r * bb), (int)(g * bb), (int)(b * bb));
    else {
        float rad = 0.5f + (bb - 1) * 1.6f;
        if (rad > 60) rad = 60;
        gfx_glow(sx, sy, rad, r, g, b);
    }
}

HOT static void draw_list(const cstar_t *list, int n, float cx, float cy, float cz, int far) {
    for (int i = 0; i < n; i++) {
        const cstar_t *c = &list[i];
        if (far && abs(fsx + c->dx - csx) <= CACHE_R && abs(fsy + c->dy - csy) <= CACHE_R &&
            abs(fsz + c->dz - csz) <= CACHE_R) continue;          /* already in the near list */
        float x = c->x - cx, y = c->y - cy, z = c->z - cz;
        if (!far && i == lidx && lsys_on) {          /* the star you are at: its exact place, not the list's rounded one */
            x = (float)(lstar.x - A.cam.px); y = (float)(lstar.y - A.cam.py); z = (float)(lstar.z - A.cam.pz);
        }
        float sx, sy, dep;
        if (!project(x, y, z, &sx, &sy, &dep)) continue;
        if (sx < -40 || sx > SCR_W + 40 || sy < -40 || sy > SCR_H + 40) continue;
        float d2 = x * x + y * y + z * z;
        if (c->kind == SK_BH) {
            if (d2 < 25) gfx_circle((int)sx, (int)sy, 2, rgb565(90, 60, 140));
        } else {
            float lg = c->llum * 0.00025f - 6;
            if (c->var && S.anim && ((c->var & 7) != VAR_PULSAR || S.pulsar)) {
                float t = now_s * vrate[c->var >> 3] + c->vph * (1 / 256.0f);
                lg += var_dlog(c->var & 7, t - (float)(int)t);
            }
            draw_point(sx, sy, lg, d2, c->r, c->g, c->b);
        }
        float ex = sx - pick_x, ey = sy - pick_y, e = ex * ex + ey * ey;
        if (e < best_e) { best_e = e; under = i; under_kind = far ? U_FAR : U_NEAR; }
    }
}

static void draw_stars(void) {
    best_e = 22.0f * 22.0f * ui_s * ui_s;
    under = -1;
    boff = 6.6f + S.bright * 0.1f;                    /* quarter magnitudes */
    now_s = plat_ms() * 0.001f;
    now_s -= 1000.0f * (float)(int)(now_s / 1000.0f); /* keep float precision */
    draw_list(cache, ncache, (float)(A.cam.px - cox), (float)(A.cam.py - coy), (float)(A.cam.pz - coz), 0);
    if (nfar > 0)
        draw_list(far_live, nfar, (float)(A.cam.px - fsx * SECTOR_LY), (float)(A.cam.py - fsy * SECTOR_LY),
                  (float)(A.cam.pz - fsz * SECTOR_LY), 1);
}

static const uint8_t MEMBER_COL[2][4][3] = {
    { { 170, 200, 255 }, { 210, 225, 255 }, { 255, 250, 245 }, { 255, 200, 140 } },   /* young */
    { { 255, 235, 200 }, { 255, 210, 150 }, { 255, 180, 120 }, { 220, 230, 255 } },   /* old */
};

/* one deep-sky object: member stars when close, a point of light from afar */
static float dso_lg_off;                         /* fades the globular clusters with their galaxy */
static void draw_dso(const dso_t *d) {
    float x = d->x - (float)A.cam.px, y = d->y - (float)A.cam.py, z = d->z - (float)A.cam.pz;
    float d2 = x * x + y * y + z * z, sx, sy, dep;
    if (d2 > 2.5e10f) return;                         /* >160 kly: lost in its galaxy's glow */
    int cl = d->type == DSO_OPEN || d->type == DSO_GLOB || d->type == DSO_EMIS;
    if (cl && d2 < d->radius * d->radius * 900) {
        rng_t r = { d->seed ^ 0x5157ull };
        int old = d->type == DSO_GLOB;
        float cr = d->radius * (old ? 1.0f : 0.45f);
        for (int i = 0; i < d->members; i++) {
            float mx, my, mz;
            if (old) {                                 /* concentrated toward the middle */
                float u = rng_f(&r), q = cr * u * u * u + cr * 0.04f;
                float ct = rng_range(&r, -1, 1), ph = rng_f(&r) * 6.2831853f, st = sqrtf(1 - ct * ct);
                mx = q * st * cosf(ph); my = q * ct; mz = q * st * sinf(ph);
            } else { mx = rng_normal(&r) * cr; my = rng_normal(&r) * cr; mz = rng_normal(&r) * cr; }
            float lg = old ? rng_range(&r, -0.5f, 2.3f) : rng_range(&r, -0.8f, 3.2f);
            const uint8_t *c = MEMBER_COL[old][rng_u32(&r) & 3];
            float px = x + mx, py = y + my, pz = z + mz;
            if (!project(px, py, pz, &sx, &sy, &dep)) continue;
            if (sx < -40 || sx > SCR_W + 40 || sy < -40 || sy > SCR_H + 40) continue;
            draw_point(sx, sy, lg + dso_lg_off, px * px + py * py + pz * pz, c[0], c[1], c[2]);
        }
    } else if (project(x, y, z, &sx, &sy, &dep)) {
        if (sx >= -40 && sx <= SCR_W + 40 && sy >= -40 && sy <= SCR_H + 40)
            draw_point(sx, sy, log10f(d->lum) + dso_lg_off, d2, d->r, d->g, d->b);
    }
    if (!project(x, y, z, &sx, &sy, &dep)) return;
    float ex = sx - pick_x, ey = sy - pick_y, e = ex * ex + ey * ey;
    if (e < best_e && d2 > d->radius * d->radius) { best_e = e; under = 0; under_kind = U_DSO; under_d = *d; }
}

static void draw_deep_sky(void) {
    if (S.dso) {
        for (int i = 0; i < ndsl; i++) draw_dso(&dsl[i]);
        float cd = sqrtf((float)(A.cam.px * A.cam.px + A.cam.py * A.cam.py + A.cam.pz * A.cam.pz));
        float fade = 1 - gal_glow_w(cd * 0.8f);
        if (fade > 0.01f) {
            dso_lg_off = log10f(fade);
            for (int i = 0; i < NGLOB; i++) draw_dso(&globs[i]);
            dso_lg_off = 0;
        }
    }
    for (int i = 0; i < ngal; i++) {                   /* galaxies can be picked too */
        if (i == cur_gal) continue;
        float rp[3];
        gal_relf(i, rp);
        float sx, sy, dep;
        if (!project(rp[0], rp[1], rp[2], &sx, &sy, &dep)) continue;
        float ex = sx - pick_x, ey = sy - pick_y, e = ex * ex + ey * ey;
        if (e < best_e) { best_e = e; under = i; under_kind = U_GAL; }
    }
}

static void draw_bracket(float sx, float sy, uint16_t col) {   /* sx, sy in full-resolution pixels */
    int x = (int)(sx / ui_s), y = (int)(sy / ui_s), s = 7, l = 3;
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
        static const char suf[] = "KMBTQ";
        int i = 0;
        c /= 1000;
        while (c >= 1000 && i < 4) { c /= 1000; i++; }
        snprintf(b, n, c < 10 ? "%.2f%c c" : c < 100 ? "%.1f%c c" : "%.0f%c c", c, suf[i]);
    }
}

static void fmt_time(char *b, int n, double s) {
    if (s < 60) snprintf(b, n, "%.0fs", s < 1 ? 1 : s);
    else if (s < 3600) snprintf(b, n, "%dm %02ds", (int)(s / 60), (int)s % 60);
    else if (s < 86400) snprintf(b, n, "%.1f h", s / 3600);
    else if (s < 3.15576e7 * 2) snprintf(b, n, "%.0f days", s / 86400);
    else snprintf(b, n, "%.3g years", s / 3.15576e7);
}

/* time to arrive at the target, from the speed and heading */
static int eta(char *b, int n) {
    double d = target_dist() - arrive_dist();
    if (d <= 0) { snprintf(b, n, "arrived"); return 1; }
    if (A.autopilot) {                                 /* it slows as it nears: about log-shaped */
        double r = d / (arrive_dist() + 1e-3);
        fmt_time(b, n, 1.5 + log(r > 1 ? r : 1) / 1.3);
        return 1;
    }
    double t[3];
    target_pos(t);
    float dir[3] = { (float)(t[0] - A.cam.px), (float)(t[1] - A.cam.py), (float)(t[2] - A.cam.pz) };
    normalize(dir);
    float closing = (float)A.cam.speed * dot3(dir, A.cam.fw);
    if (closing <= 0) { snprintf(b, n, "--"); return 0; }
    fmt_time(b, n, d / closing);
    return 1;
}

/* ---------------- planets in flight ---------------- */
/* a lit, textured, turning globe at (sx, sy), radius rp pixels */
static void draw_globe_at(const planet_t *p, float sx, float sy, float rp, const float *L) {
    int tw, th;
    const uint16_t *tx = planet_texture(p, &tw, &th);
    if (!tx) return;
    const float *R = A.cam.rt, *U = A.cam.up, *F = A.cam.fw;
    float tl = p->tilt * 0.0174533f, ct = cosf(tl), st = sinf(tl);
    float ax[3] = { 1, 0, 0 }, ay[3] = { 0, ct, st }, az[3] = { 0, -st, ct };   /* the planet's axes */
    double turns = ft_days * 24.0 / (p->day > 0.1f ? p->day : 0.1f);
    float spin = (float)(turns - floor(turns)) * 6.2831853f;
    uint8_t ar = 0, ag = 0, ab = 0;
    switch (p->atm) {
    case ATM_N2: case ATM_N2O2: ar = 90; ag = 150; ab = 255; break;
    case ATM_CO2: ar = 230; ag = 190; ab = 120; break;
    case ATM_N2CH4: ar = 200; ag = 160; ab = 90; break;
    case ATM_H2HE: ar = 150; ag = 180; ab = 220; break;
    case ATM_STEAM: ar = 255; ag = 140; ab = 80; break;
    default: break;
    }
    float glow = p->type == PT_LAVA ? 0.16f : p->type == PT_HOTJUP ? 0.12f : p->type == PT_VOLCANIC ? 0.05f : 0.02f;
    int x0 = (int)(sx - rp) - 1, x1 = (int)(sx + rp) + 1, y0 = (int)(sy - rp) - 1, y1 = (int)(sy + rp) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > scr_w - 1) x1 = scr_w - 1;
    if (y1 > scr_h - 1) y1 = scr_h - 1;
    float inv = 1.0f / rp;
    for (int y = y0; y <= y1; y++) {
        float ny = -((y + 0.5f) - sy) * inv;
        uint16_t *row = fb + (size_t)y * scr_w;
        for (int x = x0; x <= x1; x++) {
            float nx = ((x + 0.5f) - sx) * inv, q = 1 - nx * nx - ny * ny;
            if (q <= 0) continue;
            float nz = sqrtf(q);
            float n0 = R[0] * nx + U[0] * ny - F[0] * nz, n1 = R[1] * nx + U[1] * ny - F[1] * nz, n2 = R[2] * nx + U[2] * ny - F[2] * nz;
            float d = n0 * L[0] + n1 * L[1] + n2 * L[2];
            float lit = (d > 0 ? d : 0) + glow;
            float px = n0 * ax[0] + n1 * ax[1] + n2 * ax[2], py = n0 * ay[0] + n1 * ay[1] + n2 * ay[2], pz = n0 * az[0] + n1 * az[1] + n2 * az[2];
            float lat = asinf(py > 1 ? 1 : py < -1 ? -1 : py), lon = atan2f(pz, px) + spin;
            float uf = lon * 0.15915494f;
            uf -= floorf(uf);
            int u = (int)(uf * tw), v = (int)((lat * 0.31830989f + 0.5f) * th);
            if (u >= tw) u = tw - 1;
            if (v < 0) v = 0;
            if (v >= th) v = th - 1;
            uint16_t c = tx[v * tw + u];
            float r = ((c >> 8) & 0xF8) * lit, g = ((c >> 3) & 0xFC) * lit, b = ((c << 3) & 0xF8) * lit;
            if (ar) {                                      /* a thin atmosphere at the lit limb */
                float rim = (1 - nz) * (1 - nz) * (1 - nz) * (d + 0.35f > 0 ? (d + 0.35f > 1 ? 1 : d + 0.35f) : 0);
                r += ar * rim; g += ag * rim; b += ab * rim;
            }
            row[x] = rgb565(r > 255 ? 255 : (int)r, g > 255 ? 255 : (int)g, b > 255 ? 255 : (int)b);
        }
    }
}

/* rings: a flat band of specks in the planet's equator, the near half over the globe */
static void draw_rings_at(const planet_t *p, const float *rel, float rp_ly, float rp, int front) {
    float tl = p->tilt * 0.0174533f, ct = cosf(tl), st = sinf(tl);
    float ax[3] = { 1, 0, 0 }, az[3] = { 0, -st, ct };
    rng_t q = { p->seed ^ 0x416E67ull };
    float nf = 1400 + rp * rp * 1.2f;                   /* denser as it grows on screen */
    if (nf > 120000) nf = 120000;
    int n = (int)nf;
    float br = 0.55f * sqrtf(1400.0f / nf) * 2.5f;
    if (br > 0.55f) br = 0.55f;
    if (br < 0.12f) br = 0.12f;
    for (int i = 0; i < n; i++) {
        float u = rng_f(&q);
        if (u > 0.55f && u < 0.6f) continue;               /* a gap in the rings */
        float r = rp_ly * (1.4f + 0.9f * u), a = rng_f(&q) * 6.2831853f, ca = cosf(a) * r, sa = sinf(a) * r;
        float x = rel[0] + ax[0] * ca + az[0] * sa, y = rel[1] + ax[1] * ca + az[1] * sa, z = rel[2] + ax[2] * ca + az[2] * sa;
        float behind = (x * x + y * y + z * z) > (rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
        if (behind == front) continue;
        float sx, sy, dep;
        if (!project(x, y, z, &sx, &sy, &dep)) continue;
        int k = (int)(rng_f(&q) * 60);
        gfx_add((int)sx, (int)sy, (int)((150 + k) * br), (int)((140 + k) * br), (int)((120 + k) * br));
    }
}

static void draw_local(void) {
    for (int i = 0; i < MAXP; i++) plx[i] = -1;
    if (!lsys_on) return;
    float srel[3] = { (float)(lstar.x - A.cam.px), (float)(lstar.y - A.cam.py), (float)(lstar.z - A.cam.pz) };
    float sd = sqrtf(srel[0] * srel[0] + srel[1] * srel[1] + srel[2] * srel[2]);
    float fade = 1 - sstep((float)LSYS_R * 0.5f, (float)LSYS_R, sd);      /* the system fades in as you arrive */
    float sx, sy, dep;
    /* the star's disc, once it is more than a point */
    if (lstar.kind != SK_BH && project(srel[0], srel[1], srel[2], &sx, &sy, &dep)) {
        float rr = FOCAL * lstar.radius * (float)RS_LY / dep;
        if (rr > 1.2f) {
            gfx_glow(sx, sy, rr * 3, lstar.r / 3, lstar.g / 3, lstar.b / 3);
            int r0 = (int)rr + 1;
            for (int y = -r0; y <= r0; y++) for (int x = -r0; x <= r0; x++)
                if (x * x + y * y <= rr * rr) gfx_pset((int)sx + x, (int)sy + y, rgb565((lstar.r + 255) / 2, (lstar.g + 255) / 2, (lstar.b + 255) / 2));
        }
    }
    if (lstar.binary && lstar.c_kind != SK_BH) {   /* the companion star, on its own wide orbit */
        rng_t q = { lstar.seed ^ 0xB1A7ull };
        float a = rng_f(&q) * 6.2831853f, el = rng_range(&q, -0.3f, 0.3f), sep = lstar.c_sep * (float)AU_LY;
        float c[3] = { srel[0] + cosf(a) * cosf(el) * sep, srel[1] + sinf(el) * sep, srel[2] + sinf(a) * cosf(el) * sep };
        if (project(c[0], c[1], c[2], &sx, &sy, &dep)) {
            float d2 = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
            draw_point(sx, sy, log10f(lstar.c_lum > 1e-9f ? lstar.c_lum : 1e-9f), d2, lstar.cr, lstar.cg, lstar.cb);
            float rr = FOCAL * lstar.c_radius * (float)RS_LY / dep;
            if (rr > 1.2f) {
                int r0 = (int)rr + 1;
                for (int y = -r0; y <= r0; y++) for (int x = -r0; x <= r0; x++)
                    if (x * x + y * y <= rr * rr) gfx_pset((int)sx + x, (int)sy + y, rgb565((lstar.cr + 255) / 2, (lstar.cg + 255) / 2, (lstar.cb + 255) / 2));
            }
        }
    }
    /* orbits: dotted ellipses */
    for (int i = 0; i < lsys.n; i++) {
        planet_t *p = &lsys.p[i];
        int tgt = A.has_target && A.tkind == T_PLANET && A.tplan == i;
        int br = (int)((tgt ? 120 : 55) * fade);
        if (br < 3) continue;
        float o[3];
        for (int k = 0; k < 160; k++) {
            orbit_point(p, k * (6.2831853f / 160), o);
            float x = srel[0] + o[0] * (float)AU_LY, y = srel[1] + o[2] * (float)AU_LY, z = srel[2] + o[1] * (float)AU_LY;
            if (project(x, y, z, &sx, &sy, &dep)) gfx_add((int)sx, (int)sy, br / 2, br * 3 / 4, br);
        }
    }
    /* planets, far to near */
    int ord[MAXP], n = lsys.n;
    float dd[MAXP], rel[MAXP][3];
    for (int i = 0; i < n; i++) {
        double w[3];
        planet_world(i, w);
        rel[i][0] = (float)(w[0] - A.cam.px); rel[i][1] = (float)(w[1] - A.cam.py); rel[i][2] = (float)(w[2] - A.cam.pz);
        dd[i] = rel[i][0] * rel[i][0] + rel[i][1] * rel[i][1] + rel[i][2] * rel[i][2];
        int j = i;
        while (j > 0 && dd[ord[j - 1]] < dd[i]) { ord[j] = ord[j - 1]; j--; }
        ord[j] = i;
    }
    for (int k = 0; k < n; k++) {
        int i = ord[k];
        planet_t *p = &lsys.p[i];
        float *r = rel[i];
        if (!project(r[0], r[1], r[2], &sx, &sy, &dep)) continue;
        float rp_ly = p->radius * (float)RE_LY, rp = FOCAL * rp_ly / dep;
        if (sx < -rp - 50 || sx > scr_w + rp + 50 || sy < -rp - 50 || sy > scr_h + rp + 50) continue;
        uint8_t cr, cg, cb;
        planet_color(p, &cr, &cg, &cb);
        if (rp < 1.5f) {                                  /* a point you can find */
            gfx_glow(sx, sy, 1.6f, (int)(cr * 0.6f * fade), (int)(cg * 0.6f * fade), (int)(cb * 0.6f * fade));
            gfx_add((int)sx, (int)sy, (int)(cr * fade), (int)(cg * fade), (int)(cb * fade));
        } else {
            float L[3] = { srel[0] - r[0], srel[1] - r[1], srel[2] - r[2] };
            float ll = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]) + 1e-20f;
            L[0] /= ll; L[1] /= ll; L[2] /= ll;
            if (p->rings && rp > 3) draw_rings_at(p, r, rp_ly, rp, 0);
            draw_globe_at(p, sx, sy, rp, L);
            if (p->rings && rp > 3) draw_rings_at(p, r, rp_ly, rp, 1);
        }
        if (sx >= 0 && sx < scr_w && sy >= 0 && sy < scr_h && fade > 0.3f) {
            plx[i] = (int16_t)(sx / ui_s); ply[i] = (int16_t)(sy / ui_s);
            float ex = sx - pick_x, ey = sy - pick_y, e = ex * ex + ey * ey;
            if (rp > 6 && e < rp * rp) e = 0;                /* anywhere on its disc */
            if (e < best_e) { best_e = e; under = i; under_kind = U_PLANET; }
        }
    }
}

static void draw_hud(void) {
    char buf[40], nm[32];
    static star_t us;
    static int us_i = -1, us_kind, us_gen = -1;
    if (!S.hud) {
        if (A.has_target) {
            double t[3]; float sx, sy, d;
            target_pos(t);
            if (project((float)(t[0] - A.cam.px), (float)(t[1] - A.cam.py), (float)(t[2] - A.cam.pz), &sx, &sy, &d))
                draw_bracket(sx, sy, C_ACCENT);
        }
        if (S.fps) gfx_textf(SCR_W - 3 - FONT_W * 8, 2, C_DIM, "%4.1f fps", A.fps);
        return;
    }
    gfx_shade(0, 0, SCR_W, 15);
    static char reg[40];
    static int32_t rsx = 0x7FFFFFFF, rsy, rsz;
    static uint32_t rgal = 1;
    if (rsx != csx || rsy != csy || rsz != csz || rgal != galaxy_seed) {   /* only changes between sectors */
        snprintf(reg, sizeof reg, "%s", galaxy_region(A.cam.px, A.cam.py, A.cam.pz));
        rsx = csx; rsy = csy; rsz = csz; rgal = galaxy_seed;
    }
    gfx_textf(3, 2, C_DIM, "%s", reg);
    double rc = sqrt(A.cam.px * A.cam.px + A.cam.pz * A.cam.pz);
    fmt_dist_ly(buf, sizeof buf, rc);
    gfx_textf(SCR_W - 3 - FONT_W * (int)(strlen(buf) + 5), 2, C_DIM, "core %s", buf);

    /* reticle */
    if (S.crosshair) {
        gfx_line(CX - 8, CY, CX - 4, CY, C_DIM); gfx_line(CX + 4, CY, CX + 8, CY, C_DIM);
        gfx_line(CX, CY - 8, CX, CY - 4, C_DIM); gfx_line(CX, CY + 4, CX, CY + 8, C_DIM);
    }

    int ustar = under >= 0 && (under_kind == U_NEAR || under_kind == U_FAR);
    if (!A.has_target && under >= 0) {
        float sx = 0, sy = 0, d;
        int vis = 0;
        if (ustar) {
            if (us_i != under || us_kind != under_kind || us_gen != cache_gen) {
                sel_star(under_kind == U_FAR, under, &us);
                us_i = under; us_kind = under_kind; us_gen = cache_gen;
            }
            vis = project((float)(us.x - A.cam.px), (float)(us.y - A.cam.py), (float)(us.z - A.cam.pz), &sx, &sy, &d);
        } else if (under_kind == U_PLANET) {
            vis = plx[under] >= 0;
            sx = (float)plx[under] * ui_s; sy = (float)ply[under] * ui_s;
        } else if (under_kind == U_DSO) {
            vis = project(under_d.x - (float)A.cam.px, under_d.y - (float)A.cam.py, under_d.z - (float)A.cam.pz, &sx, &sy, &d);
        } else {
            double rp[3];
            gal_rel(under, rp);
            vis = project((float)rp[0], (float)rp[1], (float)rp[2], &sx, &sy, &d);
        }
        if (vis) draw_bracket(sx, sy, C_DIM);
    }

    if (lsys_on) {                                     /* the planets' names, and the clock */
        for (int i = 0; i < lsys.n; i++) {
            if (plx[i] < 0 || ply[i] < 18 || ply[i] > SCR_H - 54) continue;
            int tgt = A.has_target && A.tkind == T_PLANET && A.tplan == i;
            if (tgt || (under_kind == U_PLANET && under == i)) continue;    /* those have their own label */
            gfx_text(plx[i] + 5, ply[i] - FONT_H / 2, lsys.p[i].name + (strlen(lsys.p[i].name) > 14 ? strlen(lsys.p[i].name) - 14 : 0),
                     rgb565(110, 130, 160));
        }
        gfx_textf(3, 16, C_DIM, "%s system, %d planets   time %s  (- / =)", lstar.name, lsys.n, TRATE_N[trate]);
    }
    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    if (A.has_target) {
        double t[3];
        float sx, sy, d;
        target_pos(t);
        if (project((float)(t[0] - A.cam.px), (float)(t[1] - A.cam.py), (float)(t[2] - A.cam.pz), &sx, &sy, &d))
            draw_bracket(sx, sy, C_ACCENT);
        fmt_dist_ly(buf, sizeof buf, target_dist());
        target_name(nm, sizeof nm);
        gfx_textf(3, SCR_H - 38, C_ACCENT, "%s", nm);
        gfx_textf(SCR_W - 3 - FONT_W * (int)strlen(buf), SCR_H - 38, C_TEXT, "%s", buf);
        if (A.tkind == T_PLANET) {
            planet_t *p = &lsys.p[A.tplan];
            gfx_textf(3, SCR_H - 26, C_DIM, "%s, %.2g Earth masses, %.0f K", planet_type_name(p), p->mass, p->tsurf);
            static const char *const FT = "FOLLOWING  ENTER close-up  X off";
            if (follow) gfx_text(SCR_W - 3 - FONT_W * (int)strlen(FT), SCR_H - 26, FT, C_GOOD);
        } else if (A.tkind == T_STAR) {
            star_t *s = &A.target;
            gfx_textf(3 + FONT_W * 19, SCR_H - 38, C_TEXT, "%s%s", s->spec, s->binary ? " +comp." : "");
            if (s->var) gfx_textf(3, SCR_H - 26, C_DIM, "%s", var_name(s->var));
            else gfx_textf(3, SCR_H - 26, C_DIM, "%s  %.2g Msun  %.3g Lsun", star_kind_name(s->kind), s->mass, s->lum);
        } else if (A.tkind == T_DSO) {
            fmt_dist_ly(nm, sizeof nm, A.tdso.radius * 2);
            gfx_textf(3, SCR_H - 26, C_DIM, "%s, %s across", dso_type_name(A.tdso.type), nm);
        } else gfx_textf(3, SCR_H - 26, C_DIM, "%s galaxy, ~100 kly across", morph_name(A.tgal == cur_gal ? cur_morph : gal_morph(A.tgal)));
        if (A.autopilot) gfx_text(SCR_W - 3 - FONT_W * 9, SCR_H - 26, "AUTOPILOT", C_WARN);
    } else if (under >= 0) {
        double dist;
        if (under_kind == U_PLANET) {
            double w[3];
            planet_world(under, w);
            double dx = w[0] - A.cam.px, dy = w[1] - A.cam.py, dz = w[2] - A.cam.pz;
            dist = sqrt(dx * dx + dy * dy + dz * dz);
            gfx_textf(3, SCR_H - 38, C_TEXT, "%s", lsys.p[under].name);
            gfx_textf(3 + FONT_W * 19, SCR_H - 38, C_DIM, "%s", planet_type_name(&lsys.p[under]));
        } else if (ustar) {
            double dx = us.x - A.cam.px, dy = us.y - A.cam.py, dz = us.z - A.cam.pz;
            dist = sqrt(dx * dx + dy * dy + dz * dz);
            gfx_textf(3, SCR_H - 38, C_TEXT, "%s", us.name);
            gfx_textf(3 + FONT_W * 19, SCR_H - 38, C_DIM, "%s", us.spec);
        } else if (under_kind == U_DSO) {
            float dx = under_d.x - (float)A.cam.px, dy = under_d.y - (float)A.cam.py, dz = under_d.z - (float)A.cam.pz;
            dist = sqrt(dx * dx + dy * dy + dz * dz);
            dso_name(&under_d, nm, sizeof nm);
            gfx_textf(3, SCR_H - 38, C_TEXT, "%s", nm);
        } else {
            double rp[3];
            gal_rel(under, rp);
            dist = sqrt(rp[0] * rp[0] + rp[1] * rp[1] + rp[2] * rp[2]);
            gfx_textf(3, SCR_H - 38, C_TEXT, "%s galaxy", gal_name(under));
        }
        fmt_dist_ly(buf, sizeof buf, dist);
        gfx_textf(SCR_W - 3 - FONT_W * (int)strlen(buf), SCR_H - 38, C_DIM, "%s", buf);
        gfx_text(3, SCR_H - 26, under_kind == U_PLANET ? "ENTER: fly to planet   TAB: next" : ustar ? "ENTER: fly to star   TAB: nearest" : "ENTER: fly there", C_DIM);
    } else {
        gfx_text(3, SCR_H - 38, "Nothing in sight", C_DIM);
        gfx_text(3, SCR_H - 26, "TAB: target nearest star", C_DIM);
    }
    fmt_speed(buf, sizeof buf, A.cam.speed);
    int x = 3 + gfx_textf(3, SCR_H - 13, C_TEXT, "Speed %s", buf);
    if (A.has_target && eta(nm, sizeof nm)) gfx_textf(x + 8, SCR_H - 13, C_DIM, "ETA %s", nm);
    if (S.fps) gfx_textf(SCR_W - 3 - FONT_W * 8, SCR_H - 13, C_DIM, "%4.1f fps", A.fps);
    else gfx_text(SCR_W - 3 - FONT_W * 6, SCR_H - 13, "H help", C_DIM);
}

static const char *const HELP[] = {
    "FREE FLIGHT",
    "Arrows    turn          Q/E  roll",
    "W / S     faster / slower (hold)",
    "A / D     strafe left / right",
    "+ / _     x10 / /10 (shift)",
    "Space     stop",
    "TAB       nearest stars; in a system,",
    "          its star and planets",
    "- / =     slower / faster time",
    "ENTER     fly to target; at a planet:",
    "          close-up (it is followed:",
    "          turn to orbit, W/S in/out)",
    "X / Bksp  clear target",
    "ESC       game menu",
    "B         bookmark   N  name star",
    "J         journal    G  galaxy map",
    "F5 screenshot  F10 settings",
    NULL
};

void space_frame(void) {
    PROF_START();
    update(A.dt);
    PROF_MARK(PF_MOVE);
    if (A.view != V_SPACE) return;
    cache_update();
    lsys_update();
    far_update(nfar < 0);
    dso_update();
    PROF_MARK(PF_GEN);
    gfx_full();                                    /* the sky at full resolution */
    build_milky_way();
    build_nebulae();
    haze_blur(&mw_haze, 2);
    PROF_MARK(PF_MWBUILD);
    haze_blit(&mw_haze, S.glow * 0.01f);           /* also clears the screen, chasing the DMA */
    PROF_MARK(PF_GLOW);
    plat_wait();                                   /* the whole framebuffer is ours now */
    PROF_MARK(PF_WAIT);
    draw_milky_way();
    draw_stars();
    draw_deep_sky();
    draw_local();
    PROF_MARK(PF_STARS);
    gfx_uimode();                                  /* the HUD in UI space */
    draw_hud();
    if (A.help) hud_help(HELP);
    PROF_MARK(PF_HUD);
}

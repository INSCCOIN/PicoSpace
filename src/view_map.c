/* Top-down galaxy map: pan a cursor anywhere and jump there. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"
#include "rng.h"

#define MAP_HZ 320
#define ZMIN (320.0f / 1.6e9f)            /* out across many superclusters */
#define ZSC  (300.0f / 40.0e6f)           /* below this, superclusters show */
#define ZGAL (300.0f / 130000.0f)           /* below this the home galaxy stops brightening */
#define ZMAX (320.0f / 1500.0f)

void map_enter(void) {
    A.mx = A.cam.px;
    A.mz = A.cam.pz;
}

/* map view: an offset from the cursor point to screen pixels from the centre */
static float mc, ms, tc, ts;
static int16_t *gx, *gy;                   /* galaxies on screen (in the arena, after the haze) */
#define NCAND 256                          /* name candidates, nearest the cursor */
#define NLAB  64
static int hover = -1;                     /* the galaxy under the cursor */
static inline void mproj(float dx, float dy, float dz, float *u, float *v) {
    float x = dx * mc - dz * ms, z = dx * ms + dz * mc;
    *u = x; *v = z * tc - dy * ts;
}
static int hsc;                            /* a supercluster under the cursor */
static int hsx, hsy, hsz, hsu, hsv;        /* its cell and screen spot */
static double hsd;                         /* its distance from you */
#define NSCL 12
static int16_t scl[NSCL][5];               /* supercluster labels near the cursor: x y z u v */
static int nscl;
static double sbase[3];                    /* the cursor in the universe frame, set each frame */
static int bcx, bcy, bcz;                  /* the cell nearest the cursor */
static float sfb[3];                        /* the cursor's offset from that cell's centre */
static float scu(int x, int y, int z, float *u, float *v) {   /* a supercluster on screen; returns its radius */
    float j[3];                            /* float from a nearby cell: no software doubles */
    sc_jitter(x, y, z, j);
    mproj((x - bcx) * (float)SC_CELL + j[0] - sfb[0], (y - bcy) * (float)SC_CELL + j[1] - sfb[1],
          (z - bcz) * (float)SC_CELL + j[2] - sfb[2], u, v);
    *u = CX + *u * A.mzoom; *v = CY + *v * A.mzoom;
    return 9.0e6f * A.mzoom;
}
static void sc_color(int x, int y, int z, float *r, float *g, float *b) {
    uint32_t h = sc_seed_of(x, y, z);
    float t = (h & 255) / 255.0f, k = 0.5f + ((h >> 8) & 255) / 255.0f;   /* hue and richness */
    *r = (120 + 80 * t) * k; *g = (110 + 30 * t) * k; *b = (200 - 90 * t) * k;
}
static void scname_done(const char *s) {
    name_sc(hsx, hsy, hsz, s);
    toast(s[0] ? "Named the %s supercluster" : "Supercluster name cleared", s);
}
static int name_gi;
static void gname_done(const char *s) {
    name_galaxy(name_gi, s);
    toast(s[0] ? "Named the %s galaxy" : "Galaxy name cleared", s);
}

/* the galaxy whose disc covers a map point, -1 for none */
static int map_gal_at(double x, double z) {
    for (int i = 0; i < ngal; i++) {
        double dx = gal_x(i) - gal_x(cur_gal) - x, dz = gal_z(i) - gal_z(cur_gal) - z;
        if (dx * dx + dz * dz < 60000.0 * 60000.0) return i;
    }
    return -1;
}

/* move the map by a screen offset in UI pixels */
static void map_pan(float du, float dv) {
    float pu = du / A.mzoom, pv = dv / (A.mzoom * (tc > 0.2f ? tc : 0.2f));
    A.mx += pu * mc + pv * ms;
    A.mz += -pu * ms + pv * mc;
}
static uint32_t click_t;
static int click_x, click_y, dragged;

void map_key(int k) {
    if (k == K_CLICK) {                        /* click: centre there; double-click: go there */
        int x, y;
        plat_mouse(&x, &y);
        uint32_t now = plat_ms();
        if (now - click_t < 400 && abs(x - click_x) < 6 && abs(y - click_y) < 6) { click_t = 0; k = K_ENTER; }
        else {
            click_t = now; click_x = x; click_y = y; dragged = 0;
            return;                            /* the centring waits for the release (it may be a drag) */
        }
    }
    switch (k) {
    case '=': case 'z': A.mzoom *= 1.4f; break;
    case '-': case 'x': A.mzoom /= 1.4f; break;
    case '+': A.mzoom *= 5; break;       /* shift: big steps */
    case '_': A.mzoom /= 5; break;
    case 'r': A.myaw = 0; A.mtilt = 0; break;
    case 'c': A.mx = A.cam.px; A.mz = A.cam.pz; break;
    case 'n':                            /* name what is under the cursor */
        if (hsc) ui_input("Name this supercluster", "", scname_done);
        else { name_gi = hover >= 0 ? hover : cur_gal; ui_input("Name this galaxy", "", gname_done); }
        break;
    case K_ENTER: {
        if (hsc) {
            if (hsx == sc_x && hsy == sc_y && hsz == sc_z) { A.mx = A.cam.px; A.mz = A.cam.pz; A.mzoom = ZSC * 2; break; }
            sc_jump(hsx, hsy, hsz);
            A.mx = A.cam.px; A.mz = A.cam.pz; A.mzoom = ZSC * 2;
            break;
        }
        if (A.mzoom < ZSC && A.mx * A.mx + A.mz * A.mz > 15e6 * 15e6) { toast("Point at a supercluster to go there"); break; }
        if (hover >= 0 && hover != cur_gal && A.mzoom < ZGAL * 0.5f) {
            /* into the galaxy under the cursor, at the usual spot in its disc, facing its core */
            A.cam.px = gal_x(hover) - gal_x(cur_gal) + 26000.0;
            A.cam.py = gal_y(hover) - gal_y(cur_gal) + 20.0;
            A.cam.pz = gal_z(hover) - gal_z(cur_gal) + 300.0;
            A.cam.fw[0] = -1; A.cam.fw[1] = 0; A.cam.fw[2] = 0;
            A.cam.up[0] = 0;  A.cam.up[1] = 1; A.cam.up[2] = 0;
            A.cam.rt[0] = 0;  A.cam.rt[1] = 0; A.cam.rt[2] = 1;
            A.cam.speed = 0;
            A.has_target = 0; A.autopilot = 0;
            app_set_view(V_SPACE);
            break;
        }
        A.cam.px = A.mx; A.cam.pz = A.mz; A.cam.py = 20;
        int g = map_gal_at(A.mx, A.mz);     /* in another galaxy: free flight switches to it */
        if (g >= 0) A.cam.py = gal_y(g) - gal_y(cur_gal) + 20;
        A.cam.speed = 0;
        A.has_target = 0; A.autopilot = 0;
        app_set_view(V_SPACE);
        break;
    }
    case K_ESC: case 'g': app_set_view(V_SPACE); break;
    default: break;
    }
    if (A.mzoom < ZMIN) A.mzoom = ZMIN;
    if (A.mzoom > ZMAX) A.mzoom = ZMAX;
}

static const char *const HELP[] = {
    "GALAXY MAP",
    "Arrows    move the cursor",
    "Z / X     zoom in / out (hold; also = / -)",
    "+ / _     zoom x5 (shift)",
    "Q / E     rotate the map (yaw)",
    "W / S     tilt the map (see it edge-on)",
    "R         reset rotation and tilt",
    "C         centre on your position",
    "ENTER     jump to the cursor",
    "N         name the galaxy / supercluster",
    "ENTER     on a supercluster: go there",
    "ESC / G   back to free flight",
    NULL
};

void map_frame(void) {
    if (plat_held('z') || plat_held('=')) A.mzoom *= powf(2.5f, A.dt);   /* hold to keep zooming */
    if (plat_held('x') || plat_held('-')) A.mzoom /= powf(2.5f, A.dt);
    if (A.mzoom < ZMIN) A.mzoom = ZMIN;
    if (A.mzoom > ZMAX) A.mzoom = ZMAX;
    {   /* mouse: wheel zooms, left-drag pans, right-drag turns and tilts */
        int x, y, dx, dy, b = plat_mouse(&x, &y);
        plat_mouse_delta(&dx, &dy);
        int w = plat_wheel();
        if (w) A.mzoom *= powf(1.25f, (float)w);
        static int was_down;
        if (b & 1) {
            if (dx || dy) { map_pan(-(float)dx / ui_s, -(float)dy / ui_s); if (abs(x - click_x) + abs(y - click_y) > 5) dragged = 1; }
        } else if (was_down && !dragged && click_t) {
            /* a plain click: bring that point to the centre */
            mc = cosf(A.myaw); ms = sinf(A.myaw); tc = cosf(A.mtilt); ts = sinf(A.mtilt);
            map_pan((float)click_x / ui_s - CX, (float)click_y / ui_s - CY);
        }
        was_down = b & 1;
        if (b & 2) {
            A.myaw += dx * 0.006f;
            A.mtilt -= dy * 0.006f;
        }
    }
    if (plat_held('q')) A.myaw -= 1.2f * A.dt;
    if (plat_held('e')) A.myaw += 1.2f * A.dt;
    if (plat_held('w')) A.mtilt += 1.0f * A.dt;
    if (plat_held('s')) A.mtilt -= 1.0f * A.dt;
    if (A.mtilt < 0) A.mtilt = 0;
    if (A.mtilt > 1.45f) A.mtilt = 1.45f;
    mc = cosf(A.myaw); ms = sinf(A.myaw); tc = cosf(A.mtilt); ts = sinf(A.mtilt);
    float pan = 140.0f * A.dt / A.mzoom, pu = 0, pv = 0;   /* arrows move along the screen */
    pu = pan * (dpad(K_RIGHT) - dpad(K_LEFT));
    pv = pan * (dpad(K_DOWN) - dpad(K_UP));
    A.mx += pu * mc + pv * ms;
    A.mz += -pu * ms + pv * mc;

    haze_t hz;
    int mhw = (MAP_HZ * SCR_W + SCR_H / 2) / SCR_H;  /* haze cells across; MAP_HZ down */
    haze_init(&hz, arena, mhw, MAP_HZ);
    gx = (int16_t *)(arena + MAP_HZ * 4 * MAP_HZ * 6);
    gy = gx + NGAL_MAX;
    int16_t *lx = gy + NGAL_MAX, *ly = lx + NLAB, *lw = ly + NLAB;
    uint16_t *ord = (uint16_t *)(lw + NLAB);
    _Static_assert(MAP_HZ * 4 * MAP_HZ * 6 + NGAL_MAX * 4 + NLAB * 6 + NCAND * 2 <= ARENA_BYTES, "map does not fit the arena");
    float zk = A.mzoom * (float)MAP_HZ / SCR_H;
    float w = 1.2f * powf((A.mzoom > ZGAL ? A.mzoom : ZGAL) / ZGAL, 0.9f);
    float qx = (float)A.mx, qz = (float)A.mz;
    for (int i = 0; i < NBG; i++) {
        float u, v;
        mproj(bg_pts[i].x * 2.0f - qx, bg_pts[i].y * 2.0f, bg_pts[i].z * 2.0f - qz, &u, &v);
        float hx = u * zk + mhw / 2, hy = v * zk + MAP_HZ / 2;
        if (hx < -1 || hy < -1 || hx > mhw + 1 || hy > MAP_HZ + 1) continue;
        uint16_t c = bg_pts[i].col;
        haze_add1(&hz, (int)hx, (int)hy, (int)(((c >> 8) & 0xF8) * w), (int)(((c >> 3) & 0xFC) * w),
                  (int)(((c << 3) & 0xF8) * w));
    }
    /* where every galaxy falls on screen; the big ones glow in the haze */
    float hk = (float)MAP_HZ / SCR_H;
    float gpr = 50000.0f * A.mzoom;                  /* a disc's radius in pixels */
    hover = -1;
    float hd = 1e9f;
    float b0 = (float)((gal_x(cur_gal) + A.mx) / GAL_UNIT), b1 = (float)(gal_y(cur_gal) / GAL_UNIT),
          b2 = (float)((gal_z(cur_gal) + A.mz) / GAL_UNIT), gu = (float)GAL_UNIT;   /* float: no software doubles */
    for (int i = 0; i < ngal; i++) {
        float u, v;
        mproj((gals[i].x - b0) * gu, (gals[i].y - b1) * gu, (gals[i].z - b2) * gu, &u, &v);
        float fx = CX + u * A.mzoom, fy = CY + v * A.mzoom;
        gx[i] = (int16_t)(fx < -9999 ? -9999 : fx > 9999 ? 9999 : fx);
        gy[i] = (int16_t)(fy < -9999 ? -9999 : fy > 9999 ? 9999 : fy);
        float ex = fx - CX, ey = fy - CY, e = ex * ex + ey * ey, pick = gpr > 9 ? gpr : 9;
        if (e < pick * pick && e < hd && A.mzoom >= ZSC * 0.5f) { hd = e; hover = i; }
        if (i == cur_gal || gpr * hk < 1.2f) continue;
        float hx = fx * hk, hy = fy * hk, rad = gpr * hk;
        if (hx < -rad - 2 || hy < -rad - 2 || hx > mhw + rad + 2 || hy > MAP_HZ + rad + 2) continue;
        uint8_t cr, cg, cb;
        gal_color(i, &cr, &cg, &cb);
        int gm = gal_morph(i);
        if (gm == GM_ELLIPTICAL) {
            haze_splat(&hz, hx, hy, rad * 0.7f > 80 ? 80 : rad * 0.7f, cr * 1.1f, cg * 1.1f, cb * 1.1f);
            haze_splat(&hz, hx, hy, rad * 0.25f, 320, 270, 200);
        } else if (gm == GM_IRREGULAR) {
            rng_t q = { gal_seed(i) * 77ull + 1 };
            for (int k = 0; k < 4; k++)
                haze_splat(&hz, hx + rng_normal(&q) * rad * 0.35f, hy + rng_normal(&q) * rad * 0.25f, rad * 0.3f > 40 ? 40 : rad * 0.3f, cr, cg, cb);
        } else if (gm == GM_RING) {
            for (int k = 0; k < 10; k++) {
                float a = k * 0.6283f, u, v;
                mproj(cosf(a), 0, sinf(a), &u, &v);
                haze_splat(&hz, hx + u * rad * 0.65f, hy + v * rad * 0.65f, rad * 0.18f > 30 ? 30 : rad * 0.18f, cr * 0.8f, cg * 0.8f, cb * 0.8f);
            }
            haze_splat(&hz, hx, hy, rad * 0.15f, 300, 260, 200);
        } else {
            haze_splat(&hz, hx, hy, rad > 80 ? 80 : rad, cr * 0.9f, cg * 0.9f, cb * 0.9f);
            haze_splat(&hz, hx, hy, rad * (gm == GM_LENTICULAR ? 0.45f : 0.3f), 300, 260, 200);
        }
    }
    {
        double c0[3];
        sc_center(sc_x, sc_y, sc_z, c0);
        sbase[0] = c0[0] + gal_x(cur_gal) + A.mx; sbase[1] = c0[1] + gal_y(cur_gal); sbase[2] = c0[2] + gal_z(cur_gal) + A.mz;
        bcx = (int)floor(sbase[0] / SC_CELL + 0.5); bcy = (int)floor(sbase[1] / SC_CELL + 0.5); bcz = (int)floor(sbase[2] / SC_CELL + 0.5);
        sfb[0] = (float)(sbase[0] - bcx * SC_CELL); sfb[1] = (float)(sbase[1] - bcy * SC_CELL); sfb[2] = (float)(sbase[2] - bcz * SC_CELL);
    }
    hsc = 0; nscl = 0;
    if (A.mzoom < ZSC) {                 /* the superclusters around the cursor */
        double c0[3];
        sc_center(sc_x, sc_y, sc_z, c0);
        double ux = c0[0] + gal_x(cur_gal) + A.mx, uz = c0[2] + gal_z(cur_gal) + A.mz, uy = c0[1] + gal_y(cur_gal);
        int cx = (int)floor(ux / SC_CELL + 0.5), cy = (int)floor(uy / SC_CELL + 0.5), cz = (int)floor(uz / SC_CELL + 0.5);
        /* out to the screen's corners, so the whole window is filled */
        int rr = (int)(sqrtf((float)(CX * CX + CY * CY)) / A.mzoom / SC_CELL) + 2, ry;
        if (rr > 80) rr = 80;
        ry = rr > 8 ? 1 : rr > 2 ? 2 : rr;
        float best = 1e9f;
        for (int x = cx - rr; x <= cx + rr; x++)
            for (int y = cy - ry; y <= cy + ry; y++)
                for (int z = cz - rr; z <= cz + rr; z++) {
                    if (!sc_exists(x, y, z)) continue;
                    float u, v, rad = scu(x, y, z, &u, &v), r, g, b;
                    if (u < -rad - 8 || v < -rad - 8 || u > SCR_W + rad + 8 || v > SCR_H + rad + 8) continue;
                    float fd = ((x - cx) * (x - cx) + 6 * (y - cy) * (y - cy) + (z - cz) * (z - cz)) / ((rr + 0.5f) * (rr + 0.5f));
                    if (fd >= 1) continue;                          /* a soft round edge, not a box */
                    sc_color(x, y, z, &r, &g, &b);
                    fd = (1 - fd) / 0.12f;                          /* fade only at the rim, off screen */
                    if (fd > 1) fd = 1;
                    r *= fd; g *= fd; b *= fd;
                    float hr = rad * hk;
                    if (hr < 1.0f) hr = 1.0f;
                    if (hr < 2.5f) {                                /* far out: one soft dot */
                        haze_splat(&hz, u * hk, v * hk, hr * 0.8f, r * 1.7f, g * 1.7f, b * 1.7f);
                    } else {   /* each supercluster drawn in its own shape */
                        rng_t q = { sc_seed_of(x, y, z) * 2654435761ull + 5 };
                        int sm = sc_morph(x, y, z);
                        float sz = 0.6f + rng_f(&q) * 0.8f, ang = rng_f(&q) * 6.2831853f;
                        float ax = cosf(ang), ay = sinf(ang);
                        int nk = sm == SM_FILAMENT ? 7 + (int)(rng_f(&q) * 4) : sm == SM_WALL ? 9 : sm == SM_KNOTS ? 4 : 5;
                        float bend = rng_range(&q, -0.5f, 0.5f);
                        for (int c = 0; c < nk; c++) {
                            float t = (c - (nk - 1) * 0.5f) / (nk > 1 ? nk - 1 : 1), ox, oy, cr, br = 0.45f + rng_f(&q) * 0.5f;
                            if (sm == SM_FILAMENT) {          /* a long thin bending thread */
                                float L = 1.3f * sz;
                                ox = ax * t * L - ay * bend * (1 - 4 * t * t) * 0.3f;
                                oy = ay * t * L + ax * bend * (1 - 4 * t * t) * 0.3f;
                                ox += rng_normal(&q) * 0.04f; oy += rng_normal(&q) * 0.04f;
                                cr = hr * sz * 0.18f;
                            } else if (sm == SM_WALL) {       /* a broad flat sheet seen at an angle */
                                float s2 = rng_range(&q, -1, 1), t2 = rng_range(&q, -1, 1);
                                ox = (ax * s2 * 0.9f - ay * t2 * 0.25f) * sz; oy = (ay * s2 * 0.9f + ax * t2 * 0.25f) * sz;
                                cr = hr * sz * 0.3f;
                            } else if (sm == SM_KNOTS) {      /* a few bright tight groups */
                                ox = rng_normal(&q) * 0.45f * sz; oy = rng_normal(&q) * 0.45f * sz;
                                cr = hr * sz * 0.16f; br *= 1.5f;
                            } else {                          /* a round cloud */
                                ox = rng_normal(&q) * 0.25f * sz; oy = rng_normal(&q) * 0.25f * sz;
                                cr = hr * sz * 0.45f;
                            }
                            ox *= hr; oy *= hr;
                            if (cr < 0.8f) cr = 0.8f;
                            haze_splat(&hz, u * hk + ox, v * hk + oy, cr > 60 ? 60 : cr, r * br, g * br, b * br);
                        }
                        haze_splat(&hz, u * hk, v * hk, hr * 0.15f * sz + 0.5f, r * 0.8f, g * 0.8f, b * 0.8f);
                    }
                    float ld = (u - CX) * (u - CX) + (v - CY) * (v - CY);
                    if (u > 0 && u < SCR_W - 40 && v > 18 && v < SCR_H - 54 && ld < 130 * 130) {
                        int slot = nscl < NSCL ? nscl++ : -1;
                        if (slot < 0) {                     /* full: replace the farthest if this is nearer */
                            float far = ld;
                            for (int j = 0; j < NSCL; j++) {
                                float dj = (scl[j][3] - CX) * (scl[j][3] - CX) + (scl[j][4] - CY) * (scl[j][4] - CY);
                                if (dj > far) { far = dj; slot = j; }
                            }
                        }
                        if (slot >= 0) {
                        int16_t *L = scl[slot];
                        L[0] = (int16_t)x; L[1] = (int16_t)y; L[2] = (int16_t)z; L[3] = (int16_t)u; L[4] = (int16_t)v;
                        }
                    }
                    float ex = u - CX, ey = v - CY, e = ex * ex + ey * ey, pick = rad > 10 ? rad * 0.7f : 10;
                    if (e < pick * pick && e < best && (A.mzoom < ZSC * 0.5f || x != sc_x || y != sc_y || z != sc_z)) {
                        best = e; hsc = 1; hsx = x; hsy = y; hsz = z; hsu = (int)u; hsv = (int)v;
                    }
                }
        if (hsc) {
            double c[3];
            sc_center(hsx, hsy, hsz, c);
            double dx = c[0] - c0[0] - gal_x(cur_gal) - A.cam.px, dy = c[1] - c0[1] - gal_y(cur_gal) - A.cam.py,
                   dz = c[2] - c0[2] - gal_z(cur_gal) - A.cam.pz;
            hsd = sqrt(dx * dx + dy * dy + dz * dz);
            hover = -1;
        }
    }
    if (A.mzoom < ZGAL) {                /* our own galaxy, when its points thin out */
        float u, v;
        mproj((float)-A.mx, 0, (float)-A.mz, &u, &v);
        haze_add(&hz, (CX + u * A.mzoom) * hk, (CY + v * A.mzoom) * hk, 600, 560, 500);
    }
    haze_blur(&hz, 1);
    haze_blit(&hz, 1.0f);              /* clears the screen, chasing the DMA of the last frame */
    plat_wait();                       /* the whole framebuffer is free from here on */

    /* scale */
    double span = 100.0 / A.mzoom;
    double nice = pow(10, floor(log10(span)));
    if (span / nice >= 5) nice *= 5; else if (span / nice >= 2) nice *= 2;
    char buf[32];
    int far_view = A.mzoom < ZGAL * 0.5f;

#define NRING 64
    int rl_x[NRING], rl_y[NRING], nring = 0;
    float rl_d[NRING];
    if (far_view) {
        /* range rings around the galaxy you are in, in its plane, out past every corner of the screen */
        const uint16_t RING = rgb565(70, 92, 135);
        float cu, cv;
        mproj((float)(-A.mx), 0, (float)(-A.mz), &cu, &cv);
        float ccx = cu * A.mzoom, ccy = cv * A.mzoom;           /* the rings' centre, from the screen's */
        float reach = (sqrtf(ccx * ccx + ccy * ccy) + sqrtf((float)(CX * CX + CY * CY))) / A.mzoom;
        float tcs = tc > 0.15f ? tc : 0.15f;                    /* tilted rings look squashed: go further */
        double step = nice;
        int kmax = (int)(reach / tcs / step) + 1;
        while (kmax > NRING) { step *= 2; kmax = (int)(reach / tcs / step) + 1; }
        for (int k = 1; k <= kmax; k++) {
            float rr = (float)(step * k);
            float rpx = rr * A.mzoom;
            int nd = (int)(rpx * 1.5f);                         /* dots spaced a few pixels apart */
            if (nd < 60) nd = 60;
            if (nd > 1500) nd = 1500;
            for (int j = 0; j < nd; j++) {
                float an = j * (6.2831853f / nd), u, v;
                mproj((float)(-A.mx) + rr * cosf(an), 0, (float)(-A.mz) + rr * sinf(an), &u, &v);
                int px = CX + (int)(u * A.mzoom), py = CY + (int)(v * A.mzoom);
                if (px >= 0 && py >= 0 && px < SCR_W && py < SCR_H) gfx_pset(px, py, RING);
            }
            float u, v;
            mproj((float)(-A.mx) + rr * 0.7071f, 0, (float)(-A.mz) - rr * 0.7071f, &u, &v);
            rl_x[nring] = CX + (int)(u * A.mzoom) + 3; rl_y[nring] = CY + (int)(v * A.mzoom) - 6;
            rl_d[nring++] = rr;
        }
        /* small galaxies: a soft dot with a bright core; when tilted, a line down to the plane */
        for (int i = 0; i < ngal && A.mzoom >= ZSC * 0.25f; i++) {
            if (gx[i] < -4 || gx[i] > SCR_W + 4 || gy[i] < -4 || gy[i] > SCR_H + 4) continue;
            if (gpr * hk >= 1.2f && i != cur_gal) continue;
            uint8_t r, g, b;
            gal_color(i, &r, &g, &b);
            float f = ngal > 100 ? 0.3f : 0.45f;         /* dimmer when there are many */
            gfx_glow((float)gx[i], (float)gy[i], 1.8f + gpr * 0.6f, (int)(r * f), (int)(g * f), (int)(b * f));
            gfx_add((int)gx[i], (int)gy[i], 90, 85, 70);
        }
    }

    /* you are here, with the direction you face */
    float u, v, fu, fv;
    mproj((float)(A.cam.px - A.mx), (float)A.cam.py, (float)(A.cam.pz - A.mz), &u, &v);
    int yx = CX + (int)(u * A.mzoom), yy = CY + (int)(v * A.mzoom);
    gfx_circle(yx, yy, 4, C_WARN);
    mproj(A.cam.fw[0], A.cam.fw[1], A.cam.fw[2], &fu, &fv);
    float fl = sqrtf(fu * fu + fv * fv);
    if (fl > 0.1f) gfx_line(yx, yy, yx + (int)(fu / fl * 10), yy + (int)(fv / fl * 10), C_WARN);

    /* names: nearest the cursor first, only where they fit */
    if (far_view) {
        int n = 0, nl = 0;
        for (int i = 0; i < ngal; i++) {
            if (gx[i] < 0 || gx[i] > SCR_W || gy[i] < 18 || gy[i] > SCR_H - 54) continue;
            int32_t d = (gx[i] - CX) * (gx[i] - CX) + (gy[i] - CY) * (gy[i] - CY);
            if (n == NCAND) {                  /* full: keep only nearer ones */
                int o = ord[n - 1];
                if ((gx[o] - CX) * (gx[o] - CX) + (gy[o] - CY) * (gy[o] - CY) <= d) continue;
                n--;
            }
            int j = n++;
            while (j > 0) {
                int o = ord[j - 1];
                int32_t od = (gx[o] - CX) * (gx[o] - CX) + (gy[o] - CY) * (gy[o] - CY);
                if (od <= d) break;
                ord[j] = ord[j - 1]; j--;
            }
            ord[j] = (uint16_t)i;
        }
        /* keep the cursor and you clear */
        lx[nl] = CX - 14; ly[nl] = CY - 14; lw[nl++] = 28;
        lx[nl] = yx - 6; ly[nl] = yy - 6; lw[nl++] = 12;
        if (hover >= 0) {                      /* the hovered name, drawn later beside its bracket */
            int hs = 11 + (int)(gpr > 40 ? 40 : gpr);
            lx[nl] = (int16_t)(gx[hover] + hs + 3); ly[nl] = (int16_t)(gy[hover] - hs);
            lw[nl++] = (int16_t)(FONT_W * (int)strlen(gal_name(hover)) + 4);
        }
        for (int k = 0; k < nring; k++) {      /* ring distances, where they fit */
            fmt_dist_ly(buf, sizeof buf, rl_d[k]);
            int x = rl_x[k], y = rl_y[k], w = FONT_W * (int)strlen(buf), clash = 0;
            if (x < 0 || x + w > SCR_W || y < 40 || y > SCR_H - 54) continue;
            for (int j = 0; j < nl && !clash; j++)
                clash = x < lx[j] + lw[j] + 4 && lx[j] < x + w + 4 && y < ly[j] + FONT_H && ly[j] < y + FONT_H;
            if (clash || nl >= NLAB) continue;
            lx[nl] = (int16_t)x; ly[nl] = (int16_t)y; lw[nl++] = (int16_t)w;
            gfx_text(x, y, buf, rgb565(55, 70, 100));
        }
        if (A.mzoom < ZSC * 0.5f) n = 0;      /* galaxies are one speck from here */
        int maxl = S.gnames ? nl + (ngal > 100 ? 14 : 20) : 0;
        if (maxl > NLAB) maxl = NLAB;   /* names can be turned off (F10) */
        for (int k = 0; k < n && nl < maxl; k++) {
            int i = ord[k];
            if (i == hover) continue;
            int w = FONT_W * (int)strlen(gal_name(i));
            int x = (int)gx[i] + 5, y = (int)gy[i] - FONT_H / 2;
            if (x + w > SCR_W - 2) x = (int)gx[i] - 5 - w;
            int clash = 0;
            for (int j = 0; j < nl && !clash; j++)
                clash = x < lx[j] + lw[j] + 4 && lx[j] < x + w + 4 && y < ly[j] + FONT_H && ly[j] < y + FONT_H;
            if (clash) continue;
            lx[nl] = (int16_t)x; ly[nl] = (int16_t)y; lw[nl++] = (int16_t)w;
            gfx_text(x, y, gal_name(i), i == cur_gal ? C_WARN : rgb565(120, 135, 165));
        }
    }

    /* cursor, and a bracket on the galaxy under it */
    gfx_line(CX - 10, CY, CX - 4, CY, C_ACCENT); gfx_line(CX + 4, CY, CX + 10, CY, C_ACCENT);
    gfx_line(CX, CY - 10, CX, CY - 4, C_ACCENT); gfx_line(CX, CY + 4, CX, CY + 10, C_ACCENT);
    if (hover >= 0 && far_view && hover != cur_gal && ts > 0.12f) {
        /* how far above or below your galaxy's plane it is: a dotted drop to its foot */
        float u, v;
        mproj((float)(gal_x(hover) - gal_x(cur_gal) - A.mx), 0, (float)(gal_z(hover) - gal_z(cur_gal) - A.mz), &u, &v);
        int fx = CX + (int)(u * A.mzoom), fy = CY + (int)(v * A.mzoom), x0 = (int)gx[hover], y0 = (int)gy[hover];
        int n = abs(fy - y0) > abs(fx - x0) ? abs(fy - y0) : abs(fx - x0);
        for (int k = 0; k <= n; k += 3) gfx_pset(x0 + (fx - x0) * k / (n ? n : 1), y0 + (fy - y0) * k / (n ? n : 1), C_DIM);
        gfx_line(fx - 3, fy, fx + 3, fy, C_DIM);
    }
    if (hover >= 0 && far_view) {
        int x = (int)gx[hover], y = (int)gy[hover], s = 11 + (int)(gpr > 40 ? 40 : gpr), l = 4;
        uint16_t c = C_ACCENT;
        gfx_line(x - s, y - s, x - s + l, y - s, c); gfx_line(x - s, y - s, x - s, y - s + l, c);
        gfx_line(x + s, y - s, x + s - l, y - s, c); gfx_line(x + s, y - s, x + s, y - s + l, c);
        gfx_line(x - s, y + s, x - s + l, y + s, c); gfx_line(x - s, y + s, x - s, y + s - l, c);
        gfx_line(x + s, y + s, x + s - l, y + s, c); gfx_line(x + s, y + s, x + s, y + s - l, c);
        int w = FONT_W * (int)strlen(gal_name(hover));
        gfx_fill(x + s + 3, y - s - 1, w + 4, FONT_H + 1, C_BLACK);
        gfx_text(x + s + 5, y - s, gal_name(hover), c);
    }

    if (A.mzoom < ZSC && S.gnames) {          /* the superclusters you have named */
        int16_t xyz[16 * 3];
        int m = named_scs(xyz, 16);
        for (int k = 0; k < m; k++) {
            if (hsc && xyz[k * 3] == hsx && xyz[k * 3 + 1] == hsy && xyz[k * 3 + 2] == hsz) continue;
            float u, v;
            scu(xyz[k * 3], xyz[k * 3 + 1], xyz[k * 3 + 2], &u, &v);
            if (u < 0 || u > SCR_W - 20 || v < 18 || v > SCR_H - 54) continue;
            gfx_text((int)u + 5, (int)v - FONT_H / 2, sc_name(xyz[k * 3], xyz[k * 3 + 1], xyz[k * 3 + 2]), rgb565(150, 130, 190));
        }
        int16_t bx[NSCL + 2], by[NSCL + 2], bw[NSCL + 2];
        int nb = 0;
        bx[nb] = CX - 14; by[nb] = CY - 14; bw[nb++] = 28;           /* keep the cursor clear */
        for (int k = 0; k < nscl; k++) {
            int16_t *L = scl[k];
            if (hsc && L[0] == hsx && L[1] == hsy && L[2] == hsz) continue;
            const char *nm = sc_name(L[0], L[1], L[2]);
            int w = FONT_W * (int)strlen(nm), x = L[3] + 5, y = L[4] - FONT_H / 2, clash = 0;
            for (int j = 0; j < nb && !clash; j++)
                clash = x < bx[j] + bw[j] + 4 && bx[j] < x + w + 4 && y < by[j] + FONT_H && by[j] < y + FONT_H;
            if (clash || x + w > SCR_W) continue;
            bx[nb] = (int16_t)x; by[nb] = (int16_t)y; bw[nb++] = (int16_t)w;
            gfx_text(x, y, nm, rgb565(110, 100, 140));
        }
    }
    if (hsc) {
        int x = hsu, y = hsv, s = 12 + (int)(9.0e6f * A.mzoom * 0.6f), l = 4;
        if (s > 60) s = 60;
        uint16_t c = C_ACCENT;
        gfx_line(x - s, y - s, x - s + l, y - s, c); gfx_line(x - s, y - s, x - s, y - s + l, c);
        gfx_line(x + s, y - s, x + s - l, y - s, c); gfx_line(x + s, y - s, x + s, y - s + l, c);
        gfx_line(x - s, y + s, x - s + l, y + s, c); gfx_line(x - s, y + s, x - s, y + s - l, c);
        gfx_line(x + s, y + s, x + s - l, y + s, c); gfx_line(x + s, y + s, x + s, y + s - l, c);
    }

    /* scale bar */
    int bar = (int)(nice * A.mzoom);
    gfx_line(SCR_W - 8 - bar, 34, SCR_W - 8, 34, C_DIM);
    gfx_line(SCR_W - 8 - bar, 31, SCR_W - 8 - bar, 37, C_DIM);
    gfx_line(SCR_W - 8, 31, SCR_W - 8, 37, C_DIM);
    fmt_dist_ly(buf, sizeof buf, nice);
    gfx_text(SCR_W - 8 - FONT_W * (int)strlen(buf), 20, buf, C_DIM);

    gfx_shade(0, 0, SCR_W, 15);
    if (A.mzoom < ZSC) gfx_textf(3, 2, C_ACCENT, "%s supercluster", sc_name(sc_x, sc_y, sc_z));
    else gfx_textf(3, 2, C_ACCENT, "%s galaxy (%s)", gal_name(cur_gal), morph_name(cur_morph));
    gfx_textf(SCR_W - 3 - FONT_W * (ngal >= 1000 ? 16 : 14), 2, C_DIM, "galaxy %3d/%d", cur_gal + 1, ngal);

    /* what is under the cursor */
    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    gfx_line(0, SCR_H - 41, SCR_W - 1, SCR_H - 41, rgb565(30, 45, 70));
    int other = hover >= 0 && hover != cur_gal && far_view;
    double dx, dy, dz;
    if (hsc) {
        int here = hsx == sc_x && hsy == sc_y && hsz == sc_z;
        gfx_textf(3, SCR_H - 38, C_ACCENT, "%s supercluster", sc_name(hsx, hsy, hsz));
        gfx_textf(SCR_W - 3 - FONT_W * 14, SCR_H - 38, C_DIM, "%5d %5d %5d", hsx, hsy, hsz);
        fmt_dist_ly(buf, sizeof buf, hsd);
        gfx_textf(3, SCR_H - 26, C_TEXT, here ? "You are here (%s from its core)" : "%s from you", buf);
        gfx_textf(3, SCR_H - 13, C_DIM, "%s supercluster", sc_morph_name(sc_morph(hsx, hsy, hsz)));
        gfx_text(SCR_W - 3 - FONT_W * 25, SCR_H - 13, here ? "ENTER zoom in   N name" : "ENTER go   N name", C_ACCENT);
    } else if (other) {
        dx = gal_x(hover) - gal_x(cur_gal) - A.cam.px; dy = gal_y(hover) - gal_y(cur_gal) - A.cam.py;
        dz = gal_z(hover) - gal_z(cur_gal) - A.cam.pz;
        gfx_textf(3, SCR_H - 38, C_ACCENT, "%s galaxy", gal_name(hover));
        gfx_textf(SCR_W - 3 - FONT_W * 12, SCR_H - 38, C_DIM, "seed %u", (unsigned)(gal_seed(hover) % 100000));
        fmt_dist_ly(buf, sizeof buf, sqrt(dx * dx + dy * dy + dz * dz));
        gfx_textf(3, SCR_H - 26, C_TEXT, "%s from you", buf);
        gfx_textf(3, SCR_H - 13, C_DIM, "%s galaxy", morph_name(gal_morph(hover)));
        gfx_text(SCR_W - 3 - FONT_W * 25, SCR_H - 13, "ENTER fly in   H help", C_ACCENT);
    } else {
        dx = A.mx - A.cam.px; dz = A.mz - A.cam.pz; dy = A.cam.py - 20;
        gfx_textf(3, SCR_H - 38, C_TEXT, "%s", galaxy_region(A.mx, 0, A.mz));
        fmt_dist_ly(buf, sizeof buf, sqrt(A.mx * A.mx + A.mz * A.mz));
        gfx_textf(3, SCR_H - 26, C_DIM, "From core %s", buf);
        fmt_dist_ly(buf, sizeof buf, sqrt(dx * dx + dz * dz + dy * dy));
        gfx_textf(CX + 4, SCR_H - 26, C_DIM, "From you %s", buf);
        float dens = (float)galaxy_density(A.mx, 0, A.mz);
        if (dens > 1e-5f) gfx_textf(3, SCR_H - 13, C_DIM, "%.4f stars/ly3", dens);
        else gfx_text(3, SCR_H - 13, "Empty space", C_DIM);
        gfx_text(SCR_W - 3 - FONT_W * 20, SCR_H - 13, "ENTER jump   H help", C_DIM);
    }
    if (A.help) hud_help(HELP);
}

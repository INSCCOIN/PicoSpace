/* Top-down galaxy map: pan a cursor anywhere and jump there. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"

#define MAP_HZ 160
#define ZMIN (300.0f / 24000000.0f)      /* out to the neighbouring galaxies */
#define ZGAL (300.0f / 130000.0f)           /* below this the home galaxy stops brightening */
#define ZMAX (320.0f / 1500.0f)

void map_enter(void) {
    A.mx = A.cam.px;
    A.mz = A.cam.pz;
}

/* map view: an offset from the cursor point to screen pixels from the centre */
static float mc, ms, tc, ts;
static inline void mproj(float dx, float dy, float dz, float *u, float *v) {
    float x = dx * mc - dz * ms, z = dx * ms + dz * mc;
    *u = x; *v = z * tc - dy * ts;
}

/* the galaxy whose disc covers a map point, -1 for none */
static int map_gal_at(double x, double z) {
    for (int i = 0; i < ngal; i++) {
        double dx = gals[i].x - gals[cur_gal].x - x, dz = gals[i].z - gals[cur_gal].z - z;
        if (dx * dx + dz * dz < 60000.0 * 60000.0) return i;
    }
    return -1;
}

void map_key(int k) {
    switch (k) {
    case '=': case 'z': A.mzoom *= 1.4f; break;
    case '-': case 'x': A.mzoom /= 1.4f; break;
    case '+': A.mzoom *= 5; break;       /* shift: big steps */
    case '_': A.mzoom /= 5; break;
    case 'r': A.myaw = 0; A.mtilt = 0; break;
    case 'c': A.mx = A.cam.px; A.mz = A.cam.pz; break;
    case 'n': case 'p':                  /* the other galaxies of this universe */
        universe_jump((cur_gal + (k == 'n' ? 1 : ngal - 1)) % ngal);
        A.mx = A.cam.px; A.mz = A.cam.pz;
        break;
    case K_ENTER: {
        A.cam.px = A.mx; A.cam.pz = A.mz; A.cam.py = 20;
        int g = map_gal_at(A.mx, A.mz);     /* in another galaxy: free flight switches to it */
        if (g >= 0) A.cam.py = gals[g].y - gals[cur_gal].y + 20;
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
    "N / P     jump to next / previous galaxy",
    "ESC / G   back to free flight",
    NULL
};

void map_frame(void) {
    if (plat_held('z') || plat_held('=')) A.mzoom *= powf(2.5f, A.dt);   /* hold to keep zooming */
    if (plat_held('x') || plat_held('-')) A.mzoom /= powf(2.5f, A.dt);
    if (A.mzoom < ZMIN) A.mzoom = ZMIN;
    if (A.mzoom > ZMAX) A.mzoom = ZMAX;
    if (plat_held('q')) A.myaw -= 1.2f * A.dt;
    if (plat_held('e')) A.myaw += 1.2f * A.dt;
    if (plat_held('w')) A.mtilt += 1.0f * A.dt;
    if (plat_held('s')) A.mtilt -= 1.0f * A.dt;
    if (A.mtilt < 0) A.mtilt = 0;
    if (A.mtilt > 1.45f) A.mtilt = 1.45f;
    mc = cosf(A.myaw); ms = sinf(A.myaw); tc = cosf(A.mtilt); ts = sinf(A.mtilt);
    float pan = 140.0f * A.dt / A.mzoom, pu = 0, pv = 0;   /* arrows move along the screen */
    if (plat_held(K_LEFT))  pu -= pan;
    if (plat_held(K_RIGHT)) pu += pan;
    if (plat_held(K_UP))    pv -= pan;
    if (plat_held(K_DOWN))  pv += pan;
    A.mx += pu * mc + pv * ms;
    A.mz += -pu * ms + pv * mc;

    haze_t hz;
    haze_init(&hz, arena, MAP_HZ, MAP_HZ);
    float zk = A.mzoom * (float)MAP_HZ / SCR_W;
    float w = 1.2f * powf((A.mzoom > ZGAL ? A.mzoom : ZGAL) / ZGAL, 0.9f);
    float qx = (float)A.mx, qz = (float)A.mz;
    for (int i = 0; i < NBG; i++) {
        float u, v;
        mproj(bg_pts[i].x * 2.0f - qx, bg_pts[i].y * 2.0f, bg_pts[i].z * 2.0f - qz, &u, &v);
        float hx = u * zk + MAP_HZ / 2, hy = v * zk + MAP_HZ / 2;
        if (hx < -1 || hy < -1 || hx > MAP_HZ + 1 || hy > MAP_HZ + 1) continue;
        uint16_t c = bg_pts[i].col;
        haze_add1(&hz, (int)hx, (int)hy, (int)(((c >> 8) & 0xF8) * w), (int)(((c >> 3) & 0xFC) * w),
                  (int)(((c << 3) & 0xF8) * w));
    }
    /* the other galaxies, as glows, once zoomed out far enough */
    float hk = (float)MAP_HZ / SCR_W;
    for (int i = 0; i < ngal; i++) {
        if (i == cur_gal) continue;
        float u, v;
        mproj((float)(gals[i].x - gals[cur_gal].x - A.mx), (float)(gals[i].y - gals[cur_gal].y),
              (float)(gals[i].z - gals[cur_gal].z - A.mz), &u, &v);
        float hx = u * A.mzoom * hk + MAP_HZ / 2, hy = v * A.mzoom * hk + MAP_HZ / 2;
        float rad = 50000.0f * A.mzoom * hk;
        if (hx < -rad - 2 || hy < -rad - 2 || hx > MAP_HZ + rad + 2 || hy > MAP_HZ + rad + 2) continue;
        if (rad < 1.2f) haze_add(&hz, hx, hy, gals[i].r * 2.5f, gals[i].g * 2.5f, gals[i].b * 2.5f);
        else {
            haze_splat(&hz, hx, hy, rad > 80 ? 80 : rad, gals[i].r * 0.9f, gals[i].g * 0.9f, gals[i].b * 0.9f);
            haze_splat(&hz, hx, hy, rad * 0.3f, 300, 260, 200);
        }
    }
    if (A.mzoom < ZGAL) {                /* our own galaxy, when its points thin out */
        float u, v;
        mproj((float)-A.mx, 0, (float)-A.mz, &u, &v);
        float hx = u * A.mzoom * hk + MAP_HZ / 2, hy = v * A.mzoom * hk + MAP_HZ / 2;
        haze_add(&hz, hx, hy, 600, 560, 500);
    }
    haze_blur(&hz, 1);
    haze_blit(&hz, 1.0f);              /* clears the screen, chasing the DMA of the last frame */
    plat_wait();                       /* the whole framebuffer is free from here on */

    /* you are here, with the direction you face */
    float u, v, fu, fv;
    mproj((float)(A.cam.px - A.mx), (float)A.cam.py, (float)(A.cam.pz - A.mz), &u, &v);
    int yx = 160 + (int)(u * A.mzoom), yy = 160 + (int)(v * A.mzoom);
    gfx_circle(yx, yy, 4, C_WARN);
    mproj(A.cam.fw[0], A.cam.fw[1], A.cam.fw[2], &fu, &fv);
    float fl = sqrtf(fu * fu + fv * fv);
    if (fl > 0.1f) gfx_line(yx, yy, yx + (int)(fu / fl * 10), yy + (int)(fv / fl * 10), C_WARN);
    /* cursor */
    gfx_line(150, 160, 156, 160, C_ACCENT); gfx_line(164, 160, 170, 160, C_ACCENT);
    gfx_line(160, 150, 160, 156, C_ACCENT); gfx_line(160, 164, 160, 170, C_ACCENT);

    /* scale bar */
    double span = 100.0 / A.mzoom;
    double nice = pow(10, floor(log10(span)));
    if (span / nice >= 5) nice *= 5; else if (span / nice >= 2) nice *= 2;
    int bar = (int)(nice * A.mzoom);
    char buf[32];
    gfx_line(SCR_W - 8 - bar, 34, SCR_W - 8, 34, C_DIM);
    fmt_dist_ly(buf, sizeof buf, nice);
    gfx_text(SCR_W - 8 - FONT_W * (int)strlen(buf), 20, buf, C_DIM);

    gfx_shade(0, 0, SCR_W, 15);
    gfx_textf(3, 2, C_ACCENT, "%s galaxy", galaxy_name());
    gfx_textf(SCR_W - 3 - FONT_W * 14, 2, C_DIM, "galaxy %3d/%d", cur_gal + 1, ngal);

    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    int cg = map_gal_at(A.mx, A.mz);
    if (cg >= 0 && cg != cur_gal) gfx_textf(3, SCR_H - 38, C_ACCENT, "%s galaxy", gals[cg].name);
    else gfx_textf(3, SCR_H - 38, C_TEXT, "%s", galaxy_region(A.mx, 0, A.mz));
    double dc = sqrt(A.mx * A.mx + A.mz * A.mz);
    double dx = A.mx - A.cam.px, dz = A.mz - A.cam.pz, dy = A.cam.py - 20, dy2 = dy * dy;
    fmt_dist_ly(buf, sizeof buf, dc);
    gfx_textf(3, SCR_H - 26, C_DIM, "From core %s", buf);
    fmt_dist_ly(buf, sizeof buf, sqrt(dx * dx + dz * dz + dy2));
    gfx_textf(164, SCR_H - 26, C_DIM, "From you %s", buf);
    gfx_textf(3, SCR_H - 13, C_DIM, "%.4f stars/ly3", galaxy_density(A.mx, 0, A.mz));
    gfx_text(SCR_W - 3 - FONT_W * 20, SCR_H - 13, "ENTER jump   H help", C_DIM);
    if (A.mzoom < ZGAL * 0.5f) {         /* names of the galaxies in view, where they fit */
        int lx[NGAL_MAX], ly[NGAL_MAX], nl = 0;
        for (int i = 0; i < ngal; i++) {
            float gu, gv;
            mproj((float)(gals[i].x - gals[cur_gal].x - A.mx), (float)(gals[i].y - gals[cur_gal].y),
                  (float)(gals[i].z - gals[cur_gal].z - A.mz), &gu, &gv);
            int x = 160 + (int)(gu * A.mzoom), y = 160 + (int)(gv * A.mzoom);
            if (x < 0 || x > SCR_W - 30 || y < 18 || y > SCR_H - 54) continue;
            int w = FONT_W * (int)strlen(gals[i].name), clash = 0;
            for (int j = 0; j < nl && !clash; j++)
                clash = x + 5 < lx[j] + 72 && lx[j] < x + 5 + w && abs(y - ly[j]) < FONT_H;
            if (clash) continue;
            lx[nl] = x + 5; ly[nl++] = y;
            gfx_text(x + 5, y + 4, gals[i].name, i == cur_gal ? C_WARN : C_DIM);
        }
    }
    if (A.help) hud_help(HELP);
}

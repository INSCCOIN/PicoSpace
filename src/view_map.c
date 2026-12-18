/* Top-down galaxy map: pan a cursor anywhere and jump there. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"

#define MAP_HZ 160
#define ZMIN (300.0f / 130000.0f)
#define ZMAX (320.0f / 1500.0f)

void map_enter(void) {
    A.mx = A.cam.px;
    A.mz = A.cam.pz;
}

void map_key(int k) {
    switch (k) {
    case '=': case '+': case 'z': A.mzoom *= 1.4f; break;
    case '-': case '_': case 'x': A.mzoom /= 1.4f; break;
    case 'c': A.mx = A.cam.px; A.mz = A.cam.pz; break;
    case 'n': case 'p':                  /* the other galaxies of this universe */
        universe_jump((cur_gal + (k == 'n' ? 1 : NGAL - 1)) % NGAL);
        A.mx = A.cam.px; A.mz = A.cam.pz;
        break;
    case K_ENTER:
        A.cam.px = A.mx; A.cam.pz = A.mz; A.cam.py = 20;
        A.cam.speed = 0;
        A.has_target = 0; A.autopilot = 0;
        app_set_view(V_SPACE);
        break;
    case K_ESC: case 'g': app_set_view(V_SPACE); break;
    default: break;
    }
    if (A.mzoom < ZMIN) A.mzoom = ZMIN;
    if (A.mzoom > ZMAX) A.mzoom = ZMAX;
}

static const char *const HELP[] = {
    "GALAXY MAP",
    "Arrows    move the cursor",
    "Z / X     zoom in / out  (also + / -)",
    "C         centre on your position",
    "ENTER     jump to the cursor",
    "N / P     jump to next / previous galaxy",
    "ESC / G   back to free flight",
    NULL
};

void map_frame(void) {
    float pan = 140.0f * A.dt / A.mzoom;
    if (plat_held(K_LEFT))  A.mx -= pan;
    if (plat_held(K_RIGHT)) A.mx += pan;
    if (plat_held(K_UP))    A.mz -= pan;
    if (plat_held(K_DOWN))  A.mz += pan;

    haze_t hz;
    haze_init(&hz, arena, MAP_HZ, MAP_HZ);
    float zk = A.mzoom * (float)MAP_HZ / SCR_W;
    float w = 1.2f * powf(A.mzoom / ZMIN, 0.9f);
    float qx = (float)A.mx, qz = (float)A.mz;
    for (int i = 0; i < NBG; i++) {
        float hx = (bg_pts[i].x * 2.0f - qx) * zk + MAP_HZ / 2;
        float hy = (bg_pts[i].z * 2.0f - qz) * zk + MAP_HZ / 2;
        if (hx < -1 || hy < -1 || hx > MAP_HZ + 1 || hy > MAP_HZ + 1) continue;
        uint16_t c = bg_pts[i].col;
        haze_add1(&hz, (int)hx, (int)hy, (int)(((c >> 8) & 0xF8) * w), (int)(((c >> 3) & 0xFC) * w),
                  (int)(((c << 3) & 0xF8) * w));
    }
    haze_blur(&hz, 1);
    haze_blit(&hz, 1.0f);              /* clears the screen, chasing the DMA of the last frame */
    plat_wait();                       /* the whole framebuffer is free from here on */

    /* you are here, with the direction you face */
    int yx = 160 + (int)((A.cam.px - A.mx) * A.mzoom), yy = 160 + (int)((A.cam.pz - A.mz) * A.mzoom);
    gfx_circle(yx, yy, 4, C_WARN);
    float fl = sqrtf(A.cam.fw[0] * A.cam.fw[0] + A.cam.fw[2] * A.cam.fw[2]);
    if (fl > 0.1f) gfx_line(yx, yy, yx + (int)(A.cam.fw[0] / fl * 10), yy + (int)(A.cam.fw[2] / fl * 10), C_WARN);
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
    gfx_textf(SCR_W - 3 - FONT_W * 12, 2, C_DIM, "galaxy %2d/%d", cur_gal + 1, NGAL);

    gfx_shade(0, SCR_H - 40, SCR_W, 40);
    gfx_textf(3, SCR_H - 38, C_TEXT, "%s", galaxy_region(A.mx, 0, A.mz));
    double dc = sqrt(A.mx * A.mx + A.mz * A.mz);
    double dx = A.mx - A.cam.px, dz = A.mz - A.cam.pz, dy = A.cam.py - 20, dy2 = dy * dy;
    fmt_dist_ly(buf, sizeof buf, dc);
    gfx_textf(3, SCR_H - 26, C_DIM, "From core %s", buf);
    fmt_dist_ly(buf, sizeof buf, sqrt(dx * dx + dz * dz + dy2));
    gfx_textf(164, SCR_H - 26, C_DIM, "From you %s", buf);
    gfx_textf(3, SCR_H - 13, C_DIM, "%.4f stars/ly3", galaxy_density(A.mx, 0, A.mz));
    gfx_text(SCR_W - 3 - FONT_W * 20, SCR_H - 13, "ENTER jump   H help", C_DIM);
    if (A.help) hud_help(HELP);
}

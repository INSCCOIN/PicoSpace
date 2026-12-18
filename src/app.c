#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"

app_t A;
uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));

static uint32_t last_ms;

void app_init(uint32_t seed) {
    memset(&A, 0, sizeof A);
    galaxy_init(seed);
    /* start in the disc, about half way out, looking toward the core */
    A.cam.px = 26000.0; A.cam.py = 20.0; A.cam.pz = 300.0;
    A.cam.fw[0] = -1; A.cam.fw[1] = 0; A.cam.fw[2] = 0;
    A.cam.up[0] = 0;  A.cam.up[1] = 1; A.cam.up[2] = 0;
    A.cam.rt[0] = 0;  A.cam.rt[1] = 0; A.cam.rt[2] = 1;
    A.warp = 4;
    A.mzoom = 300.0f / 110000.0f;
    last_ms = plat_ms();
    app_set_view(V_SPACE);
}

void app_set_view(int v) {
    A.view = v;
    A.help = 0;
    switch (v) {
    case V_SPACE: space_enter(); break;
    case V_BODY: body_enter(); break;
    case V_MAP: map_enter(); break;
    default: break;
    }
}

void app_frame(void) {
    uint32_t now = plat_ms();
    float dt = (now - last_ms) / 1000.0f;
    last_ms = now;
    if (dt > 0.25f) dt = 0.25f;
    if (dt <= 0) dt = 0.001f;
    A.dt = dt;
    A.fps = A.fps * 0.9f + 0.1f / dt;

    uint32_t t0 = plat_us();
    int k;
    while ((k = plat_key()) >= 0) {
        if (k == K_F1 || k == 'h') { A.help = !A.help; continue; }
        if (k == 'p') { A.perf = !A.perf; continue; }
        if (A.help && k == K_ESC) { A.help = 0; continue; }
        switch (A.view) {
        case V_SPACE: space_key(k); break;
        case V_SYSTEM: system_key(k); break;
        case V_BODY: body_key(k); break;
        case V_MAP: map_key(k); break;
        }
    }
    /* free flight and the map prepare their frame while the last one is still
     * being sent, and wait themselves; the other views draw straight away */
    if (A.view != V_SPACE && A.view != V_MAP) plat_wait();
    switch (A.view) {
    case V_SPACE: space_frame(); break;
    case V_SYSTEM: system_frame(); break;
    case V_BODY: body_frame(); break;
    case V_MAP: map_frame(); break;
    }
    if (A.perf) {
        static float cpu_ms;
        cpu_ms = cpu_ms * 0.9f + 0.1f * (plat_us() - t0) / 1000.0f;
        plat_wait();
        gfx_fill(SCR_W - 112, 16, 112, 26, C_BLACK);
        gfx_textf(SCR_W - 109, 17, C_WARN, "frame %5.1f ms", 1000.0f / (A.fps > 0.1f ? A.fps : 0.1f));
        gfx_textf(SCR_W - 109, 29, C_WARN, "work  %5.1f ms", cpu_ms);
    }
    plat_present(fb);
}

void hud_help(const char *const *lines) {
    int n = 0, w = 0;
    while (lines[n]) { int l = (int)strlen(lines[n]); if (l > w) w = l; n++; }
    int bw = w * FONT_W + 16, bh = n * FONT_H + 14;
    int x = (SCR_W - bw) / 2, y = (SCR_H - bh) / 2;
    gfx_shade(x, y, bw, bh);
    gfx_shade(x, y, bw, bh);
    gfx_line(x, y, x + bw - 1, y, C_ACCENT);
    gfx_line(x, y + bh - 1, x + bw - 1, y + bh - 1, C_ACCENT);
    for (int i = 0; i < n; i++)
        gfx_text(x + 8, y + 7 + i * FONT_H, lines[i], i == 0 ? C_ACCENT : C_TEXT);
}

void fmt_dist_ly(char *buf, int len, double ly) {
    if (ly < 0.002) snprintf(buf, len, "%.1f AU", ly * 63241.1);
    else if (ly < 10) snprintf(buf, len, "%.3f ly", ly);
    else if (ly < 10000) snprintf(buf, len, "%.1f ly", ly);
    else snprintf(buf, len, "%.1f kly", ly / 1000.0);
}

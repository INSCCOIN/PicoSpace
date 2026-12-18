#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"
#include "prof.h"

uint32_t prof_acc[PF__N];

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
    uint32_t tk = plat_us();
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
    prof_acc[PF_KEYS] += plat_us() - tk;
    /* free flight and the map prepare their frame while the last one is still
     * being sent, and wait themselves; the other views draw straight away */
    if (A.view != V_SPACE && A.view != V_MAP) plat_wait();
    uint32_t tv = plat_us();
    switch (A.view) {
    case V_SPACE: space_frame(); break;
    case V_SYSTEM: system_frame(); break;
    case V_BODY: body_frame(); break;
    case V_MAP: map_frame(); break;
    }
    if (A.view != V_SPACE) prof_acc[PF_VIEW] += plat_us() - tv;
    if (A.perf) {
        /* averaged stage times; "wait" is idle time while the panel receives a frame */
        static const char *const NAME[PF__N] = { "keys", "move", "stargen", "mw build", "glow", "glow wait",
                                                 "wait", "stars", "hud", "view", "kbd i2c" };
        static float ms[PF__N], frame_ms;
        plat_wait();
        frame_ms = frame_ms * 0.9f + 0.1f * (1000.0f / (A.fps > 0.1f ? A.fps : 0.1f));
        for (int i = 0; i < PF__N; i++) {
            float v = prof_acc[i] / 1000.0f;
            if (i == PF_GLOW) v -= prof_acc[PF_CHASE] / 1000.0f;   /* glow time without its waiting */
            ms[i] = ms[i] * 0.9f + 0.1f * v;
        }
        int h = 14 + 12 * (PF__N + 1);
        gfx_fill(SCR_W - 118, 16, 118, h, C_BLACK);
        gfx_textf(SCR_W - 115, 18, C_WARN, "frame   %6.1f ms", frame_ms);
        for (int i = 0; i < PF__N; i++)
            gfx_textf(SCR_W - 115, 30 + 12 * i, i == PF_WAIT || i == PF_CHASE || i == PF_KBD ? C_DIM : C_TEXT,
                      "%-9s%5.1f", NAME[i], ms[i]);
        gfx_textf(SCR_W - 115, 30 + 12 * PF__N, C_DIM, "%d MHz", (int)plat_mhz());
    }
    (void)t0;
    for (int i = 0; i < PF__N; i++) prof_acc[i] = 0;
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

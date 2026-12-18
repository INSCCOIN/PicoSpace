#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <stdlib.h>
#include "gfx.h"
#include "font6x12.h"

uint16_t fb[SCR_W * SCR_H];

void gfx_clear(uint16_t c) {
    if (c == 0) { memset(fb, 0, sizeof fb); return; }
    for (int i = 0; i < SCR_W * SCR_H; i++) fb[i] = c;
}

void gfx_pset(int x, int y, uint16_t c) {
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) fb[y * SCR_W + x] = c;
}

void gfx_add(int x, int y, int r, int g, int b) {
    if ((unsigned)x >= SCR_W || (unsigned)y >= SCR_H) return;
    uint16_t *p = &fb[y * SCR_W + x];
    int pr = (*p >> 8) & 0xF8, pg = (*p >> 3) & 0xFC, pb = (*p << 3) & 0xF8;
    pr += r; pg += g; pb += b;
    if (pr > 255) pr = 255;
    if (pg > 255) pg = 255;
    if (pb > 255) pb = 255;
    *p = rgb565(pr, pg, pb);
}

void gfx_fill(int x, int y, int w, int h, uint16_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) fb[(y + j) * SCR_W + x + i] = c;
}

void gfx_shade(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            uint16_t *p = &fb[(y + j) * SCR_W + x + i];
            *p = (uint16_t)((*p >> 2) & 0x39E7);   /* quarter brightness */
        }
}

void gfx_line(int x0, int y0, int x1, int y1, uint16_t c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, n = 0;
    for (;;) {
        gfx_pset(x0, y0, c);
        if ((x0 == x1 && y0 == y1) || ++n > 2000) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_line_add(int x0, int y0, int x1, int y1, int r, int g, int b) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, n = 0;
    for (;;) {
        gfx_add(x0, y0, r, g, b);
        if ((x0 == x1 && y0 == y1) || ++n > 2000) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_circle(int cx, int cy, int rad, uint16_t c) {
    int x = rad, y = 0, err = 1 - rad;
    while (x >= y) {
        gfx_pset(cx + x, cy + y, c); gfx_pset(cx - x, cy + y, c);
        gfx_pset(cx + x, cy - y, c); gfx_pset(cx - x, cy - y, c);
        gfx_pset(cx + y, cy + x, c); gfx_pset(cx - y, cy + x, c);
        gfx_pset(cx + y, cy - x, c); gfx_pset(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1; else { x--; err += 2 * (y - x) + 1; }
    }
}

void gfx_disc(int cx, int cy, int rad, uint16_t c) {
    for (int y = -rad; y <= rad; y++) {
        int w = (int)sqrtf((float)(rad * rad - y * y));
        gfx_fill(cx - w, cy + y, 2 * w + 1, 1, c);
    }
}

void gfx_glow(float cx, float cy, float rad, int r, int g, int b) {
    if (rad < 0.6f) { gfx_add((int)cx, (int)cy, r, g, b); return; }
    int R = (int)(rad * 2.5f) + 1;
    if (R > 160) R = 160;
    int x0 = (int)cx, y0 = (int)cy;
    float k = 1.0f / (rad * rad);
    for (int y = -R; y <= R; y++) {
        int py = y0 + y;
        if ((unsigned)py >= SCR_H) continue;
        for (int x = -R; x <= R; x++) {
            int px = x0 + x;
            if ((unsigned)px >= SCR_W) continue;
            float d2 = (float)(x * x + y * y) * k;
            float f = 1.0f / (1.0f + d2 * d2 * 0.6f);   /* bright core, soft wings */
            if (f < 0.02f) continue;
            gfx_add(px, py, (int)(r * f), (int)(g * f), (int)(b * f));
        }
    }
}

int gfx_text(int x, int y, const char *s, uint16_t c) {
    int x0 = x;
    for (; *s; s++, x += FONT_W) {
        int ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t *g = font6x12[ch - 32];
        for (int r = 0; r < FONT_H; r++) {
            uint8_t bits = g[r];
            if (!bits) continue;
            for (int i = 0; i < 6; i++)
                if (bits & (0x80 >> i)) gfx_pset(x + i, y + r, c);
        }
    }
    return x - x0;
}

int gfx_textf(int x, int y, uint16_t c, const char *fmt, ...) {
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return gfx_text(x, y, buf, c);
}

/* ---------------- haze ---------------- */
static uint8_t tone_lut[1024];
static int tone_ready;

void haze_init(haze_t *hz, void *mem, int w, int h) {
    hz->buf = (uint16_t *)mem;
    hz->w = w; hz->h = h;
    memset(mem, 0, (size_t)w * h * 3 * sizeof(uint16_t));
    if (!tone_ready) {
        for (int i = 0; i < 1024; i++) tone_lut[i] = (uint8_t)(255.0f * (1.0f - expf(-i / 200.0f)));
        tone_ready = 1;
    }
}

static inline void hz_put(haze_t *hz, int x, int y, float w, float r, float g, float b) {
    if ((unsigned)x >= (unsigned)hz->w || (unsigned)y >= (unsigned)hz->h) return;
    uint16_t *p = &hz->buf[(y * hz->w + x) * 3];
    int v;
    v = p[0] + (int)(r * w); p[0] = (uint16_t)(v > 65535 ? 65535 : v);
    v = p[1] + (int)(g * w); p[1] = (uint16_t)(v > 65535 ? 65535 : v);
    v = p[2] + (int)(b * w); p[2] = (uint16_t)(v > 65535 ? 65535 : v);
}

void haze_add(haze_t *hz, float x, float y, float r, float g, float b) {
    x -= 0.5f; y -= 0.5f;
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy;
    hz_put(hz, ix,     iy,     (1 - fx) * (1 - fy), r, g, b);
    hz_put(hz, ix + 1, iy,     fx * (1 - fy),       r, g, b);
    hz_put(hz, ix,     iy + 1, (1 - fx) * fy,       r, g, b);
    hz_put(hz, ix + 1, iy + 1, fx * fy,             r, g, b);
}

/* 3x3 box blur, run `passes` times: turns single points into soft glow. */
void haze_blur(haze_t *hz, int passes) {
    int W = hz->w, H = hz->h;
    uint16_t tmp[200 * 3];
    for (int p = 0; p < passes; p++) {
        for (int y = 0; y < H; y++) {
            uint16_t *row = &hz->buf[y * W * 3];
            memcpy(tmp, row, (size_t)W * 3 * 2);
            for (int x = 0; x < W; x++)
                for (int k = 0; k < 3; k++) {
                    int a = x > 0 ? tmp[(x - 1) * 3 + k] : 0, b = x < W - 1 ? tmp[(x + 1) * 3 + k] : 0;
                    row[x * 3 + k] = (uint16_t)((a + 2 * tmp[x * 3 + k] + b) >> 2);
                }
        }
        for (int x = 0; x < W; x++) {
            for (int y = 0; y < H; y++)
                for (int k = 0; k < 3; k++) tmp[y * 3 + k] = hz->buf[(y * W + x) * 3 + k];
            for (int y = 0; y < H; y++)
                for (int k = 0; k < 3; k++) {
                    int a = y > 0 ? tmp[(y - 1) * 3 + k] : 0, b = y < H - 1 ? tmp[(y + 1) * 3 + k] : 0;
                    hz->buf[(y * W + x) * 3 + k] = (uint16_t)((a + 2 * tmp[y * 3 + k] + b) >> 2);
                }
        }
    }
}

/* Bilinear upscale onto the framebuffer, additive, with soft tone-mapping. */
void haze_blit(haze_t *hz, float gain) {
    static uint8_t xi0[SCR_W], xi1[SCR_W], xw[SCR_W];
    static int built_w;
    int W = hz->w, H = hz->h;
    if (built_w != W) {
        for (int x = 0; x < SCR_W; x++) {
            int fx = ((x * 2 + 1) * W * 128) / SCR_W - 128;
            if (fx < 0) fx = 0;
            xi0[x] = (uint8_t)(fx >> 8); xw[x] = (uint8_t)(fx & 255);
            xi1[x] = (uint8_t)((fx >> 8) + 1 < W ? (fx >> 8) + 1 : W - 1);
        }
        built_w = W;
    }
    uint32_t g16 = (uint32_t)(gain * 256.0f);
    for (int y = 0; y < SCR_H; y++) {
        int fy = ((y * 2 + 1) * H * 128) / SCR_H - 128;
        if (fy < 0) fy = 0;
        int y0 = fy >> 8;
        uint32_t wy = (uint32_t)(fy & 255);
        int y1 = y0 + 1 < H ? y0 + 1 : H - 1;
        const uint16_t *r0 = &hz->buf[y0 * W * 3], *r1 = &hz->buf[y1 * W * 3];
        uint16_t *out = &fb[y * SCR_W];
        for (int x = 0; x < SCR_W; x++) {
            const uint16_t *a0 = &r0[xi0[x] * 3], *a1 = &r0[xi1[x] * 3], *b0 = &r1[xi0[x] * 3], *b1 = &r1[xi1[x] * 3];
            uint32_t wx = xw[x];
            int c[3];
            for (int k = 0; k < 3; k++) {
                uint32_t a = (a0[k] * (256 - wx) + a1[k] * wx) >> 8;
                uint32_t b = (b0[k] * (256 - wx) + b1[k] * wx) >> 8;
                uint32_t v = ((a * (256 - wy) + b * wy) >> 8) * g16 >> 8;
                c[k] = tone_lut[v > 1023 ? 1023 : v];
            }
            if (!(c[0] | c[1] | c[2])) continue;
            uint16_t p = out[x];
            int pr = ((p >> 8) & 0xF8) + c[0], pg = ((p >> 3) & 0xFC) + c[1], pb = ((p << 3) & 0xF8) + c[2];
            out[x] = rgb565(pr > 255 ? 255 : pr, pg > 255 ? 255 : pg, pb > 255 ? 255 : pb);
        }
    }
}

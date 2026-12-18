/* RGB565 framebuffer drawing, in full-resolution or UI space (see platform.h). */
#pragma once
#include <stdint.h>
#include "platform.h"

extern uint16_t *fb;
extern int ui_force;               /* UI scale setting, 0 auto */
void gfx_resize(int w, int h);             /* the window changed size */
static inline void gfx_full(void) { gfx_ui = 0; }   /* draw at full resolution */
static inline void gfx_uimode(void) { gfx_ui = 1; } /* draw in UI space */

static inline uint16_t rgb565(int r, int g, int b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xFF) >> 3));
}

#define C_BLACK  0x0000
#define C_WHITE  0xFFFF
#define C_TEXT   rgb565(220, 230, 255)
#define C_DIM    rgb565(120, 135, 165)
#define C_ACCENT rgb565(90, 200, 255)
#define C_WARN   rgb565(255, 190, 70)
#define C_GOOD   rgb565(110, 230, 140)

void gfx_clear(uint16_t c);
void gfx_pset(int x, int y, uint16_t c);
void gfx_add(int x, int y, int r, int g, int b);          /* additive, saturating */
void gfx_fill(int x, int y, int w, int h, uint16_t c);
void gfx_shade(int x, int y, int w, int h);               /* darken behind panels */
void gfx_line(int x0, int y0, int x1, int y1, uint16_t c);
void gfx_line_add(int x0, int y0, int x1, int y1, int r, int g, int b);
void gfx_circle(int cx, int cy, int rad, uint16_t c);
void gfx_disc(int cx, int cy, int rad, uint16_t c);
void gfx_glow(float cx, float cy, float rad, int r, int g, int b);  /* soft additive blob */
int  gfx_text(int x, int y, const char *s, uint16_t c);   /* returns width in px */
int  gfx_textf(int x, int y, uint16_t c, const char *fmt, ...);
#define FONT_W (gfx_ui ? 6 : 6 * ui_s)   /* text is always drawn at the UI scale */
#define FONT_H (gfx_ui ? 12 : 12 * ui_s)

/* Low-resolution light accumulator, smoothed up to full screen: used for the
 * Milky Way glow and the galaxy map. */
typedef struct { uint16_t *buf; int w, h; } haze_t;
void haze_init(haze_t *hz, void *mem, int w, int h);
void haze_add(haze_t *hz, float x, float y, float r, float g, float b);  /* x,y in haze cells */
/* add to the nearest cell */
static inline void haze_add1(haze_t *hz, int x, int y, int r, int g, int b) {
    if ((unsigned)x >= (unsigned)hz->w || (unsigned)y >= (unsigned)hz->h) return;
    uint16_t *p = &hz->buf[(y * hz->w + x) * 3];
    int v;
    v = p[0] + r; p[0] = (uint16_t)(v > 65535 ? 65535 : v);
    v = p[1] + g; p[1] = (uint16_t)(v > 65535 ? 65535 : v);
    v = p[2] + b; p[2] = (uint16_t)(v > 65535 ? 65535 : v);
}
void haze_splat(haze_t *hz, float x, float y, float rad, float r, float g, float b);  /* soft disc, in cells */
void haze_blur(haze_t *hz, int passes);
void haze_blit(haze_t *hz, float gain);   /* overwrites the framebuffer */

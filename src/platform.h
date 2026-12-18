/* What PicoSpace needs from the host program (platform/desktop: Windows or Linux, SDL2). */
#pragma once
#include <stdint.h>

/* Per-frame hot loops: on the PicoCalc they run from RAM, not flash. */
#ifdef PICOSPACE_DEVICE
#define HOT __attribute__((section(".time_critical.picospace"), noinline))
#else
#define HOT
#endif

/* The window can be any size. Drawing is in one of two spaces:
 *  - full resolution (gfx_ui = 0): stars, glow, globes;
 *  - UI space (gfx_ui = 1, the default): panels, text and maps, laid out as on
 *    the PicoCalc and scaled up by ui_s so they stay readable.
 * SCR_W / SCR_H / CX / CY give the size of whichever space is active. */
extern int scr_w, scr_h, ui_s, gfx_ui;
#define SCR_W (gfx_ui ? scr_w / ui_s : scr_w)
#define SCR_H (gfx_ui ? scr_h / ui_s : scr_h)
#define CX (SCR_W / 2)
#define CY (SCR_H / 2)

/* key codes follow the PicoCalc keyboard firmware; letters are lower case */
#define K_BS     0x08
#define K_TAB    0x09
#define K_ENTER  0x0A
#define K_SPACE  0x20
#define K_ESC    0xB1
#define K_LEFT   0xB4
#define K_UP     0xB5
#define K_DOWN   0xB6
#define K_RIGHT  0xB7
#define K_F1     0x81
#define K_F5     0x85
#define K_F10    0x90
#define K_F11    0x91      /* fullscreen (handled by the host) */
#define K_CLICK  0xC0      /* left mouse button pressed */
#define K_RCLICK 0xC1      /* right mouse button pressed */

/* Mouse, in full-resolution pixels. */
int  plat_mouse(int *x, int *y);         /* button mask: 1 left, 2 right, 4 middle */
void plat_mouse_delta(int *dx, int *dy); /* motion since the last call */
int  plat_wheel(void);                   /* wheel steps since the last call, + is away from you */
void plat_mouse_look(int on);            /* hide and lock the pointer for mouse look */
void plat_fullscreen(int on);
int  plat_is_fullscreen(void);
void plat_exit(void);                    /* close the window and end the program */

uint32_t plat_ms(void);
int      plat_key(void);                 /* next key press, -1 when none */
int      plat_held(int key);             /* 1 while the key is held down */
uint32_t plat_us(void);                  /* microseconds, for timing */
void     plat_present(const uint16_t *fb);  /* show a full scr_w x scr_h RGB565 frame */
void     plat_wait(void);                /* block until the last frame has been sent;
                                            call before writing to the framebuffer */
void     plat_wait_rows(int y);          /* block until rows 0..y have been sent */
int      plat_battery(void);              /* percent, -1 unknown */
int      plat_mhz(void);                 /* CPU clock, MHz */

/* Saved files live in the data folder beside the program.
 * mode 0 read, 1 write (truncate), 2 append. */
int   plat_fs_ready(void);
void *plat_fopen(const char *name, int mode);
int   plat_fread(void *f, void *data, int len);
int   plat_fwrite(void *f, const void *data, int len);
int   plat_fclose(void *f);
int   plat_fremove(const char *name);
int   plat_frename(const char *from, const char *to);   /* replaces `to` */

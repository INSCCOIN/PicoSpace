/* What PicoSpace needs from the hardware (PicoCalc or the desktop harness). */
#pragma once
#include <stdint.h>

/* Per-frame hot loops: on the PicoCalc they run from RAM, not flash. */
#ifdef PICOSPACE_DEVICE
#define HOT __attribute__((section(".time_critical.picospace"), noinline))
#else
#define HOT
#endif

#define SCR_W 320
#define SCR_H 320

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

uint32_t plat_ms(void);
int      plat_key(void);                 /* next key press, -1 when none */
int      plat_held(int key);             /* 1 while the key is held down */
uint32_t plat_us(void);                  /* microseconds, for timing */
void     plat_present(const uint16_t *fb);  /* start sending a full 320x320 RGB565 frame */
void     plat_wait(void);                /* block until the last frame has been sent;
                                            call before writing to the framebuffer */
void     plat_wait_rows(int y);          /* block until rows 0..y have been sent */
int      plat_battery(void);              /* percent, -1 unknown */
int      plat_mhz(void);                 /* CPU clock, MHz */

/* SD card: files live in the PicoSpace folder at the card's root.
 * mode 0 read, 1 write (truncate), 2 append. */
int   plat_fs_ready(void);
void *plat_fopen(const char *name, int mode);
int   plat_fread(void *f, void *data, int len);
int   plat_fwrite(void *f, const void *data, int len);
int   plat_fclose(void *f);
int   plat_fremove(const char *name);
int   plat_frename(const char *from, const char *to);   /* replaces `to` */

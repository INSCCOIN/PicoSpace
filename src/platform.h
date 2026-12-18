/* What PicoSpace needs from the hardware (PicoCalc or the desktop harness). */
#pragma once
#include <stdint.h>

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

uint32_t plat_ms(void);
int      plat_key(void);                 /* next key press, -1 when none */
int      plat_held(int key);             /* 1 while the key is held down */
void     plat_present(const uint16_t *fb);  /* full 320x320 RGB565 frame */
int      plat_battery(void);             /* percent, -1 unknown */

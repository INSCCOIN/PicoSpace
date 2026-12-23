/* Rebindable controls. The views work in fixed "command codes" (the key each
 * command had originally); this layer turns the key actually pressed into the
 * code of the command bound to it in the current view, and back again. */
#pragma once

/* where a command applies: one bit per view, in the order of the V_ enum */
#define SC_FLIGHT  1
#define SC_SYSTEM  2
#define SC_BODY    4
#define SC_MAP     8
#define SC_JOURNAL 16
#define SC_ALL     31

int  key_code(int raw);            /* key pressed -> command code in this view, or -1 */
int  key_raw(int code);            /* command code -> the key that works it in this view, or -1 */
int  key_norm(int raw);            /* without shift */
int  key_is_shot(int raw);         /* the screenshot key, in any view */
const char *key_name(int raw);
/* text with {id} replaced by the name of the key bound to that command */
const char *key_text(const char *s);

void keys_reset(void);
void keys_load_line(char *l);      /* a line of controls.txt */
void keys_loaded(void);            /* after the last line */

/* the Controls screen, opened from Settings */
extern int keys_on;
void keys_open(void);
void keys_key(int k);
void keys_draw(void);
void keys_wheel(void);             /* takes the wheel before the view behind can */

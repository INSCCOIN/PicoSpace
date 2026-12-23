#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "keys.h"
#include "platform.h"

typedef struct { const char *id, *label; int code, def, scope; } action_t;

/* scope 0: a heading */
static const action_t ACT[] = {
    { NULL, "TURNING AND MOVING", 0, 0, 0 },
    { "left",       "Turn left / previous / pan",   K_LEFT,  K_LEFT,  SC_FLIGHT | SC_SYSTEM | SC_BODY | SC_MAP },
    { "right",      "Turn right / next / pan",      K_RIGHT, K_RIGHT, SC_FLIGHT | SC_SYSTEM | SC_BODY | SC_MAP },
    { "up",         "Pitch up / zoom in / pan",     K_UP,    K_UP,    SC_FLIGHT | SC_SYSTEM | SC_BODY | SC_MAP },
    { "down",       "Pitch down / zoom out / pan",  K_DOWN,  K_DOWN,  SC_FLIGHT | SC_SYSTEM | SC_BODY | SC_MAP },
    { "roll_left",  "Roll / rotate view left",      'q',     'q',     SC_FLIGHT | SC_SYSTEM | SC_MAP },
    { "roll_right", "Roll / rotate view right",     'e',     'e',     SC_FLIGHT | SC_SYSTEM | SC_MAP },
    { "stop",       "Stop / pause time in a system", ' ',    ' ',     SC_FLIGHT | SC_SYSTEM },
    { "fast",       "Speed x10 / map zoom in x5",   '+',     K_PGUP,  SC_FLIGHT | SC_MAP },
    { "slow",       "Speed /10 / map zoom out x5",  '_',     K_PGDN,  SC_FLIGHT | SC_MAP },
    { NULL, "FINDING AND TRAVELLING", 0, 0, 0 },
    { "target",     "Target next star or planet",   K_TAB,   K_TAB,   SC_FLIGHT },
    { "go",         "Fly there / open (also Enter)", K_ENTER, 'f',    SC_FLIGHT | SC_SYSTEM | SC_MAP },
    { "clear",      "Clear target / stop following", 'x',    'x',     SC_FLIGHT },
    { "time_slow",  "Time slower",                  '-',     ',',     SC_FLIGHT | SC_SYSTEM },
    { "time_fast",  "Time faster",                  '=',     '.',     SC_FLIGHT | SC_SYSTEM },
    { NULL, "MAP AND SYSTEM VIEW", 0, 0, 0 },
    { "map",        "Galaxy map",                   'g',     'm',     SC_FLIGHT | SC_SYSTEM | SC_BODY | SC_MAP },
    { "zoom_in",    "Map zoom in",                  'z',     'z',     SC_MAP },
    { "zoom_out",   "Map zoom out",                 'x',     'x',     SC_MAP },
    { "centre",     "Centre on you / fit selection", 'c',    'c',     SC_MAP | SC_SYSTEM },
    { "reset_view", "Map reset rotation and tilt",  'r',     'r',     SC_MAP },
    { NULL, "JOURNAL AND NAMES", 0, 0, 0 },
    { "journal",    "Journal",                      'j',     'j',     SC_FLIGHT | SC_SYSTEM | SC_JOURNAL },
    { "bookmark",   "Bookmark this place",          'b',     'b',     SC_FLIGHT | SC_SYSTEM },
    { "name",       "Name a star, planet or galaxy", 'n',    'n',     SC_FLIGHT | SC_SYSTEM | SC_MAP },
    { "delete",     "Delete a journal entry",       K_BS,    K_DEL,   SC_JOURNAL },
    { NULL, "GENERAL", 0, 0, 0 },
    { "help",       "Help (also F1)",               'h',     'h',     SC_ALL },
    { "screenshot", "Screenshot",                   K_F5,    K_F12,   SC_ALL },
    { "timing",     "Frame timing",                 'p',     K_F3,    SC_ALL },
};
#define NACT ((int)(sizeof ACT / sizeof ACT[0]))
#define NROW (NACT + 1)                            /* the last row resets everything */
static int bind[NACT];                             /* the key bound to each; 0 none */

/* ---------------- key names ---------------- */
static const struct { int k; const char *n; } NAMES[] = {
    { K_LEFT, "Left" }, { K_RIGHT, "Right" }, { K_UP, "Up" }, { K_DOWN, "Down" },
    { K_ENTER, "Enter" }, { K_ESC, "Esc" }, { K_TAB, "Tab" }, { K_BS, "Backspace" }, { ' ', "Space" },
    { K_PGUP, "PgUp" }, { K_PGDN, "PgDn" }, { K_HOME, "Home" }, { K_END, "End" }, { K_INS, "Insert" }, { K_DEL, "Delete" },
    { K_SHIFT, "Shift" }, { K_CTRL, "Ctrl" }, { K_ALT, "Alt" }, { K_CAPS, "CapsLock" },
    { K_F1, "F1" }, { K_F2, "F2" }, { K_F3, "F3" }, { K_F4, "F4" }, { K_F5, "F5" }, { K_F6, "F6" }, { K_F7, "F7" },
    { K_F8, "F8" }, { K_F9, "F9" }, { K_F10, "F10" }, { K_F11, "F11" }, { K_F12, "F12" },
    { K_KP0, "Num0" }, { K_KP0 + 1, "Num1" }, { K_KP0 + 2, "Num2" }, { K_KP0 + 3, "Num3" }, { K_KP0 + 4, "Num4" },
    { K_KP0 + 5, "Num5" }, { K_KP0 + 6, "Num6" }, { K_KP0 + 7, "Num7" }, { K_KP0 + 8, "Num8" }, { K_KP0 + 9, "Num9" },
    { K_KPPLUS, "Num+" }, { K_KPMINUS, "Num-" }, { K_KPMUL, "Num*" }, { K_KPDIV, "Num/" }, { K_KPDOT, "Num." },
};
#define NNAMES ((int)(sizeof NAMES / sizeof NAMES[0]))

const char *key_name(int k) {
    static char b[8][2];
    static int n;
    for (int i = 0; i < NNAMES; i++) if (NAMES[i].k == k) return NAMES[i].n;
    if (k <= 32 || k >= 127) return "none";
    char *s = b[n = (n + 1) & 7];
    s[0] = (char)toupper(k); s[1] = 0;
    return s;
}

static int same(const char *a, const char *b) {
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
    return !*a && !*b;
}
static int key_from_name(const char *s) {
    for (int i = 0; i < NNAMES; i++) if (same(NAMES[i].n, s)) return NAMES[i].k;
    if (s[0] > 32 && s[0] < 127 && !s[1]) return tolower((unsigned char)s[0]);
    return 0;
}

int key_norm(int k) {
    if (k >= 'A' && k <= 'Z') return k + 32;
    return k == '+' ? '=' : k == '_' ? '-' : k;
}

/* WASD, the mouse and the menu keys always do the same thing */
static int is_fixed(int k) {
    return k == 'w' || k == 'a' || k == 's' || k == 'd' || k == K_ENTER || k == K_ESC || k == K_F1 ||
           k == K_F10 || k == K_F11 || k == K_CLICK || k == K_RCLICK;
}
/* the journal is a list: its own keys work unless something is bound to them */
static int is_list_key(int k) {
    return A.view == V_JOURNAL && (k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT || k == K_TAB);
}

int key_code(int raw) {
    int k = key_norm(raw);
    if (is_fixed(k)) return k;
    for (int i = 0; i < NACT; i++)
        if (bind[i] == k && (ACT[i].scope & (1 << A.view))) return ACT[i].code;
    return is_list_key(k) ? k : -1;
}

int key_raw(int code) {
    for (int i = 0; i < NACT; i++)
        if (ACT[i].code == code && (ACT[i].scope & (1 << A.view)) && code != K_ENTER) return bind[i] ? bind[i] : -1;
    return is_fixed(code) || is_list_key(code) ? code : -1;
}

int key_is_shot(int raw) {
    for (int i = 0; i < NACT; i++) if (ACT[i].scope && ACT[i].code == K_F5) return bind[i] == key_norm(raw);
    return 0;
}

const char *key_text(const char *s) {
    static char buf[4][128];
    static int n;
    char *o = buf[n = (n + 1) & 3];
    int l = 0;
    while (*s && l < 127) {
        const char *e = *s == '{' ? strchr(s, '}') : NULL;
        int hit = 0;
        if (e) for (int i = 0; i < NACT; i++) {
            if (!ACT[i].id || strlen(ACT[i].id) != (size_t)(e - s - 1) || strncmp(ACT[i].id, s + 1, (size_t)(e - s - 1))) continue;
            for (const char *k = key_name(bind[i]); *k && l < 127; k++) o[l++] = *k;
            hit = 1;
            break;
        }
        if (hit) s = e + 1; else o[l++] = *s++;
    }
    o[l] = 0;
    return o;
}

/* ---------------- controls.txt: "id=key" lines ---------------- */
void keys_reset(void) { for (int i = 0; i < NACT; i++) bind[i] = ACT[i].def; }

void keys_load_line(char *l) {
    char *e = strchr(l, '=');
    if (!e) return;
    *e = 0;
    for (int i = 0; i < NACT; i++) {
        if (!ACT[i].id || strcmp(ACT[i].id, l)) continue;
        int k = key_from_name(e + 1);
        if (k ? !is_fixed(k) : same(e + 1, "none")) bind[i] = k;     /* anything unreadable keeps the default */
    }
}

/* the action, other than i, that already has key k somewhere i applies; or -1 */
static int clash(int i, int k) {
    for (int j = 0; j < NACT; j++) if (j != i && k && bind[j] == k && (ACT[j].scope & ACT[i].scope)) return j;
    return -1;
}

void keys_loaded(void) {                           /* a hand-edited file may use a key twice: the first keeps it */
    for (int i = 0; i < NACT; i++) for (int j; (j = clash(i, bind[i])) > i; ) bind[j] = 0;
}

static int keys_save(void) {
    void *f = plat_fopen("controls.txt", 1);
    if (!f) return 0;
    char b[64];
    int ok = 1;
    for (int i = 0; i < NACT; i++) {
        if (!ACT[i].id) continue;
        int n = snprintf(b, sizeof b, "%s=%s\n", ACT[i].id, key_name(bind[i]));
        ok &= plat_fwrite(f, b, n) == n;
    }
    return plat_fclose(f) && ok;
}

/* ---------------- the Controls screen ---------------- */
int keys_on;
static int sel, top, vis = 10, waiting, box_x, box_y, box_w;
static char msg[80];
static int msg_warn;

static int heading(int r) { return r < NACT && !ACT[r].scope; }

void keys_open(void) { keys_on = 1; sel = 1; top = 0; waiting = 0; msg[0] = 0; }

static void saved(void) { if (!keys_save()) { snprintf(msg, sizeof msg, "Could not save the controls"); msg_warn = 1; } }

static void move(int d) {
    do sel = (sel + d + NROW) % NROW; while (heading(sel));
    if (sel < top) top = sel;
    if (sel >= top + vis) top = sel - vis + 1;
    if (sel == 1) top = 0;                         /* show the first heading too */
}

static void choose(void) {
    msg[0] = 0; msg_warn = 0;
    if (sel < NACT) { waiting = 1; return; }
    keys_reset();
    snprintf(msg, sizeof msg, "All keys are back to the defaults");
    saved();
}

void keys_key(int raw) {
    int k = key_norm(raw);
    if (waiting) {
        if (k == K_ESC || k == K_CLICK || k == K_RCLICK) { waiting = 0; return; }
        if (is_fixed(k)) { snprintf(msg, sizeof msg, "%s is fixed: choose another key", key_name(k)); msg_warn = 1; return; }
        waiting = 0; msg[0] = 0; msg_warn = 0;
        for (int j; (j = clash(sel, k)) >= 0; ) {  /* the key moves here */
            bind[j] = 0; msg_warn = 1;
            snprintf(msg, sizeof msg, "Now without a key: %s", ACT[j].label);
        }
        bind[sel] = k;
        saved();
        return;
    }
    if (k == K_CLICK) {
        int mx, my;
        plat_mouse(&mx, &my);
        mx /= ui_s; my /= ui_s;
        int r = top + (my - box_y) / 14;
        if (mx < box_x || mx >= box_x + box_w || my < box_y || r >= top + vis || r >= NROW || heading(r)) return;
        sel = r;
        choose();
    } else if (k == K_UP) move(-1);
    else if (k == K_DOWN) move(1);
    else if (k == K_ENTER || k == ' ') choose();
    else if ((k == K_DEL || k == K_BS) && sel < NACT) {   /* leave it without a key */
        bind[sel] = 0; msg[0] = 0; msg_warn = 0;
        saved();
    } else if (k == K_ESC || k == K_F10) keys_on = 0;
}

static int wheel;
void keys_wheel(void) { wheel += plat_wheel(); }

void keys_draw(void) {
    int w = 310, room = (SCR_H - 74) / 14;
    vis = room < 5 ? 5 : room > NROW ? NROW : room;
    int h = 72 + vis * 14, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
    if (y < 0) y = 0;
    top -= wheel * 2; wheel = 0;
    if (top > NROW - vis) top = NROW - vis;
    if (top < 0) top = 0;
    box_x = x; box_y = y + 40; box_w = w;
    gfx_fill(x, y, w, h, C_BLACK);
    gfx_line(x, y, x + w - 1, y, C_ACCENT);
    gfx_line(x, y + h - 1, x + w - 1, y + h - 1, C_ACCENT);
    gfx_text(x + 8, y + 6, "CONTROLS", C_ACCENT);
    gfx_text(x + 8, y + 21, "Fixed: W A S D, the mouse, Enter, Esc", C_DIM);
    for (int r = top; r < top + vis && r < NROW; r++) {
        int yy = box_y + (r - top) * 14;
        if (heading(r)) { gfx_text(x + 8, yy, ACT[r].label, C_ACCENT); continue; }
        int on = r == sel;
        if (on) gfx_fill(x + 4, yy - 1, w - 12, 13, rgb565(25, 45, 70));
        if (r == NACT) { gfx_text(x + 14, yy, "Reset all to defaults", on ? C_TEXT : C_DIM); continue; }
        const char *v = on && waiting ? "press a key" : key_name(bind[r]);
        gfx_text(x + 14, yy, ACT[r].label, on ? C_TEXT : C_DIM);
        gfx_text(x + w - 14 - FONT_W * (int)strlen(v), yy, v,
                 (on && waiting) || !bind[r] ? C_WARN : on ? C_ACCENT : C_TEXT);
    }
    if (vis < NROW) {                              /* scroll bar */
        int bh = vis * 14, th = bh * vis / NROW;
        gfx_fill(x + w - 5, box_y + (bh - th) * top / (NROW - vis), 2, th, C_DIM);
    }
    gfx_text(x + 8, y + h - 16, msg[0] ? msg : waiting ? "Press the new key   Esc cancel"
             : "Enter/click change   Del clear   Esc back", msg_warn && msg[0] ? C_WARN : C_DIM);
}

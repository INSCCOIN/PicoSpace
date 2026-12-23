#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "keys.h"
#include "platform.h"
#include "prof.h"

uint32_t prof_acc[PF__N];

app_t A;
uint8_t arena[ARENA_BYTES] __attribute__((aligned(8)));

static uint32_t last_ms;

void toast_draw(void);
int  toast_on(void);
int  input_active(void);
void input_key(int k);
void input_draw(void);
int  settings_save(void);

/* seed 0: the universe seed from settings.txt */
void app_init(uint32_t seed) {
    memset(&A, 0, sizeof A);
    keys_reset();
    store_load();
    if (seed) S.seed = seed;
    settings_apply();
    universe_init(S.seed, S.ngal);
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
    case V_JOURNAL: journal_enter(); break;
    default: break;
    }
}

/* ---------------- D-pad ----------------
 * A tap of an arrow moves a little; holding it speeds up to full rate over
 * about 0.7 s, so small corrections are easy on the PicoCalc's D-pad. */
static float held_t[4];
static void dpad_update(float dt) {
    static const int K[4] = { K_LEFT, K_RIGHT, K_UP, K_DOWN };
    for (int i = 0; i < 4; i++) held_t[i] = plat_held(K[i]) ? held_t[i] + dt : 0;
}
float dpad(int key) {
    int i = key == K_LEFT ? 0 : key == K_RIGHT ? 1 : key == K_UP ? 2 : 3;
    if (!plat_held(key)) return 0;
    float t = (held_t[i] - 0.1f) / 0.6f;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return 0.15f + 0.85f * t * t * (3 - 2 * t);
}

/* ---------------- settings (F10) ---------------- */
static int set_on, set_sel, set_x, set_y, set_w;
static uint32_t set_seed0;
static int set_ngal0;
#define NSET 18
static const int GAL_STEPS[] = { 48, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096 };
#define NSTEPS 13

static void settings_key(int k) {
    int d = k == K_RIGHT ? 1 : k == K_LEFT ? -1 : 0;
    if (k == K_CLICK || k == K_RCLICK) {           /* click a row: left steps up, right steps down */
        int mx, my;
        plat_mouse(&mx, &my);
        mx /= ui_s; my /= ui_s;
        int i = (my - set_y + 1) / 14;
        if (mx < set_x || mx >= set_x + set_w || my < set_y - 1 || i < 0 || i >= NSET) return;
        set_sel = i;
        d = k == K_CLICK ? 1 : -1;
    }
    if (k == K_UP) set_sel = (set_sel + NSET - 1) % NSET;
    if (k == K_DOWN) set_sel = (set_sel + 1) % NSET;
    if (k == K_ENTER || k == ' ') d = 1;
    if (d) switch (set_sel) {
        case 0: S.seed += d; if (!S.seed) S.seed += d; break;
        case 1: S.fov += 5 * d; break;
        case 2: S.bright += d; if (S.bright < -8) S.bright = -8; if (S.bright > 8) S.bright = 8; break;
        case 3: S.glow += 25 * d; if (S.glow < 0) S.glow = 0; if (S.glow > 250) S.glow = 250; break;
        case 4: S.hud = !S.hud; break;
        case 5: S.fps = !S.fps; break;
        case 6: S.dso = !S.dso; break;
        case 7: S.anim = !S.anim; break;
        case 8: S.autoenter = !S.autoenter; break;
        case 9: {
            int i = 0;
            while (i < NSTEPS - 1 && GAL_STEPS[i] < S.ngal) i++;
            i += d;
            S.ngal = GAL_STEPS[i < 0 ? 0 : i > NSTEPS - 1 ? NSTEPS - 1 : i];
            break;
        }
        case 10: S.pulsar = !S.pulsar; break;
        case 11: S.gnames = !S.gnames; break;
        case 12: S.msens += 10 * d; if (S.msens < 10) S.msens = 10; if (S.msens > 400) S.msens = 400; break;
        case 13: S.minvert = !S.minvert; break;
        case 14: S.uiscale = (S.uiscale + d + 5) % 5; break;
        case 15: S.fullscreen = !S.fullscreen; break;
        case 16: S.crosshair = !S.crosshair; break;
        case 17: keys_open(); return;
        }
    settings_apply();
    if (k == K_ESC || k == K_F10) {
        set_on = 0;
        if (S.seed != set_seed0) {
            universe_init(S.seed, S.ngal);
            universe_jump(0);
            app_set_view(V_SPACE);
        } else if (S.ngal != set_ngal0) {            /* same universe, more or fewer galaxies */
            int g = cur_gal, x = sc_x, y = sc_y, z = sc_z;
            universe_init(S.seed, S.ngal);
            if (x || y || z) { sc_enter(x, y, z); cur_gal = -1; }
            if (g < ngal) galaxy_enter(g);
            else { universe_jump(0); app_set_view(V_SPACE); }
        }
        if (!settings_save()) toast("Could not save settings");
    }
}

static void settings_draw(void) {
    static const char *const ON[] = { "off", "on" };
    char v[NSET][16];
    snprintf(v[0], 16, "%u", (unsigned)S.seed);
    snprintf(v[1], 16, "%d deg", S.fov);
    snprintf(v[2], 16, "%+.2f mag", S.bright * 0.25f);
    snprintf(v[3], 16, "%d%%", S.glow);
    snprintf(v[4], 16, "%s", ON[S.hud]);
    snprintf(v[5], 16, "%s", ON[S.fps]);
    snprintf(v[6], 16, "%s", ON[S.dso]);
    snprintf(v[7], 16, "%s", ON[S.anim]);
    snprintf(v[8], 16, "%s", ON[S.autoenter]);
    snprintf(v[9], 16, "%d", S.ngal);
    snprintf(v[10], 16, "%s", ON[S.pulsar]);
    snprintf(v[11], 16, "%s", ON[S.gnames]);
    snprintf(v[12], 16, "%d%%", S.msens);
    snprintf(v[13], 16, "%s", ON[S.minvert]);
    if (S.uiscale) snprintf(v[14], 16, "%dx", S.uiscale); else snprintf(v[14], 16, "auto (%dx)", ui_s);
    snprintf(v[15], 16, "%s", ON[S.fullscreen]);
    snprintf(v[16], 16, "%s", ON[S.crosshair]);
    snprintf(v[17], 16, "change keys >");
    static const char *const L[NSET] = { "Universe seed", "Field of view", "Star brightness", "Milky Way glow",
                                         "HUD", "Frame rate", "Deep-sky objects", "Variable stars blink",
                                         "Enter system on arrival", "Galaxies in universe",
                                         "Pulsar flashes", "Galaxy names on map",
                                         "Mouse sensitivity", "Invert mouse Y", "Interface scale",
                                         "Fullscreen (F11)", "Crosshair", "Controls" };
    int w = 270, h = 40 + NSET * 14 + 16, x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
    if (y < 0) y = 0;
    set_x = x; set_y = y + 26; set_w = w;
    gfx_fill(x, y, w, h, C_BLACK);
    gfx_line(x, y, x + w - 1, y, C_ACCENT);
    gfx_line(x, y + h - 1, x + w - 1, y + h - 1, C_ACCENT);
    gfx_text(x + 8, y + 6, "SETTINGS", C_ACCENT);
    for (int i = 0; i < NSET; i++) {
        int yy = y + 26 + i * 14;
        if (i == set_sel) gfx_fill(x + 4, yy - 1, w - 8, 13, rgb565(25, 45, 70));
        gfx_text(x + 10, yy, L[i], i == set_sel ? C_TEXT : C_DIM);
        gfx_text(x + w - 10 - FONT_W * (int)strlen(v[i]), yy, v[i], i == set_sel ? C_ACCENT : C_TEXT);
    }
    gfx_text(x + 8, y + h - 16, S.seed != set_seed0 ? "New seed: a new universe on close" : "Arrows/click change  ESC save",
             S.seed != set_seed0 ? C_WARN : C_DIM);
}

/* ---------------- the title menu and the game menu (ESC) ---------------- */
enum { M_NONE, M_MAIN, M_PAUSE };
static int menu, menu_sel, has_resume;
static int menu_x, menu_y, menu_w;
#define MROW 20
static const char *const MAIN_ITEMS[] = { "Continue", "New journey", "Settings", "Quit" };
static const char *const PAUSE_ITEMS[] = { "Resume", "Settings", "Journal", "Galaxy map", "Save and main menu", "Save and quit" };
static int menu_n(void) { return menu == M_MAIN ? 4 : 6; }
static const char *menu_item(int i) { return menu == M_MAIN ? MAIN_ITEMS[i] : PAUSE_ITEMS[i]; }
static int menu_ok(int i) { return !(menu == M_MAIN && i == 0 && !has_resume); }

static void open_settings(void) { set_on = 1; set_seed0 = S.seed; set_ngal0 = S.ngal; }

int app_modal(void) { return set_on || menu || input_active(); }

void app_main_menu(void) {
    void *f = plat_fopen("resume.txt", 0);
    has_resume = f != NULL;
    if (f) plat_fclose(f);
    menu = M_MAIN;
    menu_sel = has_resume ? 0 : 1;
    A.help = 0;
    app_set_view(V_SPACE);
}

void app_quit(void) {
    if (menu != M_MAIN) resume_save();
    settings_save();
    plat_exit();
}

static void menu_pick(int i) {
    if (!menu_ok(i)) return;
    if (menu == M_MAIN) {
        switch (i) {
        case 0: menu = M_NONE; if (!resume_load()) toast("Could not read the saved position"); break;
        case 1: menu = M_NONE; A.cam.speed = 0; toast("A new journey in the %s galaxy", gal_name(cur_gal)); break;
        case 2: open_settings(); break;
        case 3: app_quit(); break;
        }
    } else {
        switch (i) {
        case 0: menu = M_NONE; break;
        case 1: open_settings(); break;
        case 2: menu = M_NONE; app_set_view(V_JOURNAL); break;
        case 3: menu = M_NONE; app_set_view(V_MAP); break;
        case 4: resume_save(); app_main_menu(); break;
        case 5: app_quit(); break;
        }
    }
}

static int menu_hit(void) {
    int mx, my;
    plat_mouse(&mx, &my);
    mx /= ui_s; my /= ui_s;
    if (mx < menu_x || mx >= menu_x + menu_w || my < menu_y) return -1;
    int i = (my - menu_y) / MROW;
    return i < menu_n() ? i : -1;
}

static void menu_key(int k) {
    int n = menu_n();
    if (k == K_UP || k == 'w') do menu_sel = (menu_sel + n - 1) % n; while (!menu_ok(menu_sel));
    else if (k == K_DOWN || k == 's') do menu_sel = (menu_sel + 1) % n; while (!menu_ok(menu_sel));
    else if (k == K_ENTER || k == ' ') menu_pick(menu_sel);
    else if (k == K_CLICK) { int i = menu_hit(); if (i >= 0) { menu_sel = i; menu_pick(i); } }
    else if (k == K_ESC && menu == M_PAUSE) menu = M_NONE;
}

static void menu_draw(void) {
    int n = menu_n();
    static int mx0 = -1, my0 = -1;
    int mx, my;
    plat_mouse(&mx, &my);
    if (mx != mx0 || my != my0) {                  /* the pointer highlights what it is over */
        mx0 = mx; my0 = my;
        int i = menu_hit();
        if (i >= 0 && menu_ok(i)) menu_sel = i;
    }
    menu_w = 200;
    menu_x = (SCR_W - menu_w) / 2;
    if (menu == M_MAIN) {
        gfx_shade(0, 0, SCR_W, SCR_H);
        static const char *T = "P I C O S P A C E";
        int tw = (int)strlen(T) * FONT_W;
        gfx_text(CX - tw / 2, SCR_H / 4, T, C_ACCENT);
        static const char *U = "a procedural universe";
        gfx_text(CX - (int)strlen(U) * FONT_W / 2, SCR_H / 4 + 18, U, C_DIM);
        menu_y = SCR_H / 2 - 10;
    } else {
        int h = 30 + n * MROW + 8;
        int y = (SCR_H - h) / 2;
        gfx_shade(0, 0, SCR_W, SCR_H);
        gfx_fill(menu_x - 10, y, menu_w + 20, h, C_BLACK);
        gfx_line(menu_x - 10, y, menu_x + menu_w + 9, y, C_ACCENT);
        gfx_line(menu_x - 10, y + h - 1, menu_x + menu_w + 9, y + h - 1, C_ACCENT);
        gfx_text(CX - 3 * FONT_W, y + 8, "PAUSED", C_ACCENT);
        menu_y = y + 30;
    }
    for (int i = 0; i < n; i++) {
        int yy = menu_y + i * MROW;
        const char *s = menu_item(i);
        if (i == menu_sel) gfx_fill(menu_x, yy, menu_w, MROW - 4, rgb565(25, 45, 70));
        gfx_text(CX - (int)strlen(s) * FONT_W / 2, yy + (MROW - 4 - FONT_H) / 2 + 1, s,
                 !menu_ok(i) ? rgb565(60, 60, 70) : i == menu_sel ? C_TEXT : C_DIM);
    }
    if (menu == M_MAIN)
        gfx_text(4, SCR_H - FONT_H - 2, "Arrows/mouse choose   Enter/click select   F11 fullscreen", C_DIM);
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
    int shot = 0;
    while ((k = plat_key()) >= 0) {
        if (key_is_shot(k) && !keys_on && (k > 127 || !input_active())) { shot = 1; continue; }
        if (input_active()) { input_key(k); continue; }
        if (k == K_F10 && !set_on) { open_settings(); continue; }
        if (keys_on) { keys_key(k); continue; }
        if (set_on) { settings_key(k); continue; }
        if (menu) { menu_key(k); continue; }
        k = key_code(k);                                /* the command bound to this key here */
        if (k < 0) continue;
        if (k == K_F1 || k == 'h') { A.help = !A.help; continue; }
        if (k == 'p') { A.perf = !A.perf; continue; }
        if (A.help && k == K_ESC) { A.help = 0; continue; }
        if (k == K_ESC && A.view == V_SPACE) { menu = M_PAUSE; menu_sel = 0; continue; }
        switch (A.view) {
        case V_SPACE: space_key(k); break;
        case V_SYSTEM: system_key(k); break;
        case V_BODY: body_key(k); break;
        case V_MAP: map_key(k); break;
        case V_JOURNAL: journal_key(k); break;
        }
    }
    prof_acc[PF_KEYS] += plat_us() - tk;
    /* free flight and the map prepare their frame while the last one is still
     * being sent, and wait themselves; the other views draw straight away */
    if (A.view != V_SPACE && A.view != V_MAP) plat_wait();
    if (set_on || input_active() || menu) A.dt = 0;   /* modal: the world pauses */
    if (menu == M_MAIN) {                            /* the title: drift slowly round */
        float a = dt * 0.03f, c = cosf(a), sn = sinf(a);
        for (int i = 0; i < 3; i++) {
            float f = A.cam.fw[i], r = A.cam.rt[i];
            A.cam.fw[i] = f * c + r * sn; A.cam.rt[i] = r * c - f * sn;
        }
        A.cam.speed = 0;
    }
    if (keys_on) keys_wheel();
    dpad_update(A.dt);
    static int over_last;
    int over_now = set_on || menu || input_active() || toast_on() || A.perf;
    A.overlay = over_now || over_last;
    over_last = over_now;
    if (A.view != V_SPACE || set_on || menu || input_active()) plat_mouse_look(0);   /* free the pointer */
    uint32_t tv = plat_us();
    gfx_uimode();
    switch (A.view) {
    case V_SPACE: {
        int hud = S.hud, ch = S.crosshair;
        if (menu == M_MAIN) S.hud = S.crosshair = 0;
        space_frame();
        S.hud = hud; S.crosshair = ch;
        break;
    }
    case V_SYSTEM: system_frame(); break;
    case V_BODY: body_frame(); break;
    case V_MAP: map_frame(); break;
    case V_JOURNAL: journal_frame(); break;
    }
    gfx_uimode();
    if (menu) menu_draw();                                    /* overlays are in UI space */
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
        gfx_textf(SCR_W - 115, 30 + 12 * PF__N, C_DIM, "%dx%d", scr_w, scr_h);
    }
    (void)t0;
    if (keys_on) keys_draw();
    else if (set_on) settings_draw();
    input_draw();
    if (shot) { plat_wait(); screenshot(); }       /* before the toast, so it isn't in the picture */
    toast_draw();
    for (int i = 0; i < PF__N; i++) prof_acc[i] = 0;
    plat_present(fb);
}

/* Each line is "keys<TAB>what they do"; {id} stands for the key bound to a
 * command. The second column lines up after the longest first one. */
void hud_help(const char *const *lines) {
    int n = 0, col = 0, w = 0;
    for (; lines[n]; n++) {
        const char *s = key_text(lines[n]), *t = strchr(s, '\t');
        if (t && (int)(t - s) + 2 > col) col = (int)(t - s) + 2;
    }
    for (int i = 0; i < n; i++) {
        const char *s = key_text(lines[i]), *t = strchr(s, '\t');
        int l = t ? col + (int)strlen(t + 1) : (int)strlen(s);
        if (l > w) w = l;
    }
    int bw = w * FONT_W + 16, bh = n * FONT_H + 14;
    int x = (SCR_W - bw) / 2, y = (SCR_H - bh) / 2;
    gfx_shade(x, y, bw, bh);
    gfx_shade(x, y, bw, bh);
    gfx_line(x, y, x + bw - 1, y, C_ACCENT);
    gfx_line(x, y + bh - 1, x + bw - 1, y + bh - 1, C_ACCENT);
    for (int i = 0; i < n; i++) {
        char b[128];
        snprintf(b, sizeof b, "%s", key_text(lines[i]));
        char *t = strchr(b, '\t');
        if (t) { *t = 0; gfx_text(x + 8 + col * FONT_W, y + 7 + i * FONT_H, t + 1, C_TEXT); }
        gfx_text(x + 8, y + 7 + i * FONT_H, b, i == 0 ? C_ACCENT : C_TEXT);
    }
}

/* a hint ending at the right edge */
void hud_hint(int y, const char *s, uint16_t c) {
    s = key_text(s);
    gfx_text(SCR_W - 3 - FONT_W * (int)strlen(s), y, s, c);
}

void fmt_dist_ly(char *buf, int len, double ly) {
    if (ly < 1.0e-8) snprintf(buf, len, "%.0f km", ly * 9.4607e12);
    else if (ly < 1.58e-7) snprintf(buf, len, "%.4f AU", ly * 63241.1);
    else if (ly < 0.002) snprintf(buf, len, "%.1f AU", ly * 63241.1);
    else if (ly < 10) snprintf(buf, len, "%.3f ly", ly);
    else if (ly < 10000) snprintf(buf, len, "%.1f ly", ly);
    else if (ly < 1e6) snprintf(buf, len, "%.1f kly", ly / 1000.0);
    else if (ly < 1e8) snprintf(buf, len, "%.2f Mly", ly / 1e6);
    else if (ly < 1e9) snprintf(buf, len, "%.0f Mly", ly / 1e6);
    else snprintf(buf, len, "%.2f Gly", ly / 1e9);
}

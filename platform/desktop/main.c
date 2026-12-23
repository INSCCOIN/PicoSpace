/* PicoSpace for Windows (and Linux): an SDL2 window of any size, or headless
 * from a script to take screenshots. Saves go in the "data" folder beside
 * the program.
 *   picospace [--seed N] [--size W H]
 *   picospace --seed N --script "wait:500 hold:w:1500 key:tab shot:out.png"
 * Script steps: wait:MS  key:NAME  hold:NAME:MS  shot:FILE.png
 * Key names: up down left right enter esc tab space f1, or one character. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "../../src/app.h"
#include "../../src/keys.h"
#include "../../src/platform.h"
#include "../../src/gfx.h"
#include "icon.h"

static int headless;
static uint32_t vclock;
static int keyq[64], kh, kt;
static uint8_t held[256];
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static const uint16_t *last_fb;
static int tex_w, tex_h, mx, my, mbtn, mdx, mdy, mwheel, look;

static void push_key(int k) { int n = (kt + 1) & 63; if (n != kh) { keyq[kt] = k; kt = n; } }

static int map_sdl(SDL_Keycode s) {
    switch (s) {
    case SDLK_UP: return K_UP;
    case SDLK_DOWN: return K_DOWN;
    case SDLK_LEFT: return K_LEFT;
    case SDLK_RIGHT: return K_RIGHT;
    case SDLK_RETURN: case SDLK_KP_ENTER: return K_ENTER;
    case SDLK_ESCAPE: return K_ESC;
    case SDLK_TAB: return K_TAB;
    case SDLK_BACKSPACE: return K_BS;
    case SDLK_F1: return K_F1;
    case SDLK_F5: return K_F5;
    case SDLK_F10: return K_F10;
    case SDLK_F11: return K_F11;
    case SDLK_F2: return K_F2;
    case SDLK_F3: return K_F3;
    case SDLK_F4: return K_F4;
    case SDLK_F6: return K_F6;
    case SDLK_F7: return K_F7;
    case SDLK_F8: return K_F8;
    case SDLK_F9: return K_F9;
    case SDLK_F12: return K_F12;
    case SDLK_INSERT: return K_INS;
    case SDLK_DELETE: return K_DEL;
    case SDLK_HOME: return K_HOME;
    case SDLK_END: return K_END;
    case SDLK_PAGEUP: return K_PGUP;
    case SDLK_PAGEDOWN: return K_PGDN;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return K_SHIFT;
    case SDLK_LCTRL: case SDLK_RCTRL: return K_CTRL;
    case SDLK_LALT: case SDLK_RALT: return K_ALT;
    case SDLK_CAPSLOCK: return K_CAPS;
    case SDLK_KP_0: return K_KP0;
    case SDLK_KP_PLUS: return K_KPPLUS;
    case SDLK_KP_MINUS: return K_KPMINUS;
    case SDLK_KP_MULTIPLY: return K_KPMUL;
    case SDLK_KP_DIVIDE: return K_KPDIV;
    case SDLK_KP_PERIOD: return K_KPDOT;
    default:
        if (s >= SDLK_KP_1 && s <= SDLK_KP_9) return K_KP0 + 1 + (int)(s - SDLK_KP_1);
        return (s > 0 && s < 128) ? (int)s : -1;
    }
}

static void pump(void) {
    if (headless) return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) app_quit();
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
            int w, h;
            SDL_GetRendererOutputSize(ren, &w, &h);
            gfx_resize(w, h);
        }
        if (e.type == SDL_MOUSEMOTION) { mx = e.motion.x; my = e.motion.y; mdx += e.motion.xrel; mdy += e.motion.yrel; }
        if (e.type == SDL_MOUSEWHEEL) mwheel += e.wheel.y;
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            int b = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 :
                    e.button.button == SDL_BUTTON_MIDDLE ? 4 : 0;
            mx = e.button.x; my = e.button.y;
            if (e.type == SDL_MOUSEBUTTONDOWN) {
                mbtn |= b;
                if (b == 1) push_key(K_CLICK);
                if (b == 2) push_key(K_RCLICK);
            } else mbtn &= ~b;
        }
        if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
            int k = map_sdl(e.key.keysym.sym);
            if (k < 0) continue;
            held[k & 255] = e.type == SDL_KEYDOWN;
            if (e.key.keysym.mod & KMOD_SHIFT) {     /* as the PicoCalc: shifted characters */
                if (k >= 'a' && k <= 'z') k -= 32;
                else if (k == '=') k = '+';
                else if (k == '-') k = '_';
            }
            if (k == K_F11) {
                if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                    S.fullscreen = !plat_is_fullscreen();
                    plat_fullscreen(S.fullscreen);
                    settings_save();
                }
                continue;
            }
            if (e.type == SDL_KEYDOWN && !e.key.repeat) push_key(k);
            else if (e.type == SDL_KEYDOWN && (k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT) &&
                     (app_modal() || key_code(k) == k)) push_key(k);      /* arrows repeat, unless given another job */
        }
    }
}

uint32_t plat_ms(void) { return headless ? vclock : SDL_GetTicks(); }
int plat_key(void) {
    pump();
    if (kh == kt) return -1;
    int k = keyq[kh]; kh = (kh + 1) & 63;
    return k;
}
/* key is a command code: look at the key bound to it */
int plat_held(int key) { int k = key_raw(key); return k > 0 && held[k & 255]; }
int plat_battery(void) { return -1; }
uint32_t plat_us(void) { return headless ? vclock * 1000u : (uint32_t)(SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency()); }
void plat_wait(void) {}
int plat_mhz(void) { return 0; }
int plat_mouse(int *x, int *y) { pump(); if (x) *x = mx; if (y) *y = my; return mbtn; }
void plat_mouse_delta(int *dx, int *dy) { pump(); *dx = mdx; *dy = mdy; mdx = mdy = 0; }
int plat_wheel(void) { pump(); int w = mwheel; mwheel = 0; return w; }
void plat_mouse_look(int on) {
    if (headless || on == look) return;
    look = on;
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}
void plat_wait_rows(int y) { (void)y; }
int plat_is_fullscreen(void) { return !headless && win && (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP; }
void plat_fullscreen(int on) {
    if (headless || !win || on == plat_is_fullscreen()) return;
    SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}
void plat_exit(void) { if (!headless) SDL_Quit(); exit(0); }

/* saved files: the "data" folder beside the program (--nodata to go without) */
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir1(p) _mkdir(p)
#else
#define mkdir1(p) mkdir(p, 0755)
#endif
static int no_data;
static char data_dir[1024];
static void data_path(char *b, const char *name) { snprintf(b, 1200, "%s%s", data_dir, name); }
int plat_fs_ready(void) {
    if (no_data) return 0;
    if (!data_dir[0]) {
        char *base = headless ? NULL : SDL_GetBasePath();
        snprintf(data_dir, sizeof data_dir, "%sdata/", base ? base : "");
        if (base) SDL_free(base);
    }
    char d[1024];
    snprintf(d, sizeof d, "%s", data_dir);
    d[strlen(d) - 1] = 0;
    mkdir1(d);
    return 1;
}
void *plat_fopen(const char *name, int mode) {
    if (!plat_fs_ready()) return NULL;
    char p[1200]; data_path(p, name);
    return fopen(p, mode == 2 ? "ab" : mode ? "wb" : "rb");
}
int plat_fwrite(void *f, const void *d, int n) { return (int)fwrite(d, 1, (size_t)n, f); }
int plat_fread(void *f, void *d, int n) { return (int)fread(d, 1, (size_t)n, f); }
int plat_fclose(void *f) { return fclose(f) == 0; }
int plat_frename(const char *a, const char *b) {
    if (!plat_fs_ready()) return 0;
    char p[1200], q[1200]; data_path(p, a); data_path(q, b);
    remove(q);                                    /* Windows will not rename over a file */
    return rename(p, q) == 0;
}
int plat_fremove(const char *name) { if (!plat_fs_ready()) return 0; char p[1200]; data_path(p, name); return remove(p) == 0; }

void plat_present(const uint16_t *f) {
    last_fb = f;
    if (headless) return;
    if (tex_w != scr_w || tex_h != scr_h) {
        if (tex) SDL_DestroyTexture(tex);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, scr_w, scr_h);
        tex_w = scr_w; tex_h = scr_h;
    }
    SDL_UpdateTexture(tex, NULL, f, scr_w * 2);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

/* ---------------- PNG (stored, uncompressed) ---------------- */
static uint32_t crc_tab[256];
static uint32_t crc(uint32_t c, const uint8_t *b, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; crc_tab[i] = x; }
    c = ~c;
    while (n--) c = crc_tab[(c ^ *b++) & 255] ^ (c >> 8);
    return ~c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
    uint8_t h[8]; be32(h, n); memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f); if (n) fwrite(d, 1, n, f);
    uint32_t c = crc(0, (const uint8_t *)type, 4); c = crc(c, d, n);
    uint8_t t[4]; be32(t, c); fwrite(t, 1, 4, f);
}
static void save_png(const char *path, const uint16_t *f) {
    size_t raw_n = (size_t)scr_h * (1 + scr_w * 3);
    uint8_t *raw = malloc(raw_n), *z = malloc(raw_n + raw_n / 65535 * 5 + 64);
    size_t o = 0;
    for (int y = 0; y < scr_h; y++) {
        raw[o++] = 0;
        for (int x = 0; x < scr_w; x++) {
            uint16_t p = f[y * scr_w + x];
            int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            raw[o++] = (uint8_t)(r * 255 / 31); raw[o++] = (uint8_t)(g * 255 / 63); raw[o++] = (uint8_t)(b * 255 / 31);
        }
    }
    size_t zo = 0; z[zo++] = 0x78; z[zo++] = 0x01;
    uint32_t a = 1, b2 = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b2 = (b2 + a) % 65521; }
    for (size_t i = 0; i < raw_n; i += 65535) {
        size_t n = raw_n - i > 65535 ? 65535 : raw_n - i;
        z[zo++] = i + n == raw_n; z[zo++] = n & 255; z[zo++] = n >> 8; z[zo++] = ~n & 255; z[zo++] = (~n >> 8) & 255;
        memcpy(z + zo, raw + i, n); zo += n;
    }
    be32(z + zo, (b2 << 16) | a); zo += 4;
    FILE *fp = fopen(path, "wb");
    if (!fp) { perror(path); exit(1); }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, fp);
    uint8_t ih[13]; be32(ih, scr_w); be32(ih + 4, scr_h); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    chunk(fp, "IHDR", ih, 13); chunk(fp, "IDAT", z, (uint32_t)zo); chunk(fp, "IEND", NULL, 0);
    fclose(fp);
    free(raw); free(z);
}

/* ---------------- script ---------------- */
static int keyname(const char *s) {
    static const struct { const char *n; int k; } t[] = {
        {"up", K_UP}, {"down", K_DOWN}, {"left", K_LEFT}, {"right", K_RIGHT}, {"enter", K_ENTER},
        {"esc", K_ESC}, {"tab", K_TAB}, {"space", ' '}, {"f1", K_F1}, {"f5", K_F5}, {"f10", K_F10}, {"bs", K_BS},
        {"pgup", K_PGUP}, {"pgdn", K_PGDN}, {"del", K_DEL}, {"home", K_HOME}, {"shift", K_SHIFT}, {"f3", K_F3}, {"f12", K_F12},
        {"click", K_CLICK}, {"rclick", K_RCLICK}
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(s, t[i].n)) return t[i].k;
    return (unsigned char)s[0];
}

static void run_ms(int ms) {
    do { vclock += 33; app_frame(); ms -= 33; } while (ms > 0);
}

static void run_script(char *s) {
    for (char *tok = strtok(s, " "); tok; tok = strtok(NULL, " ")) {
        if (!strncmp(tok, "wait:", 5)) run_ms(atoi(tok + 5));
        else if (!strncmp(tok, "key:", 4)) { push_key(keyname(tok + 4)); run_ms(33); }
        else if (!strncmp(tok, "hold:", 5)) {
            char name[16]; int ms = 0;
            char *c = strchr(tok + 5, ':');
            if (!c) continue;
            snprintf(name, sizeof name, "%.*s", (int)(c - tok - 5), tok + 5);
            ms = atoi(c + 1);
            int k = keyname(name);
            held[k & 255] = 1; push_key(k);
            run_ms(ms);
            held[k & 255] = 0;
        } else if (!strncmp(tok, "mouse:", 6)) {        /* mouse:X,Y moves the pointer */
            sscanf(tok + 6, "%d,%d", &mx, &my); mdx += 1;
        } else if (!strncmp(tok, "wheel:", 6)) { mwheel += atoi(tok + 6); run_ms(33);
        } else if (!strncmp(tok, "drag:", 5)) {          /* drag:DX,DY with the left button over ~0.3 s */
            int dx = 0, dy = 0;
            sscanf(tok + 5, "%d,%d", &dx, &dy);
            mbtn |= 1;
            for (int i = 0; i < 10; i++) { mdx += dx / 10; mdy += dy / 10; mx += dx / 10; my += dy / 10; run_ms(33); }
            mbtn &= ~1;
        } else if (!strncmp(tok, "gal:", 4)) { universe_jump(atoi(tok + 4)); run_ms(33);
        } else if (!strncmp(tok, "near:", 5)) {          /* near:G,D  D ly from galaxy G, facing it */
            int g = 0; double d = 0;
            sscanf(tok + 5, "%d,%lf", &g, &d);
            double v[3] = { gal_x(g) - gal_x(cur_gal), gal_y(g) - gal_y(cur_gal), gal_z(g) - gal_z(cur_gal) };
            double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (int k = 0; k < 3; k++) v[k] /= l;
            A.cam.px = v[0] * (l - d); A.cam.py = v[1] * (l - d); A.cam.pz = v[2] * (l - d);
            A.cam.fw[0] = (float)v[0]; A.cam.fw[1] = (float)v[1]; A.cam.fw[2] = (float)v[2];
            float up[3] = { 0, 1, 0 }, *f = A.cam.fw, *r = A.cam.rt, *u = A.cam.up;
            r[0] = f[1] * up[2] - f[2] * up[1]; r[1] = f[2] * up[0] - f[0] * up[2]; r[2] = f[0] * up[1] - f[1] * up[0];
            float rl = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
            for (int k = 0; k < 3; k++) r[k] /= rl;
            u[0] = r[1] * f[2] - r[2] * f[1]; u[1] = r[2] * f[0] - r[0] * f[2]; u[2] = r[0] * f[1] - r[1] * f[0];
            A.cam.speed = 0;
            run_ms(33);
        } else if (!strcmp(tok, "listgal")) {
            for (int i = 0; i < ngal && i < 64; i++) printf("%d:%s ", i, morph_name(gal_morph(i)));
            printf("\n");
        } else if (!strcmp(tok, "menu")) { app_main_menu(); run_ms(33);
        } else if (!strncmp(tok, "shot:", 5)) { save_png(tok + 5, last_fb); printf("saved %s\n", tok + 5); }
        else fprintf(stderr, "unknown step %s\n", tok);
    }
}

/* print what the generator produces around the starting point */
static void stats(uint32_t seed) {
    if (!seed) seed = 1;
    static const char *pt[] = { "dwarf", "barren", "desert", "terran", "ocean", "ice", "lava", "venus", "carbon", "iron", "volcanic",
                                "icegiant", "gasgiant", "hotjup" };
    galaxy_init(seed);
    int nstar = 0, kinds[6] = { 0 }, cls[128] = { 0 }, ptype[PT__N] = { 0 }, nplan = 0, life = 0, cx = 0, bin = 0;
    star_t s; system_t sys;
    int vars[8] = { 0 };
    for (int x = -6; x < 6; x++) for (int y = -2; y < 2; y++) for (int z = -6; z < 6; z++) {
        int sx = 1625 + x, sy = y, sz = 18 + z, n = sector_count(sx, sy, sz);
        for (int i = 0; i < n; i++) {
            star_gen(&s, sx, sy, sz, i);
            if (s.kind == SK_BH && kinds[SK_BH] == 0) printf("black hole: --goto %d %d %d %d\n", sx, sy, sz, i);
            vars[s.var]++;
            nstar++; kinds[s.kind]++; cls[(unsigned char)s.spec[0]]++; bin += s.binary;
            system_gen(&s, &sys);
            for (int k = 0; k < sys.n; k++) {
                nplan++; ptype[sys.p[k].type]++;
                if (sys.p[k].life) life++;
                if (sys.p[k].life == LIFE_COMPLEX) { cx++; if (cx <= 3) printf("complex life: %s (--goto %d %d %d %d, planet %d)\n", sys.p[k].name, sx, sy, sz, i, k + 1); }
                if (sys.p[k].rings && sys.p[k].type == PT_GASGIANT && ptype[PT_GASGIANT] < 3) printf("ringed giant: --goto %d %d %d %d planet %d\n", sx, sy, sz, i, k + 1);
            }
        }
    }
    printf("%d stars in %d ly^3, binaries %d\n", nstar, 12 * 4 * 12 * 16 * 16 * 16, bin);
    printf("variable: cepheid %d rrlyr %d mira %d eclipsing %d pulsar %d flare %d\n", vars[1], vars[2], vars[3], vars[4], vars[5], vars[6]);
    printf("MS %d giant %d supergiant %d WD %d NS %d BH %d\n", kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], kinds[5]);
    printf("O%d B%d A%d F%d G%d K%d M%d\n", cls['O'], cls['B'], cls['A'], cls['F'], cls['G'], cls['K'], cls['M']);
    printf("%d planets (%.2f per star), life %d, complex %d\n", nplan, (float)nplan / nstar, life, cx);
    for (int i = 0; i < PT__N; i++) printf("  %-9s %d\n", pt[i], ptype[i]);
}

/* time frames of each view; numbers are desktop µs, useful as ratios */
static double now_us(void) { return (double)SDL_GetPerformanceCounter() * 1e6 / (double)SDL_GetPerformanceFrequency(); }
static void bench_run(const char *name, int frames) {
    double t0 = now_us();
    for (int i = 0; i < frames; i++) { vclock += 33; app_frame(); }
    printf("%-22s %8.0f us/frame\n", name, (now_us() - t0) / frames);
}
static void bench(uint32_t seed) {
    no_data = 1;
    if (!seed) seed = 1;
    headless = 1; vclock = 1000;
    gfx_resize(1280, 720);
    app_init(seed);
    bench_run("space still", 60);
    held[K_RIGHT] = 1; bench_run("space turning", 60); held[K_RIGHT] = 0;
    A.cam.speed = 2000; bench_run("space fast flight", 60); A.cam.speed = 0;
    A.cam.speed = 30; bench_run("space cruise 30ly/s", 60); A.cam.speed = 0;
    star_t s; star_gen(&s, 1619, -2, 12, 1);
    A.view = V_SYSTEM; system_enter(&s);
    bench_run("system", 60);
    A.sel = 6; app_set_view(V_BODY);
    bench_run("close-up ringed giant", 60);
    A.sel = 0; app_set_view(V_BODY);
    bench_run("close-up star", 60);
    app_set_view(V_MAP);
    bench_run("galaxy map", 60);
    double t0 = now_us();
    for (int i = 0; i < 2000; i++) { int32_t x = 1600 + i % 40; sector_count(x, i / 40 % 5, i / 200); }
    printf("%-22s %8.2f us\n", "sector_count", (now_us() - t0) / 2000);
    t0 = now_us();
    for (int i = 0; i < 2000; i++) star_gen(&s, 1625, 0, 18, i);
    printf("%-22s %8.2f us\n", "star_gen", (now_us() - t0) / 2000);
}

int main(int argc, char **argv) {
    uint32_t seed = 0;          /* 0: from settings.txt (default 1) */
    char *script = NULL;
    int go[4] = { 0, 0, 0, -1 };
    double pos[3] = { 0, 0, 0 };
    int win_w = 1280, win_h = 720;
    int near_type = -1; double near_dist = 3;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(argv[i], "--goto") && i + 4 < argc) for (int k = 0; k < 4; k++) go[k] = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--nodata")) no_data = 1;
        else if (!strcmp(argv[i], "--size") && i + 2 < argc) { win_w = atoi(argv[i + 1]); win_h = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(argv[i], "--pos") && i + 3 < argc) for (int k = 0; k < 3; k++) pos[k] = atof(argv[++i]);
        else if (!strcmp(argv[i], "--near") && i + 2 < argc) { near_type = atoi(argv[++i]); near_dist = atof(argv[++i]); }
        else if (!strcmp(argv[i], "--bench")) { bench(seed); return 0; }
        else if (!strcmp(argv[i], "--stats")) { stats(seed); return 0; }
    }
    if (script) {
        headless = 1;
        vclock = 1000;
        gfx_resize(win_w, win_h);
        app_init(seed);
        if (go[3] >= 0) {               /* start inside a given system: --goto sx sy sz idx */
            star_t s;
            star_gen(&s, go[0], go[1], go[2], go[3]);
            A.view = V_SYSTEM;
            system_enter(&s);
        }
        if (near_type >= 0) {           /* --near TYPE: start looking at the nearest deep-sky object of a type */
            dso_t d[64], best; double bd = 1e30;
            for (int x = 20; x <= 32; x++) for (int z = -6; z <= 6; z++) {
                int n = dso_cell(x, z, d, 64);
                for (int i = 0; i < n; i++) {
                    if (d[i].type != near_type) continue;
                    double dx = d[i].x - A.cam.px, dz = d[i].z - A.cam.pz;
                    if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = d[i]; }
                }
            }
            if (bd < 1e30) {
                double k = best.radius * near_dist;
                A.cam.px = best.x + k; A.cam.py = best.y; A.cam.pz = best.z;
                printf("near %s r=%.1f\n", dso_type_name(best.type), best.radius);
            }
        }
        if (pos[0] != 0) { A.cam.px = pos[0]; A.cam.py = pos[1]; A.cam.pz = pos[2]; }
        run_script(script);
        return 0;
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    win = SDL_CreateWindow("PicoSpace", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                           SDL_WINDOW_RESIZABLE);
    {   /* the window and taskbar icon (the .exe's own icon comes from icon.rc) */
        SDL_Surface *ic = SDL_CreateRGBSurfaceWithFormatFrom((void *)icon_rgba, 64, 64, 32, 64 * 4, SDL_PIXELFORMAT_RGBA32);
        if (ic) { SDL_SetWindowIcon(win, ic); SDL_FreeSurface(ic); }
    }
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_GetRendererOutputSize(ren, &win_w, &win_h);
    gfx_resize(win_w, win_h);
    app_init(seed);
    app_main_menu();
    for (;;) app_frame();
}

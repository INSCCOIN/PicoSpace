/* Everything saved to disk, in the data folder beside the program:
 *   settings.txt   key=value lines
 *   controls.txt   "command=key" lines (see keys.c)
 *   bookmarks.txt  "useed gal x y z name"
 *   names.txt      "gseed sx sy sz idx body name"  (your names for stars and planets)
 *   log.txt        "gseed sx sy sz idx name | details"  (the discovery log)
 *   shot_NNN.bmp   screenshots */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "keys.h"
#include "platform.h"
#include "rng.h"

settings_t S = { 1, 70, 0, 100, 1, 0, 1, 1, 0, 48, 0, 1, 100, 0, 0, 0, 1 };
float focal = 160.0f / 0.70f;

bookmark_t bms[MAX_BM];
int nbm;
entry_t logs[MAX_LOG];
int nlog, nlog_total;

#define MAX_NAMES 128
static entry_t names[MAX_NAMES];
static int nnames;

#define VSET 1024                          /* visited systems, as hashes */
static uint32_t visited[VSET];

/* ---------------- small file helpers ---------------- */
static void read_lines(const char *fn, void (*cb)(char *line)) {
    void *f = plat_fopen(fn, 0);
    if (!f) return;
    char buf[256], line[160];
    int ln = 0, n;
    while ((n = plat_fread(f, buf, sizeof buf)) > 0) {
        for (int i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n' || c == '\r') {
                if (ln) { line[ln] = 0; cb(line); ln = 0; }
            } else if (ln < (int)sizeof line - 1) line[ln++] = c;
        }
    }
    if (ln) { line[ln] = 0; cb(line); }
    plat_fclose(f);
}

static int write_str(void *f, const char *s) { int n = (int)strlen(s); return plat_fwrite(f, s, n) == n; }

/* the rest of a line after `skip` space-separated fields */
static const char *after_fields(const char *s, int skip) {
    while (skip-- > 0) {
        while (*s && *s != ' ') s++;
        while (*s == ' ') s++;
    }
    return s;
}

/* ---------------- toast and text input ---------------- */
static char toast_msg[48];
static uint32_t toast_until;

void toast(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(toast_msg, sizeof toast_msg, fmt, ap);
    va_end(ap);
    toast_until = plat_ms() + 2500;
}

int toast_on(void) { return toast_until && (int32_t)(plat_ms() - toast_until) <= 0; }

void toast_draw(void) {
    if (!toast_until || (int32_t)(plat_ms() - toast_until) > 0) return;
    int w = (int)strlen(toast_msg) * FONT_W + 12;
    int x = (SCR_W - w) / 2, y = 24;
    gfx_fill(x, y, w, FONT_H + 6, C_BLACK);
    gfx_line(x, y + FONT_H + 5, x + w - 1, y + FONT_H + 5, C_ACCENT);
    gfx_text(x + 6, y + 3, toast_msg, C_TEXT);
}

static struct {
    int on;
    char title[32], buf[24];
    int len;
    void (*done)(const char *);
} in;

void ui_input(const char *title, const char *init, void (*done)(const char *)) {
    in.on = 1;
    snprintf(in.title, sizeof in.title, "%s", title);
    snprintf(in.buf, sizeof in.buf, "%s", init ? init : "");
    in.len = (int)strlen(in.buf);
    in.done = done;
}

int input_active(void) { return in.on; }

void input_key(int k) {
    if (k == K_ESC) { in.on = 0; return; }
    if (k == K_ENTER) { in.on = 0; in.done(in.buf); return; }
    if (k == K_BS) { if (in.len) in.buf[--in.len] = 0; return; }
    if (k >= 32 && k < 127 && in.len < (int)sizeof in.buf - 1 && k != '|') { in.buf[in.len++] = (char)k; in.buf[in.len] = 0; }
}

void input_draw(void) {
    if (!in.on) return;
    int w = 260, h = 58, x = (SCR_W - w) / 2, y = 120;
    gfx_fill(x, y, w, h, C_BLACK);
    gfx_line(x, y, x + w - 1, y, C_ACCENT);
    gfx_line(x, y + h - 1, x + w - 1, y + h - 1, C_ACCENT);
    gfx_text(x + 8, y + 6, in.title, C_ACCENT);
    gfx_fill(x + 8, y + 22, w - 16, FONT_H + 4, rgb565(20, 26, 40));
    int tx = x + 10 + gfx_text(x + 10, y + 24, in.buf, C_TEXT);
    if ((plat_ms() / 400) & 1) gfx_fill(tx + 1, y + 24, 2, FONT_H - 1, C_ACCENT);
    gfx_text(x + 8, y + 42, "ENTER save  ESC cancel  empty = reset", C_DIM);
}

/* ---------------- settings ---------------- */
void settings_apply(void) {
    if (S.fov < 40) S.fov = 40;
    if (S.fov > 110) S.fov = 110;
    focal = 160.0f / tanf(S.fov * 0.5f * 3.14159265f / 180.0f);
    if (ui_force != S.uiscale) { ui_force = S.uiscale; gfx_resize(scr_w, scr_h); }
    plat_fullscreen(S.fullscreen);
}

static void set_line(char *l) {
    char *e = strchr(l, '=');
    if (!e) return;
    *e = 0;
    long v = strtol(e + 1, NULL, 10);
    if (!strcmp(l, "seed")) S.seed = (uint32_t)strtoul(e + 1, NULL, 10);
    else if (!strcmp(l, "fov")) S.fov = (int)v;
    else if (!strcmp(l, "brightness")) S.bright = (int)v;
    else if (!strcmp(l, "glow")) S.glow = (int)v;
    else if (!strcmp(l, "hud")) S.hud = v != 0;
    else if (!strcmp(l, "fps")) S.fps = v != 0;
    else if (!strcmp(l, "deepsky")) S.dso = v != 0;
    else if (!strcmp(l, "animate")) S.anim = v != 0;
    else if (!strcmp(l, "autoenter")) S.autoenter = v != 0;
    else if (!strcmp(l, "galaxies")) S.ngal = v < 48 ? 48 : v > NGAL_MAX ? NGAL_MAX : (int)v;
    else if (!strcmp(l, "pulsarflash")) S.pulsar = v != 0;
    else if (!strcmp(l, "galaxynames")) S.gnames = v != 0;
    else if (!strcmp(l, "mousesens")) S.msens = v < 10 ? 10 : v > 400 ? 400 : (int)v;
    else if (!strcmp(l, "invertmouse")) S.minvert = v != 0;
    else if (!strcmp(l, "uiscale")) S.uiscale = v < 0 ? 0 : v > 4 ? 4 : (int)v;
    else if (!strcmp(l, "fullscreen")) S.fullscreen = v != 0;
    else if (!strcmp(l, "crosshair")) S.crosshair = v != 0;
}

int settings_save(void) {
    void *f = plat_fopen("settings.txt", 1);
    if (!f) return 0;
    char b[512];
    snprintf(b, sizeof b, "seed=%u\nfov=%d\nbrightness=%d\nglow=%d\nhud=%d\nfps=%d\ndeepsky=%d\nanimate=%d\nautoenter=%d\n"
             "galaxies=%d\npulsarflash=%d\ngalaxynames=%d\nmousesens=%d\ninvertmouse=%d\nuiscale=%d\nfullscreen=%d\ncrosshair=%d\n",
             (unsigned)S.seed, S.fov, S.bright, S.glow, S.hud, S.fps, S.dso, S.anim, S.autoenter, S.ngal, S.pulsar, S.gnames,
             S.msens, S.minvert, S.uiscale, S.fullscreen, S.crosshair);
    int ok = write_str(f, b);
    return plat_fclose(f) && ok;
}

/* ---------------- names ---------------- */
static const char *lookup_name(int32_t sx, int32_t sy, int32_t sz, int idx, int body) {
    for (int i = nnames - 1; i >= 0; i--) {
        entry_t *e = &names[i];
        if (e->sx == sx && e->sy == sy && e->sz == sz && e->idx == idx && e->body == body && e->gseed == galaxy_seed)
            return e->name[0] ? e->name : NULL;
    }
    return NULL;
}

static int parse_entry(const char *l, entry_t *e, int with_body) {
    int cx = 0, cy = 0, cz = 0;
    if (l[0] == 'S' && l[1] == ' ') {                  /* "S x y z": the supercluster */
        if (sscanf(l + 2, "%d %d %d", &cx, &cy, &cz) != 3) return 0;
        l = after_fields(l, 4);
    }
    e->scx = (int16_t)cx; e->scy = (int16_t)cy; e->scz = (int16_t)cz;
    unsigned g; int sx, sy, sz, idx, body = 0;
    int n = with_body ? sscanf(l, "%u %d %d %d %d %d", &g, &sx, &sy, &sz, &idx, &body)
                      : sscanf(l, "%u %d %d %d %d", &g, &sx, &sy, &sz, &idx);
    if (n != (with_body ? 6 : 5)) return 0;
    e->gseed = g; e->sx = sx; e->sy = sy; e->sz = sz; e->idx = (int16_t)idx; e->body = (int16_t)body;
    snprintf(e->name, sizeof e->name, "%s", after_fields(l, with_body ? 6 : 5));
    char *bar = strchr(e->name, '|');                  /* the log keeps details after a bar */
    if (bar) { *bar = 0; while (bar > e->name && bar[-1] == ' ') *--bar = 0; }
    return 1;
}

static int parse_entry(const char *l, entry_t *e, int with_body);
static void name_line(char *l) {
    entry_t e;
    if (!parse_entry(l, &e, 1)) return;
    for (int i = 0; i < nnames; i++) {
        entry_t *o = &names[i];
        if (o->gseed == e.gseed && o->sx == e.sx && o->sy == e.sy && o->sz == e.sz && o->idx == e.idx && o->body == e.body) {
            *o = e;
            return;
        }
    }
    if (nnames < MAX_NAMES) names[nnames++] = e;
}

/* galaxies: body -1, gseed = galaxy seed, sx = supercluster seed, sy = index.
 * superclusters: body -2, gseed = its seed, sx,sy,sz = its cell. */
static const char *gen_name(uint64_t seed) {   /* made from the seed: nothing stored */
    static char buf[4][14];
    static int k;
    char *b = buf[k = (k + 1) & 3];
    make_name(seed, b, 12);
    return b;
}

const char *gal_name_seed(uint32_t g) {
    for (int i = nnames - 1; i >= 0; i--)
        if (names[i].body == -1 && names[i].gseed == g && names[i].name[0]) return names[i].name;
    return gen_name(mix64(g + 999));                 /* as galaxy_init names it */
}
const char *gal_name(int i) { return gal_name_seed(gal_seed(i)); }

const char *sc_name(int x, int y, int z) {
    uint32_t sd = sc_seed_of(x, y, z);
    for (int i = nnames - 1; i >= 0; i--)
        if (names[i].body == -2 && names[i].gseed == sd && names[i].name[0]) return names[i].name;
    return gen_name(mix64(sd + 31337));
}

int named_galaxies(int *out, int max) {
    int n = 0;
    for (int i = 0; i < nnames && n < max; i++)
        if (names[i].body == -1 && names[i].name[0] && (uint32_t)names[i].sx == sc_seed && names[i].sy < ngal)
            out[n++] = names[i].sy;
    return n;
}

int named_scs(int16_t *xyz, int max) {
    int n = 0;
    for (int i = 0; i < nnames && n < max; i++)
        if (names[i].body == -2 && names[i].name[0]) {
            xyz[n * 3] = (int16_t)names[i].sx; xyz[n * 3 + 1] = (int16_t)names[i].sy; xyz[n * 3 + 2] = (int16_t)names[i].sz;
            n++;
        }
    return n;
}

static void names_save(void);
static void name_put(uint32_t g, int32_t sx, int32_t sy, int32_t sz, int idx, int body, const char *name) {
    char l[96];
    snprintf(l, sizeof l, "%u %d %d %d %d %d %s", (unsigned)g, (int)sx, (int)sy, (int)sz, idx, body, name);
    int before = nnames;
    name_line(l);
    if (nnames == before && nnames >= MAX_NAMES) {
        int found = 0;
        for (int i = 0; i < nnames; i++) if (names[i].gseed == g && names[i].body == body) found = 1;
        if (!found) { toast("Name list full (%d)", MAX_NAMES); return; }
    }
    names_save();
}

void name_galaxy(int i, const char *name) { name_put(gal_seed(i), (int32_t)sc_seed, i, 0, 0, -1, name); }
void name_sc(int x, int y, int z, const char *name) { name_put(sc_seed_of(x, y, z), x, y, z, 0, -2, name); }

static void names_save(void) {
    void *f = plat_fopen("names.txt", 1);
    if (!f) { toast("Could not save: name kept until you quit"); return; }
    char b[96];
    for (int i = 0; i < nnames; i++) {
        entry_t *e = &names[i];
        if (!e->name[0]) continue;
        snprintf(b, sizeof b, "%u %d %d %d %d %d %s\n", (unsigned)e->gseed, (int)e->sx, (int)e->sy, (int)e->sz,
                 e->idx, e->body, e->name);
        write_str(f, b);
    }
    plat_fclose(f);
}

void name_set(const star_t *s, int body, const char *name) {
    char l[96];
    snprintf(l, sizeof l, "%u %d %d %d %d %d %s", (unsigned)galaxy_seed, (int)s->sx, (int)s->sy, (int)s->sz, s->idx,
             body, name);
    int before = nnames;
    name_line(l);
    if (nnames == before && nnames >= MAX_NAMES && name[0] && !lookup_name(s->sx, s->sy, s->sz, s->idx, body)) {
        toast("Name list full (%d)", MAX_NAMES);
        return;
    }
    names_save();
}

/* ---------------- discovery log ---------------- */
static uint32_t vhash(uint32_t g, int32_t sx, int32_t sy, int32_t sz, int idx) {
    uint32_t h = (uint32_t)hash4(g, sx, sy, sz, idx);
    return h ? h : 1;
}

static int visited_add(uint32_t h) {          /* 1 if new */
    for (int i = 0; i < VSET; i++) {
        uint32_t *p = &visited[(h + i) & (VSET - 1)];
        if (*p == h) return 0;
        if (!*p) { *p = h; return 1; }
    }
    return 1;                                  /* full: treat as new, harmless */
}

static void log_push(const entry_t *e) {
    if (nlog == MAX_LOG) { memmove(logs, logs + 1, sizeof logs[0] * (MAX_LOG - 1)); nlog--; }
    logs[nlog++] = *e;
    nlog_total++;
}

static void log_line(char *l) {
    entry_t e;
    if (!parse_entry(l, &e, 0)) return;
    if (visited_add(vhash(e.gseed, e.sx, e.sy, e.sz, e.idx))) log_push(&e);
}

void log_visit(const star_t *s, const system_t *sys) {
    if (!visited_add(vhash(galaxy_seed, s->sx, s->sy, s->sz, s->idx))) return;
    entry_t e = { galaxy_seed, s->sx, s->sy, s->sz, (int16_t)s->idx, 0, sc_x, sc_y, sc_z, "" };
    snprintf(e.name, sizeof e.name, "%s", s->name);
    log_push(&e);
    int life = 0, hab = 0;
    for (int i = 0; i < sys->n; i++) {
        if (sys->p[i].life > life) life = sys->p[i].life;
        if (planet_esi(&sys->p[i]) > 0.8f) hab++;
    }
    char b[160];
    char pre[24] = "";
    if (sc_x || sc_y || sc_z) snprintf(pre, sizeof pre, "S %d %d %d ", sc_x, sc_y, sc_z);
    snprintf(b, sizeof b, "%s%u %d %d %d %d %s | %s %s, %d planets%s%s | %s\n", pre, (unsigned)galaxy_seed, (int)s->sx,
             (int)s->sy, (int)s->sz, s->idx, s->name, s->spec, star_kind_name(s->kind), sys->n,
             life == LIFE_COMPLEX ? ", complex life" : life ? ", microbial life" : "",
             hab ? ", Earth-like world" : "", gal_name(cur_gal));
    void *f = plat_fopen("log.txt", 2);
    if (f) { write_str(f, b); plat_fclose(f); }
    toast(life == LIFE_COMPLEX ? "Discovered: life!" : "New system logged (%d)", nlog_total);
}

/* Delete a discovery: copy log.txt without its line(s), and rebuild the
 * visited set from what is kept, so the system can be discovered again. */
static entry_t del_e;
static void *del_out;
static int del_n;
static void del_line(char *l) {
    entry_t e;
    if (!parse_entry(l, &e, 0)) return;
    if (e.gseed == del_e.gseed && e.sx == del_e.sx && e.sy == del_e.sy && e.sz == del_e.sz && e.idx == del_e.idx) {
        del_n++;
        return;
    }
    visited_add(vhash(e.gseed, e.sx, e.sy, e.sz, e.idx));
    if (del_out) { write_str(del_out, l); write_str(del_out, "\n"); }
}

void log_del(int i) {
    if (i < 0 || i >= nlog) return;
    del_e = logs[i];
    memmove(&logs[i], &logs[i + 1], sizeof logs[0] * (nlog - i - 1));
    nlog--;
    nlog_total--;
    memset(visited, 0, sizeof visited);
    for (int k = 0; k < nlog; k++) visited_add(vhash(logs[k].gseed, logs[k].sx, logs[k].sy, logs[k].sz, logs[k].idx));
    del_out = plat_fopen("log.tmp", 1);
    if (!del_out) { toast("Could not save: removed until you quit"); return; }
    del_n = 0;
    read_lines("log.txt", del_line);
    int ok = plat_fclose(del_out);
    del_out = NULL;
    if (ok && plat_frename("log.tmp", "log.txt")) toast("Discovery deleted");
    else toast("Could not update log.txt");
}

static int find_gal(uint32_t gseed) {
    for (int i = 0; i < ngal; i++) if (gal_seed(i) == gseed) return i;
    return -1;
}

void log_go(int i) {
    entry_t *e = &logs[i];
    if (e->scx != sc_x || e->scy != sc_y || e->scz != sc_z) { sc_enter(e->scx, e->scy, e->scz); cur_gal = -1; }
    int g = find_gal(e->gseed);
    if (g < 0) { toast("That galaxy is in another universe seed"); return; }
    if (g != cur_gal) galaxy_enter(g);
    star_gen(&A.target, e->sx, e->sy, e->sz, e->idx);
    A.tkind = T_STAR;
    A.has_target = 1;
    app_set_view(V_SPACE);
    space_place_near(&A.target);
}

/* ---------------- places: galaxies and superclusters passed ---------------- */
place_t places[MAX_PLACES];
int nplaces;

static int place_find(uint32_t useed, int x, int y, int z, int gal) {
    for (int i = nplaces - 1; i >= 0; i--) {
        place_t *p = &places[i];
        if (p->useed == useed && p->scx == x && p->scy == y && p->scz == z && p->gal == gal) return i;
    }
    return -1;
}

static void place_line(char *l) {
    unsigned u, g; int x, y, z, gal;
    if (nplaces >= MAX_PLACES || sscanf(l, "%u %d %d %d %d %u", &u, &x, &y, &z, &gal, &g) != 6) return;
    if (place_find(u, x, y, z, gal) >= 0) return;
    place_t *p = &places[nplaces++];
    p->useed = u; p->gseed = g; p->scx = (int16_t)x; p->scy = (int16_t)y; p->scz = (int16_t)z; p->gal = (int16_t)gal;
}

static void place_write(void *f, const place_t *p) {
    char b[80];
    snprintf(b, sizeof b, "%u %d %d %d %d %u\n", (unsigned)p->useed, p->scx, p->scy, p->scz, p->gal, (unsigned)p->gseed);
    write_str(f, b);
}

void place_pass(int gal) {
    static uint32_t last_u[2]; static int last_x[2] = { 1 << 30, 1 << 30 }, last_y[2], last_z[2], last_g[2];
    int c = gal >= 0;                          /* galaxies and superclusters each remember the last one */
    if (last_u[c] == universe_seed && last_x[c] == sc_x && last_y[c] == sc_y && last_z[c] == sc_z && last_g[c] == gal) return;
    last_u[c] = universe_seed; last_x[c] = sc_x; last_y[c] = sc_y; last_z[c] = sc_z; last_g[c] = gal;
    if (place_find(universe_seed, sc_x, sc_y, sc_z, gal) >= 0) return;
    if (nplaces >= MAX_PLACES) { memmove(places, places + 1, sizeof places[0] * (MAX_PLACES - 1)); nplaces--; }
    place_t *p = &places[nplaces++];
    p->useed = universe_seed; p->scx = sc_x; p->scy = sc_y; p->scz = sc_z; p->gal = (int16_t)gal;
    p->gseed = gal >= 0 ? gal_seed(gal) : 0;
    void *f = plat_fopen("places.txt", 2);
    if (f) { place_write(f, p); plat_fclose(f); }
    if (A.cam.speed > 0) {
        if (gal >= 0) toast("Logged: the %s galaxy (%s)", gal_name(gal), morph_name(gal_morph(gal)));
        else toast("Logged: the %s supercluster", sc_name(sc_x, sc_y, sc_z));
    }
}

const char *place_name(const place_t *p) {
    static char b[48];
    if (p->useed != universe_seed) snprintf(b, sizeof b, "%s (seed %u)", p->gal >= 0 ? "A galaxy" : "A supercluster", (unsigned)p->useed);
    else if (p->gal < 0) snprintf(b, sizeof b, "%s supercluster", sc_name(p->scx, p->scy, p->scz));
    else snprintf(b, sizeof b, "%s galaxy", gal_name_seed(p->gseed));
    return b;
}

const char *place_kind(const place_t *p) {
    if (p->useed != universe_seed) return "";
    if (p->gal < 0) return sc_morph_name(sc_morph(p->scx, p->scy, p->scz));
    return morph_name(gal_morph_seed(p->gseed));
}

void place_go(int i) {
    place_t *p = &places[i];
    if (p->useed != universe_seed) universe_init(p->useed, S.ngal);
    if (p->gal < 0) { sc_jump(p->scx, p->scy, p->scz); app_set_view(V_SPACE); return; }
    if (p->gal >= ngal) { toast("That galaxy is beyond the galaxy count setting"); return; }
    if (p->scx != sc_x || p->scy != sc_y || p->scz != sc_z) { sc_enter(p->scx, p->scy, p->scz); cur_gal = -1; }
    universe_jump(p->gal);
    app_set_view(V_SPACE);
}

void place_del(int i) {
    if (i < 0 || i >= nplaces) return;
    memmove(&places[i], &places[i + 1], sizeof places[0] * (nplaces - i - 1));
    nplaces--;
    void *f = plat_fopen("places.txt", 1);
    if (!f) { toast("Could not save: removed until you quit"); return; }
    for (int k = 0; k < nplaces; k++) place_write(f, &places[k]);
    toast(plat_fclose(f) ? "Place deleted" : "Could not update places.txt");
}

/* ---------------- bookmarks ---------------- */
static void bm_line(char *l) {
    bookmark_t b;
    unsigned u; int g, cx = 0, cy = 0, cz = 0;
    if (l[0] == 'S' && l[1] == ' ') {                   /* "S x y z": the supercluster */
        if (sscanf(l + 2, "%d %d %d", &cx, &cy, &cz) != 3) return;
        l = (char *)after_fields(l, 4);
    }
    if (nbm >= MAX_BM || sscanf(l, "%u %d %lf %lf %lf", &u, &g, &b.x, &b.y, &b.z) != 5) return;
    b.useed = u; b.gal = g;
    b.scx = (int16_t)cx; b.scy = (int16_t)cy; b.scz = (int16_t)cz;
    snprintf(b.name, sizeof b.name, "%s", after_fields(l, 5));
    bms[nbm++] = b;
}

static int bms_save(void) {
    void *f = plat_fopen("bookmarks.txt", 1);
    if (!f) return 0;
    char b[128];
    for (int i = 0; i < nbm; i++) {
        snprintf(b, sizeof b, "S %d %d %d %u %d %.4f %.4f %.4f %s\n", bms[i].scx, bms[i].scy, bms[i].scz,
                 (unsigned)bms[i].useed, bms[i].gal, bms[i].x, bms[i].y, bms[i].z, bms[i].name);
        write_str(f, b);
    }
    return plat_fclose(f);
}

void bookmark_add(const char *name) {
    if (nbm >= MAX_BM) { toast("Bookmarks full (%d)", MAX_BM); return; }
    bookmark_t *b = &bms[nbm++];
    b->useed = universe_seed; b->gal = cur_gal;
    b->scx = sc_x; b->scy = sc_y; b->scz = sc_z;
    b->x = A.cam.px; b->y = A.cam.py; b->z = A.cam.pz;
    snprintf(b->name, sizeof b->name, "%s", name);
    toast(bms_save() ? "Bookmarked: %s" : "Could not save the bookmark", b->name);
}

void bookmark_del(int i) {
    if (i < 0 || i >= nbm) return;
    memmove(&bms[i], &bms[i + 1], sizeof bms[0] * (nbm - i - 1));
    nbm--;
    bms_save();
}

void bookmark_go(int i) {
    bookmark_t *b = &bms[i];
    if (b->useed != universe_seed) universe_init(b->useed, S.ngal);
    if (b->gal >= ngal) { toast("That galaxy is beyond the galaxy count setting"); return; }
    if (b->scx != sc_x || b->scy != sc_y || b->scz != sc_z) { sc_enter(b->scx, b->scy, b->scz); cur_gal = -1; }
    if (b->gal != cur_gal && b->gal >= 0) galaxy_enter(b->gal);
    A.cam.px = b->x; A.cam.py = b->y; A.cam.pz = b->z;
    A.cam.speed = 0;
    A.has_target = 0; A.autopilot = 0;
    app_set_view(V_SPACE);
}

/* ---------------- where you were (Continue) ---------------- */
void resume_save(void) {
    void *f = plat_fopen("resume.txt", 1);
    if (!f) return;
    char b[512];
    camera_t *c = &A.cam;
    snprintf(b, sizeof b, "%u %d %d %d %d %.17g %.17g %.17g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.17g\n",
             (unsigned)universe_seed, cur_gal, sc_x, sc_y, sc_z, c->px, c->py, c->pz,
             c->fw[0], c->fw[1], c->fw[2], c->up[0], c->up[1], c->up[2], c->rt[0], c->rt[1], c->rt[2], c->speed);
    write_str(f, b);
    plat_fclose(f);
}

int resume_load(void) {
    void *f = plat_fopen("resume.txt", 0);
    if (!f) return 0;
    char b[512];
    int n = plat_fread(f, b, sizeof b - 1);
    plat_fclose(f);
    if (n <= 0) return 0;
    b[n] = 0;
    unsigned us; int g, x, y, z;
    camera_t c;
    if (sscanf(b, "%u %d %d %d %d %lf %lf %lf %f %f %f %f %f %f %f %f %f %lf", &us, &g, &x, &y, &z, &c.px, &c.py, &c.pz,
               &c.fw[0], &c.fw[1], &c.fw[2], &c.up[0], &c.up[1], &c.up[2], &c.rt[0], &c.rt[1], &c.rt[2], &c.speed) != 18)
        return 0;
    if (us != universe_seed) universe_init(us, S.ngal);
    if (x != sc_x || y != sc_y || z != sc_z) { sc_enter(x, y, z); cur_gal = -1; }
    if (g >= 0 && g < ngal && g != cur_gal) galaxy_enter(g);
    A.cam = c;
    A.cam.speed = 0;
    A.has_target = 0; A.autopilot = 0;
    app_set_view(V_SPACE);
    return 1;
}

/* ---------------- startup ---------------- */
void store_load(void) {
    name_hook = lookup_name;
    if (!plat_fs_ready()) return;
    read_lines("settings.txt", set_line);
    settings_apply();
    read_lines("controls.txt", keys_load_line);
    keys_loaded();
    read_lines("names.txt", name_line);
    read_lines("bookmarks.txt", bm_line);
    read_lines("log.txt", log_line);
    read_lines("places.txt", place_line);
}

/* ---------------- screenshots ---------------- */
static int shot_next = 1;

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

void screenshot(void) {
    if (!plat_fs_ready()) { toast("Could not save the screenshot"); return; }
    char fn[24];
    for (;; shot_next++) {                     /* the first free number */
        snprintf(fn, sizeof fn, "shot_%03d.bmp", shot_next);
        void *t = plat_fopen(fn, 0);
        if (!t) break;
        plat_fclose(t);
        if (shot_next > 9999) { toast("Too many screenshots"); return; }
    }
    void *f = plat_fopen(fn, 1);
    if (!f) { toast("Could not write %s", fn); return; }
    uint8_t h[54] = { 'B', 'M' };
    uint32_t row = (uint32_t)scr_w * 3, size = row * scr_h;
    le32(h + 2, 54 + size); le32(h + 10, 54); le32(h + 14, 40);
    le32(h + 18, scr_w); le32(h + 22, scr_h);
    h[26] = 1; h[28] = 24;
    le32(h + 34, size); le32(h + 38, 2835); le32(h + 42, 2835);
    int ok = plat_fwrite(f, h, 54) == 54;
    uint8_t *line = malloc((size_t)scr_w * 3);
    for (int y = scr_h - 1; y >= 0 && ok; y--) {          /* BMP rows go bottom up, as B G R */
        const uint16_t *p = &fb[y * scr_w];
        for (int x = 0; x < scr_w; x++) {
            uint16_t c = p[x];
            int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            line[x * 3] = (uint8_t)(b * 255 / 31);
            line[x * 3 + 1] = (uint8_t)(g * 255 / 63);
            line[x * 3 + 2] = (uint8_t)(r * 255 / 31);
        }
        ok = plat_fwrite(f, line, (int)row) == (int)row;
    }
    ok = plat_fclose(f) && ok;
    if (ok) toast("Saved data/%s", fn);
    else toast("Screenshot failed");
    shot_next++;
}

/* jump to another galaxy, at the usual starting point in its disc */
void sc_jump(int x, int y, int z) {
    sc_enter(x, y, z);
    cur_gal = -1;
    universe_jump(0);
    toast("%s supercluster", sc_name(x, y, z));
}

void universe_jump(int g) {
    galaxy_enter(g);
    A.cam.px = 26000.0; A.cam.py = 20.0; A.cam.pz = 300.0;
    A.cam.fw[0] = -1; A.cam.fw[1] = 0; A.cam.fw[2] = 0;
    A.cam.up[0] = 0;  A.cam.up[1] = 1; A.cam.up[2] = 0;
    A.cam.rt[0] = 0;  A.cam.rt[1] = 0; A.cam.rt[2] = 1;
    A.cam.speed = 0;
    A.has_target = 0; A.autopilot = 0;
    if (cur_gal == g) toast("%s galaxy", gal_name(g));
}

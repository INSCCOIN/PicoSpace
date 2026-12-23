/* Orrery of the system being visited: Keplerian orbits in real time. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "keys.h"
#include "platform.h"

static const double WARP[] = { 0, 1.0 / 86400, 1.0 / 1440, 1.0 / 24, 1, 7, 30, 365.25, 3652.5 };
static const char *const WARP_NAME[] = { "paused", "real time", "1 min/s", "1 hour/s", "1 day/s",
                                         "1 week/s", "1 month/s", "1 year/s", "10 years/s" };
#define NWARP 9
static int saved_warp = 4;

double warp_days_per_s(void) { return WARP[A.warp]; }
const char *warp_name(void) { return WARP_NAME[A.warp]; }

static float sys_extent(void) {
    float m = 0;
    for (int i = 0; i < A.sys.n; i++) {
        float apo = A.sys.p[i].a * (1 + A.sys.p[i].e);
        if (apo > m) m = apo;
    }
    if (m == 0 && A.star.binary && A.star.c_sep < 300) m = A.star.c_sep;
    if (m == 0) m = A.sys.hz_out > 0.05f ? A.sys.hz_out * 1.5f : 0.05f;
    return m;
}

void system_enter(const star_t *s) {
    if (s != &A.star) A.star = *s;
    system_gen(&A.star, &A.sys);
    A.sel = 0;
    A.az = 0.3f;
    A.el = 1.05f;
    A.zoom = 135.0f / sys_extent();
    A.help = 0;
    log_visit(&A.star, &A.sys);
}

static void rename_done(const char *s) {
    name_set(&A.star, A.sel, s);
    star_gen(&A.star, A.star.sx, A.star.sy, A.star.sz, A.star.idx);
    system_gen(&A.star, &A.sys);
    if (A.has_target && A.tkind == T_STAR && A.target.seed == A.star.seed) A.target = A.star;
    toast(s[0] ? "Named %s" : "Name reset", s);
}

static void bookmark_done(const char *s) {
    /* the place just outside this star, where ESC would leave you */
    double px = A.cam.px, py = A.cam.py, pz = A.cam.pz;
    space_place_near(&A.star);
    bookmark_add(s[0] ? s : A.star.name);
    A.cam.px = px; A.cam.py = py; A.cam.pz = pz;
}

static float bx[24], by[24];                 /* where the star (0) and planets are on screen, UI px */
static uint32_t sclick_t;

static void proj(const float *p, float *sx, float *sy) {
    float ca = cosf(A.az), sa = sinf(A.az);
    float X = p[0] * ca - p[1] * sa, Y = p[0] * sa + p[1] * ca;
    *sx = CX + X * A.zoom;
    *sy = CY - 10 - (p[2] * cosf(A.el) + Y * sinf(A.el)) * A.zoom;
}

static void focus_selected(void) {
    if (A.sel == 0) { A.zoom = 135.0f / sys_extent(); return; }
    planet_t *p = &A.sys.p[A.sel - 1];
    A.zoom = 120.0f / (p->a * (1 + p->e));
}

void system_key(int k) {
    int n = A.sys.n + 1;
    switch (k) {
    case K_LEFT:  A.sel = (A.sel + n - 1) % n; break;
    case K_RIGHT: A.sel = (A.sel + 1) % n; break;
    case '-': case '_': if (A.warp > 1) A.warp--; break;
    case '+': case '=': if (A.warp < NWARP - 1) A.warp++; if (A.warp == 0) A.warp = 1; break;
    case ' ':
        if (A.warp) { saved_warp = A.warp; A.warp = 0; } else A.warp = saved_warp;
        break;
    case 'c': focus_selected(); break;
    case K_ENTER: app_set_view(V_BODY); break;
    case K_CLICK: {                                  /* click a body to select it, twice to view it */
        int x, y, best = -1;
        float bd = 14.0f * 14.0f;
        plat_mouse(&x, &y);
        for (int i = 0; i <= A.sys.n && i < 24; i++) {
            float ex = bx[i] - (float)x / ui_s, ey = by[i] - (float)y / ui_s;
            if (ex * ex + ey * ey < bd) { bd = ex * ex + ey * ey; best = i; }
        }
        if (best < 0) break;
        uint32_t now = plat_ms();
        if (best == A.sel && now - sclick_t < 400) app_set_view(V_BODY);
        A.sel = best; sclick_t = now;
        break;
    }
    case K_ESC:
        space_place_near(&A.star);
        A.has_target = 1;
        A.target = A.star;
        app_set_view(V_SPACE);
        break;
    case 'g': app_set_view(V_MAP); break;
    case 'j': app_set_view(V_JOURNAL); break;
    case 'n':
        ui_input(A.sel ? "Name this planet" : "Name this star", A.sel ? A.sys.p[A.sel - 1].name : A.star.name,
                 rename_done);
        break;
    case 'b': ui_input("Bookmark this system as", A.star.name, bookmark_done); break;
    default: break;
    }
}

static void draw_ring(float r, int cr, int cg, int cb, int dotted) {
    float last[2] = { 0, 0 };
    for (int i = 0; i <= 96; i++) {
        float a = i * (6.2831853f / 96), p[3] = { r * cosf(a), r * sinf(a), 0 }, sx, sy;
        proj(p, &sx, &sy);
        if (i > 0 && (!dotted || (i & 1))) gfx_line_add((int)last[0], (int)last[1], (int)sx, (int)sy, cr, cg, cb);
        last[0] = sx; last[1] = sy;
    }
}

static void draw_orbit(const planet_t *p, int bright) {
    float last[2] = { 0, 0 };
    uint8_t r, g, b;
    planet_color(p, &r, &g, &b);
    int k = bright ? 2 : 6;
    for (int i = 0; i <= 96; i++) {
        float pt[3], sx, sy;
        orbit_point(p, i * (6.2831853f / 96), pt);
        proj(pt, &sx, &sy);
        if (i > 0) gfx_line_add((int)last[0], (int)last[1], (int)sx, (int)sy, r / k, g / k, b / k);
        last[0] = sx; last[1] = sy;
    }
}

static void star_glow(float sx, float sy, float radius_rsun, int r, int g, int b, int kind) {
    float rp = radius_rsun * 0.00465f * A.zoom;          /* true size in pixels */
    if (kind == SK_BH) {
        gfx_circle((int)sx, (int)sy, 3, rgb565(120, 80, 180));
        return;
    }
    float glow = 2.5f + (rp > 2 ? rp : 0);
    if (glow > 90) glow = 90;
    gfx_glow(sx, sy, glow, r, g, b);
    if (rp >= 1.5f) gfx_disc((int)sx, (int)sy, (int)rp > 150 ? 150 : (int)rp, rgb565(r, g, b));
}

static void draw_panel(void) {
    char buf[32];
    gfx_shade(0, 0, SCR_W, 27);
    gfx_textf(3, 2, C_ACCENT, "%s", A.star.name);
    gfx_textf(3 + FONT_W * 19, 2, C_TEXT, "%s", A.star.spec);
    gfx_textf(SCR_W - 3 - FONT_W * 11, 2, C_DIM, "%2d planet%s", A.sys.n, A.sys.n == 1 ? " " : "s");
    double yr = A.t_days / 365.25;
    gfx_textf(3, 14, C_DIM, "T+%.2f yr", yr);
    gfx_textf(SCR_W - 3 - FONT_W * (int)(strlen(warp_name()) + 5), 14, A.warp ? C_DIM : C_WARN, "time %s", warp_name());

    gfx_shade(0, SCR_H - 52, SCR_W, 52);
    int y = SCR_H - 50;
    if (A.sel == 0) {
        star_t *s = &A.star;
        gfx_textf(3, y, C_TEXT, "%s, %s", star_kind_name(s->kind), s->spec);
        gfx_textf(3, y + 12, C_DIM, "%.3g Msun  %.3g Rsun  %.3g Lsun  %.0f K", s->mass, s->radius, s->lum, s->temp);
        if (s->binary) gfx_textf(3, y + 24, C_DIM, "Companion %s at %.3g AU", s->c_spec, s->c_sep);
        else if (s->lum > 0) gfx_textf(3, y + 24, C_GOOD, "Habitable zone %.2f - %.2f AU", A.sys.hz_in, A.sys.hz_out);
    } else {
        planet_t *p = &A.sys.p[A.sel - 1];
        gfx_textf(3, y, C_ACCENT, "%s", p->name);
        gfx_textf(SCR_W - 3 - FONT_W * (int)strlen(planet_type_name(p)), y, C_TEXT, "%s", planet_type_name(p));
        if (p->period < 2000) snprintf(buf, sizeof buf, "%.1f d", p->period);
        else snprintf(buf, sizeof buf, "%.1f yr", p->period / 365.25f);
        gfx_textf(3, y + 12, C_DIM, "a %.3g AU  e %.2f  period %s", p->a, p->e, buf);
        if (p->mass > 30) gfx_textf(3, y + 24, C_DIM, "%.2f Mjup  %.0f K", p->mass / 317.8f, p->tsurf);
        else gfx_textf(3, y + 24, C_DIM, "%.2f Mearth  %.0f K  ESI %.2f", p->mass, p->tsurf, planet_esi(p));
        if (p->life) gfx_text(SCR_W - 3 - FONT_W * 10, y + 24, "Biosphere", C_GOOD);
    }
    gfx_text(3, SCR_H - 13, key_text("{left}/{right} select  {go} view  Esc leave"), C_DIM);
    hud_hint(SCR_H - 13, "{help} help", C_DIM);
}

static const char *const HELP[] = {
    "STAR SYSTEM",
    "{left} / {right}\tselect star or planet",
    "{up} / {down}\tzoom",
    "{centre}\tfit the selection",
    "{roll_left} / {roll_right}\trotate",
    "W / S\ttilt",
    "{time_slow} / {time_fast}\ttime slower / faster",
    "{stop}\tpause time",
    "{go} / Enter\tclose-up of selection",
    "{name} / {bookmark}\tname it / bookmark",
    "{journal} / {map}\tjournal / galaxy map",
    "Esc\tback to free flight",
    NULL
};

void system_frame(void) {
    float dt = A.dt;
    {   /* mouse: wheel zooms, right-drag turns and tilts */
        int dx, dy, b = plat_mouse(NULL, NULL);
        plat_mouse_delta(&dx, &dy);
        int w = plat_wheel();
        if (w) A.zoom *= powf(1.25f, (float)w);
        if (b & 2) {
            A.az += dx * 0.006f;
            A.el -= dy * 0.006f;
            if (A.el > 1.5707f) A.el = 1.5707f;
            if (A.el < 0.05f) A.el = 0.05f;
        }
    }
    if (plat_held(K_UP)) A.zoom *= powf(2.5f, dt * dpad(K_UP));
    if (plat_held(K_DOWN)) A.zoom /= powf(2.5f, dt * dpad(K_DOWN));
    if (A.zoom < 1e-3f) A.zoom = 1e-3f;
    if (A.zoom > 1e6f) A.zoom = 1e6f;
    if (plat_held('q')) A.az -= 1.2f * dt;
    if (plat_held('e')) A.az += 1.2f * dt;
    if (plat_held('w')) { A.el += 1.0f * dt; if (A.el > 1.5707f) A.el = 1.5707f; }
    if (plat_held('s')) { A.el -= 1.0f * dt; if (A.el < 0.05f) A.el = 0.05f; }
    A.t_days += WARP[A.warp] * dt;

    gfx_clear(C_BLACK);
    /* a few background stars so the view does not feel empty */
    for (int i = 0; i < 160; i++) {
        uint32_t h = (uint32_t)(i * 2654435761u) ^ (uint32_t)A.star.seed;
        int b = 20 + (h >> 24) % 50;
        gfx_add((h & 0xFFFF) % SCR_W, ((h >> 12) & 0xFFFF) % SCR_H, b, b, b + 10);
    }
    if (A.star.lum > 0) {
        draw_ring(A.sys.hz_in, 0, 40, 10, 1);
        draw_ring(A.sys.hz_out, 0, 40, 10, 1);
    }
    for (int i = 0; i < A.sys.n; i++) draw_orbit(&A.sys.p[i], A.sel == i + 1);

    float o[3] = { 0, 0, 0 }, sx, sy;
    proj(o, &sx, &sy);
    star_glow(sx, sy, A.star.radius, A.star.r, A.star.g, A.star.b, A.star.kind);
    if (A.sel == 0) gfx_circle((int)sx, (int)sy, 9, C_ACCENT);
    bx[0] = sx; by[0] = sy;

    if (A.star.binary) {
        float P = 365.25f * sqrtf(A.star.c_sep * A.star.c_sep * A.star.c_sep / (A.star.mass + A.star.c_mass));
        float ang = (float)fmod(A.t_days / P, 1.0) * 6.2831853f;
        float c[3] = { A.star.c_sep * cosf(ang), A.star.c_sep * sinf(ang), 0 };
        draw_ring(A.star.c_sep, 25, 25, 30, 1);
        proj(c, &sx, &sy);
        star_glow(sx, sy, A.star.c_radius, A.star.cr, A.star.cg, A.star.cb, A.star.c_kind);
    }

    for (int i = 0; i < A.sys.n; i++) {
        planet_t *p = &A.sys.p[i];
        float pos[3];
        planet_pos(p, A.t_days, pos);
        proj(pos, &sx, &sy);
        if (i + 1 < 24) { bx[i + 1] = sx; by[i + 1] = sy; }
        uint8_t r, g, b;
        planet_color(p, &r, &g, &b);
        int rad = p->radius > 6 ? 3 : p->radius > 2 ? 2 : 1;
        gfx_disc((int)sx, (int)sy, rad, rgb565(r, g, b));
        if (A.sel == i + 1) {
            gfx_circle((int)sx, (int)sy, rad + 4, C_ACCENT);
            gfx_textf((int)sx + 8, (int)sy - 6, C_ACCENT, "%c", 'b' + i);
        } else if (p->a * A.zoom > 12) {
            gfx_textf((int)sx + 5, (int)sy - 6, C_DIM, "%c", 'b' + i);
        }
    }
    draw_panel();
    if (A.help) hud_help(HELP);
}

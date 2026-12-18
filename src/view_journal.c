/* The journal: your bookmarks, the systems you have discovered and the
 * galaxies and superclusters you have passed, all saved to disk. */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "gfx.h"
#include "platform.h"

static int tab, sel, top;
#define ROWS 18

static int count(void) { return tab == 2 ? nplaces : tab ? nlog : nbm; }
static int tab_x[4];                              /* where each tab starts, in UI pixels */

void journal_enter(void) {
    if (sel >= count()) sel = count() ? count() - 1 : 0;
}

void journal_key(int k) {
    int n = count();
    switch (k) {
    case K_RIGHT: case K_TAB: tab = (tab + 1) % 3; sel = top = 0; break;
    case K_LEFT: tab = (tab + 2) % 3; sel = top = 0; break;
    case K_CLICK: {                                  /* click a row to select it, twice to go there */
        static uint32_t t;
        int x, y;
        plat_mouse(&x, &y);
        y /= ui_s;
        if (y < 18) {
            int ux = x / ui_s;
            for (int t = 0; t < 3; t++) if (ux >= tab_x[t] && ux < tab_x[t + 1]) { tab = t; sel = top = 0; }
            break;
        }
        int r = (y - 21) / 14;
        if (r < 0 || r >= ROWS || top + r >= n) break;
        uint32_t now = plat_ms();
        if (top + r == sel && now - t < 400) journal_key(K_ENTER);
        sel = top + r; t = now;
        break;
    }
    case K_UP: if (sel > 0) sel--; break;
    case K_DOWN: if (sel < n - 1) sel++; break;
    case K_ENTER:
        if (!n) break;
        if (tab == 2) place_go(nplaces - 1 - sel);       /* newest first */
        else if (tab) log_go(nlog - 1 - sel);
        else bookmark_go(sel);
        break;
    case 'd': case K_BS:
        if (!n) break;
        if (tab == 2) { place_del(nplaces - 1 - sel); if (sel >= nplaces && sel) sel--; }
        else if (tab) { log_del(nlog - 1 - sel); if (sel >= nlog && sel) sel--; }
        else { bookmark_del(sel); if (sel >= nbm && sel) sel--; toast("Bookmark deleted"); }
        break;
    case K_ESC: case 'j': app_set_view(V_SPACE); break;
    default: break;
    }
    if (sel < top) top = sel;
    if (sel >= top + ROWS) top = sel - ROWS + 1;
}

static const char *const HELP[] = {
    "JOURNAL",
    "Left/Right  bookmarks / discoveries / places",
    "Up/Down     choose",
    "ENTER       go there",
    "D           delete the selected entry",
    "ESC / J     back to free flight",
    "In flight: B bookmarks the place,",
    "N names the targeted star; in a system",
    "N names the selected star or planet.",
    NULL
};

void journal_frame(void) {
    gfx_clear(C_BLACK);
    gfx_shade(0, 0, SCR_W, 15);
    gfx_text(3, 2, "JOURNAL", C_ACCENT);
    static const char *const TABS[3] = { " Bookmarks ", " Discoveries ", " Places " };
    int x = 70;
    for (int t = 0; t < 3; t++) {
        tab_x[t] = x;
        int w = gfx_text(x, 2, TABS[t], t == tab ? C_TEXT : C_DIM);
        if (t == tab) gfx_line(x, 14, x + w, 14, C_ACCENT);
        x += w + 8;
    }
    tab_x[3] = x;

    int n = count();
    if (!n) {
        gfx_text(12, 40, tab == 2 ? "No places yet: fly past a galaxy." : tab ? "No discoveries yet: visit a star system." : "No bookmarks yet: press B in flight.",
                 C_DIM);
        if (!plat_fs_ready()) gfx_text(12, 56, "The data folder cannot be written: nothing will be kept.", C_WARN);
    }
    char b[48];
    for (int r = 0; r < ROWS && top + r < n; r++) {
        int i = top + r, y = 22 + r * 14;
        if (i == sel) gfx_fill(0, y - 1, SCR_W, 13, rgb565(25, 45, 70));
        if (tab == 2) {
            place_t *p = &places[nplaces - 1 - i];
            gfx_textf(6, y, i == sel ? C_TEXT : C_DIM, "%4d %s", nplaces - i, place_name(p));
            snprintf(b, sizeof b, "%s %s", place_kind(p), p->gal < 0 ? "supercluster" : "galaxy");
            gfx_text(SCR_W - 6 - FONT_W * (int)strlen(b), y, b, p->gal < 0 ? rgb565(150, 130, 190) : C_DIM);
        } else if (tab) {
            entry_t *e = &logs[nlog - 1 - i];
            const char *gname = gal_name_seed(e->gseed);
            gfx_textf(6, y, i == sel ? C_TEXT : C_DIM, "%3d %s", nlog_total - i, e->name);
            gfx_text(SCR_W - 6 - FONT_W * (int)strlen(gname), y, gname, C_DIM);
        } else {
            bookmark_t *m = &bms[i];
            gfx_textf(6, y, i == sel ? C_TEXT : C_DIM, "%s", m->name);
            const char *gname = m->useed != universe_seed ? "other seed"
                              : m->scx != sc_x || m->scy != sc_y || m->scz != sc_z ? sc_name(m->scx, m->scy, m->scz)
                              : m->gal >= 0 && m->gal < ngal ? gal_name(m->gal) : "?";
            snprintf(b, sizeof b, "%s", gname);
            gfx_text(SCR_W - 6 - FONT_W * (int)strlen(b), y, b, C_DIM);
        }
    }
    gfx_shade(0, SCR_H - 15, SCR_W, 15);
    if (tab == 2) {
        int ng = 0;
        for (int k = 0; k < nplaces; k++) ng += places[k].gal >= 0;
        gfx_textf(3, SCR_H - 13, C_DIM, "%d galaxies, %d superclusters passed", ng, nplaces - ng);
    } else gfx_textf(3, SCR_H - 13, C_DIM, tab ? "%d systems discovered" : "%d bookmarks", tab ? nlog_total : nbm);
    gfx_text(SCR_W - 3 - FONT_W * 22, SCR_H - 13, "ENTER go  ESC back  H", C_DIM);
    if (A.help) hud_help(HELP);
}

/* Application state shared by the four views. */
#pragma once
#include <stdint.h>
#include "universe.h"
#include "system.h"
#include "deepsky.h"

enum { V_SPACE, V_SYSTEM, V_BODY, V_MAP, V_JOURNAL };
enum { T_STAR, T_DSO, T_GALAXY, T_PLANET };

/* One block of RAM shared by whichever view is active (the device has 520 KB). */
#define ARENA_BYTES (64 * 1024 * 1024)       /* no memory cap on the PC */
extern uint8_t arena[ARENA_BYTES];

typedef struct {
    double px, py, pz;             /* position, ly */
    float  rt[3], up[3], fw[3];    /* orientation */
    double speed;                  /* ly per second */
} camera_t;

typedef struct {
    int view;
    float dt;                      /* seconds since last frame */
    float fps;
    int help;
    int perf;                      /* timing overlay */
    int overlay;                   /* a menu, toast or box is over the view (now or last frame) */
    camera_t cam;

    /* space view: the target, a star, deep-sky object or galaxy */
    int has_target, autopilot, tkind;
    star_t target;
    dso_t tdso;
    int tgal;
    int tplan;                     /* T_PLANET: its index in the nearby system */
    int body_ret;                  /* the close-up was opened from free flight */

    /* the system being visited */
    star_t star;
    system_t sys;
    int sel;                       /* 0 = star, 1.. = planets */
    double t_days;
    int warp;                      /* index into the warp table */
    float zoom, az, el;

    /* galaxy map */
    double mx, mz;
    float mzoom;
    float myaw, mtilt;             /* map rotation and tilt, radians */
} app_t;

extern app_t A;

/* settings, kept in PicoSpace/settings.txt (F10) */
typedef struct {
    uint32_t seed;                 /* universe seed */
    int fov;                       /* degrees */
    int bright;                    /* star brightness, quarter magnitudes -8..8 */
    int glow;                      /* Milky Way glow, percent */
    int hud, fps, dso, anim, autoenter;
    int ngal;                      /* galaxies in the universe: 48..512 */
    int pulsar;                    /* pulsars flash (off: they shine steadily) */
    int gnames;                    /* galaxy names on the map */
    int msens, minvert;            /* mouse look: percent, invert Y */
    int uiscale;                   /* 0 auto, 1..4 */
    int fullscreen, crosshair;
} settings_t;
extern settings_t S;
extern float focal;                /* from the field of view */
void settings_apply(void);
int  settings_save(void);

/* saved to disk: bookmarks, names, the discovery log, screenshots */
typedef struct {
    uint32_t useed; int gal;
    int16_t scx, scy, scz;         /* its supercluster */
    double x, y, z;
    char name[24];
} bookmark_t;
typedef struct {
    uint32_t gseed; int32_t sx, sy, sz; int16_t idx, body;
    int16_t scx, scy, scz;         /* the discovery's supercluster */
    char name[24];
} entry_t;                         /* a discovery (body 0 star) or a user's name */
typedef struct {                   /* a galaxy or supercluster you have passed */
    uint32_t useed, gseed;         /* gseed 0: the supercluster itself */
    int16_t scx, scy, scz, gal;
} place_t;
#define MAX_PLACES 2000
extern place_t places[MAX_PLACES];
extern int nplaces;
void place_pass(int gal);          /* -1: the supercluster you are in */
void place_go(int i);
void place_del(int i);
const char *place_name(const place_t *p);
const char *place_kind(const place_t *p);
#define MAX_BM   64
#define MAX_LOG  100
extern bookmark_t bms[MAX_BM];
extern int nbm;
extern entry_t logs[MAX_LOG];
extern int nlog, nlog_total;
void store_load(void);
void bookmark_add(const char *name);
void bookmark_del(int i);
void bookmark_go(int i);
void log_visit(const star_t *s, const system_t *sys);  /* first visits go in the log */
void log_go(int i);
void log_del(int i);              /* from the journal and log.txt */
void name_set(const star_t *s, int body, const char *name);
void name_galaxy(int i, const char *name);          /* in the current supercluster */
void name_sc(int x, int y, int z, const char *name);
const char *gal_name_seed(uint32_t gseed);           /* by galaxy seed, any supercluster */
int  named_galaxies(int *out, int max);              /* named ones in this supercluster */
int  named_scs(int16_t *xyz, int max);               /* named superclusters: x,y,z triples */
void sc_jump(int x, int y, int z);                   /* to a supercluster's central galaxy */
void screenshot(void);
void toast(const char *fmt, ...);
void ui_input(const char *title, const char *init, void (*done)(const char *));
void universe_jump(int gal);
float dpad(int key);               /* an arrow's speed: slow when tapped, full when held */       /* to another galaxy, at its outskirts */

void app_init(uint32_t seed);
void app_frame(void);
void app_main_menu(void);          /* show the title menu (the interactive start) */
void app_quit(void);
int  app_modal(void);              /* a menu or box has the input */               /* save where you are and leave */
void resume_save(void);
int  resume_load(void);
void app_set_view(int v);

void space_enter(void);
void space_key(int k);
void space_frame(void);
void space_place_near(const star_t *s);   /* put the camera just outside a star */

void system_enter(const star_t *s);
void system_key(int k);
void system_frame(void);
double warp_days_per_s(void);
const char *warp_name(void);

void body_enter(void);
void body_key(int k);
void body_frame(void);
const uint16_t *planet_texture(const planet_t *p, int *w, int *h);   /* baked surface, for flight */

void map_enter(void);
void map_key(int k);
void map_frame(void);

void journal_enter(void);
void journal_key(int k);
void journal_frame(void);

void hud_help(const char *const *lines);
void hud_hint(int y, const char *s, uint16_t c);   /* right-aligned; {id} is a bound key */
void fmt_dist_ly(char *buf, int len, double ly);

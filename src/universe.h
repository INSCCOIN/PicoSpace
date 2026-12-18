/* The procedural galaxy: density model, sectors, stars and their physics.
 * Units: light-years for galactic positions, solar units for stars. The disc
 * lies in the X-Z plane, Y is height above it, the core is at the origin. */
#pragma once
#include <stdint.h>

#define SECTOR_LY      16.0
#define SECTOR_MAX     64          /* stars per sector at most */
#define GALAXY_RADIUS  50000.0

enum { SK_MS, SK_GIANT, SK_SUPERGIANT, SK_WD, SK_NS, SK_BH };

typedef struct {
    int32_t sx, sy, sz;
    int     idx;
    uint64_t seed;
    double  x, y, z;               /* galactic position, ly */
    float   mass, age, lum, radius, temp;   /* Msun, Gyr, Lsun, Rsun, K */
    uint8_t kind;
    uint8_t r, g, b;               /* apparent colour */
    char    spec[8];               /* "G2 V" */
    char    name[18];              /* proper name, or the catalogue id */
    char    cat[18];               /* catalogue id */
    /* companion star (0 = single) */
    uint8_t binary;
    float   c_mass, c_lum, c_radius, c_temp, c_sep;  /* c_sep in AU */
    uint8_t c_kind, cr, cg, cb;
    char    c_spec[8];
    /* variability (VAR_*); period in days */
    uint8_t var;
    float   var_period;
} star_t;

enum { VAR_NONE, VAR_CEPHEID, VAR_RRLYR, VAR_MIRA, VAR_ECLIPSE, VAR_PULSAR, VAR_FLARE };

/* cheap point used to draw the galaxy from afar */
typedef struct { int16_t x, y, z; uint16_t col; } gpoint_t;
#define NBG 40000                  /* galaxy sample points (10,000 on the PicoCalc) */
extern gpoint_t bg_pts[NBG];       /* positions in units of 2 ly */

extern uint32_t galaxy_seed;

void   galaxy_init(uint32_t seed);
double galaxy_density(double x, double y, double z);         /* stars per ly^3 */
int    sector_count(int32_t sx, int32_t sy, int32_t sz);
void   star_gen(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx);
void   star_gen_lite(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx);   /* physics only, no names */
const char *galaxy_region(double x, double y, double z);      /* "Kessa Arm" etc. */
const char *star_kind_name(int kind);
void   make_name(uint64_t seed, char *out, int len);
void   temp_color(float T, uint8_t *r, uint8_t *g, uint8_t *b);
float  galaxy_arm(double x, double z);                       /* 1 on a spiral arm, ~0 between */

/* variable stars: the change in log10 luminosity at phase t (0..1) */
float  var_dlog(int var, float t);
float  var_visual_period(const star_t *s);                   /* seconds, compressed for display */
const char *var_name(int var);

/* Name overrides chosen by the user: body 0 is the star, 1.. its planets.
 * Set by the app; returns NULL when the object keeps its generated name. */
extern const char *(*name_hook)(int32_t sx, int32_t sy, int32_t sz, int idx, int body);

/* ---------------- the universe: other galaxies ----------------
 * Positions are in ly in one frame shared by all galaxies; galaxy 0 sits at
 * the origin. Each galaxy has its own seed and its own local coordinates (the
 * camera's position is always local to the current galaxy). */
#define NGAL_MAX 4096              /* the most galaxies a supercluster can hold: every cell of its 16x16x16 grid */
#define GAL_UNIT 300.0             /* ly per unit of a stored galaxy position */
typedef struct { int16_t x, y, z; } galaxy_t;   /* 6 bytes, so 2048 fit in RAM */
static inline double gal_x(int i);
static inline double gal_y(int i);
static inline double gal_z(int i);
uint32_t gal_seed(int i);          /* its name and colour come from this */
const char *gal_name(int i);       /* your name for it, or "Unnamed" (store.c) */
void gal_color(int i, uint8_t *r, uint8_t *g, uint8_t *b);
void gal_color_seed(uint32_t seed, uint8_t *r, uint8_t *g, uint8_t *b);
uint32_t gal_seed_sc(uint32_t sc_seed, int i);   /* galaxy i of the supercluster with that seed */
extern galaxy_t gals[NGAL_MAX];
extern int ngal;                   /* galaxies in this universe, 48..2048 */
extern int cur_gal;
extern uint32_t universe_seed;
void universe_init(uint32_t useed, int count);                /* home supercluster, galaxy 0 */

/* ---------------- superclusters ----------------
 * The universe is a grid of 50 Mly cells, one supercluster in each, placed
 * at a random spot within 10 Mly of the cell's centre. A supercluster holds
 * the galaxies above (a cube ~19 Mly across); only the one you are in is
 * kept in memory. Supercluster (0,0,0) is home and is centred on 0,0,0. */
#define SC_CELL   50.0e6
#define SC_JITTER 20.0e6
extern int16_t sc_x, sc_y, sc_z;   /* the supercluster you are in */
extern uint32_t sc_seed;
uint32_t sc_seed_of(int x, int y, int z);
int sc_exists(int x, int y, int z);                  /* about a third of the cells are voids */
void sc_center(int x, int y, int z, double out[3]);
void sc_jitter(int x, int y, int z, float j[3]);      /* its offset from its cell centre, ly */   /* ly, in the universe frame */
void sc_enter(int x, int y, int z);
void sc_layout(int x, int y, int z, galaxy_t *out, int n);   /* its galaxies' places, without entering it */                  /* regenerates its galaxies; keeps cur_gal unset */
const char *sc_name(int x, int y, int z);            /* your name for it, or "Unnamed" (store.c) */
void galaxy_enter(int i);

/* galaxy shapes */
enum { GM_SPIRAL, GM_BARRED, GM_ELLIPTICAL, GM_LENTICULAR, GM_IRREGULAR, GM_RING, GM__N };
int  gal_morph_seed(uint32_t seed);
int  gal_morph(int i);                               /* of galaxy i in this supercluster */
const char *morph_name(int m);
extern int cur_morph;                                /* of the galaxy you are in */

/* supercluster shapes */
enum { SM_CLOUD, SM_WALL, SM_FILAMENT, SM_KNOTS, SM__N };
int  sc_morph(int x, int y, int z);
const char *sc_morph_name(int m);

static inline double gal_x(int i) { return gals[i].x * GAL_UNIT; }
static inline double gal_y(int i) { return gals[i].y * GAL_UNIT; }
static inline double gal_z(int i) { return gals[i].z * GAL_UNIT; }

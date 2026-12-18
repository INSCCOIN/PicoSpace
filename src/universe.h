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
} star_t;

/* cheap point used to draw the galaxy from afar */
typedef struct { int16_t x, y, z; uint16_t col; } gpoint_t;
#define NBG 10000
extern gpoint_t bg_pts[NBG];       /* positions in units of 2 ly */

extern uint32_t galaxy_seed;

void   galaxy_init(uint32_t seed);
double galaxy_density(double x, double y, double z);         /* stars per ly^3 */
int    sector_count(int32_t sx, int32_t sy, int32_t sz);
void   star_gen(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx);
void   star_gen_lite(star_t *s, int32_t sx, int32_t sy, int32_t sz, int idx);   /* physics only, no names */
const char *galaxy_region(double x, double y, double z);      /* "Kessa Arm" etc. */
const char *star_kind_name(int kind);
const char *galaxy_name(void);
void   make_name(uint64_t seed, char *out, int len);
void   temp_color(float T, uint8_t *r, uint8_t *g, uint8_t *b);

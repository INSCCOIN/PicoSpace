/* Planetary systems generated from a star. Units: AU, Earth masses/radii, days. */
#pragma once
#include <stdint.h>
#include "universe.h"

enum { PT_DWARF, PT_BARREN, PT_DESERT, PT_TERRAN, PT_OCEAN, PT_ICE, PT_LAVA, PT_VENUS,
       PT_CARBON, PT_IRON, PT_VOLCANIC,
       PT_ICEGIANT, PT_GASGIANT, PT_HOTJUP, PT__N };
enum { ATM_NONE, ATM_CO2, ATM_N2, ATM_N2O2, ATM_N2CH4, ATM_H2HE, ATM_STEAM };
enum { LIFE_NONE, LIFE_MICROBIAL, LIFE_COMPLEX };

#define MAXP 12

typedef struct {
    char    name[24];
    uint64_t seed;
    uint8_t type, atm, life, rings, moons_major, locked;
    uint16_t moons;
    float   a, e, inc, lan, argp, m0;     /* orbit: AU, radians */
    float   period;                       /* days */
    float   mass, radius;                 /* Earth units */
    float   teq, tsurf, pressure;         /* K, K, atm */
    float   water;                        /* surface water fraction 0..1 */
    float   day;                          /* hours */
    float   tilt;                         /* degrees */
} planet_t;

typedef struct {
    int n;
    float hz_in, hz_out, snow;            /* AU */
    planet_t p[MAXP];
} system_t;

void system_gen(const star_t *s, system_t *sys);
void planet_pos(const planet_t *p, double t_days, float out[3]);
void orbit_point(const planet_t *p, float E, float out[3]);
const char *planet_type_name(const planet_t *p);
const char *atm_name(int atm);
float planet_esi(const planet_t *p);
void planet_color(const planet_t *p, uint8_t *r, uint8_t *g, uint8_t *b);

/* the two band colours of a giant's atmosphere (0..1), one of several palettes per world */
void giant_palette(const planet_t *p, float a[3], float b[3]);
int  planet_variant(const planet_t *p, int n);    /* 0..n-1, a world's own colour scheme */

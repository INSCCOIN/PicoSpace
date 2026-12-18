/* Deep-sky objects: open clusters in the arms, globular clusters in the halo,
 * emission nebulae and planetary nebulae. All come from the galaxy seed. */
#pragma once
#include <stdint.h>

enum { DSO_OPEN, DSO_GLOB, DSO_EMIS, DSO_PN, DSO_REFL, DSO_SNR, DSO_DARK };

typedef struct {
    float x, y, z;                 /* galactic position, ly */
    float radius;                  /* ly */
    uint32_t seed;
    uint8_t type, r, g, b;
    uint8_t r2, g2, b2, shape;     /* a second colour, and a shape variant */
    uint16_t members;              /* stars drawn when close */
    float lum;                     /* total, Lsun: how it looks from afar */
} dso_t;

#define DSO_CELL 1000.0            /* ly; cells are columns through the disc */
#define NGLOB    150
extern dso_t globs[NGLOB];

void dso_init(uint32_t galaxy_seed);                 /* the globular clusters */
int  dso_cell(int32_t cx, int32_t cz, dso_t *out, int max);
void dso_name(const dso_t *d, char *out, int len);
const char *dso_type_name(int type);

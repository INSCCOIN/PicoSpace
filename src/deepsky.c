#include <math.h>
#include <stdio.h>
#include <string.h>
#include "deepsky.h"
#include "universe.h"
#include "rng.h"

dso_t globs[NGLOB];

const char *dso_type_name(int t) {
    switch (t) {
    case DSO_OPEN: return "Open cluster";
    case DSO_GLOB: return "Globular cluster";
    case DSO_EMIS: return "Emission nebula";
    default: return "Planetary nebula";
    }
}

void dso_name(const dso_t *d, char *out, int len) {
    char n[14];
    make_name(d->seed, n, 11);
    switch (d->type) {
    case DSO_OPEN: snprintf(out, len, "%s Cluster", n); break;
    case DSO_GLOB: snprintf(out, len, "%s Globular", n); break;
    case DSO_EMIS: snprintf(out, len, "%s Nebula", n); break;
    default: snprintf(out, len, "PN %s", n); break;
    }
}

void dso_init(uint32_t gseed) {
    rng_t r = { mix64(gseed * 31337ull + 5) };
    for (int i = 0; i < NGLOB; i++) {
        dso_t *d = &globs[i];
        float rr = 1500.0f - 9000.0f * logf(rng_f(&r) + 1e-6f);
        if (rr > 60000) rr = 60000;
        float ct = rng_range(&r, -1, 1), ph = rng_f(&r) * 6.2831853f, st = sqrtf(1 - ct * ct);
        d->x = rr * st * cosf(ph); d->y = rr * ct * 0.8f; d->z = rr * st * sinf(ph);
        d->radius = rng_range(&r, 40, 120);
        d->seed = (uint32_t)mix64(gseed + 0x6C0B00ull + i);
        d->type = DSO_GLOB;
        d->r = 255; d->g = (uint8_t)rng_range(&r, 205, 230); d->b = (uint8_t)rng_range(&r, 150, 185);
        d->members = 420;
        d->lum = rng_log(&r, 3e4f, 6e5f);
    }
}

static void add(dso_t *o, int *n, int max, int type, float x, float y, float z, rng_t *r) {
    if (*n >= max) return;
    dso_t *d = &o[(*n)++];
    d->x = x; d->y = y; d->z = z;
    d->type = (uint8_t)type;
    d->seed = rng_u32(r);
    switch (type) {
    case DSO_OPEN:
        d->radius = rng_log(r, 4, 25);
        d->r = 190; d->g = 210; d->b = 255;
        d->members = (uint16_t)rng_range(r, 50, 260);
        d->lum = d->members * rng_log(r, 5, 60);
        break;
    case DSO_EMIS:
        d->radius = rng_log(r, 20, 160);
        if (rng_f(r) < 0.75f) { d->r = 255; d->g = 80; d->b = 120; }      /* hydrogen alpha */
        else { d->r = 120; d->g = 220; d->b = 200; }                       /* oxygen III */
        d->members = (uint16_t)rng_range(r, 6, 30);
        d->lum = 2e4f * d->radius / 50;
        break;
    default:                                                                /* planetary */
        d->radius = rng_log(r, 0.3f, 2.0f);
        if (rng_f(r) < 0.6f) { d->r = 90; d->g = 240; d->b = 200; }
        else { d->r = 140; d->g = 170; d->b = 255; }
        d->members = 1;
        d->lum = rng_log(r, 300, 6000);
        break;
    }
}

int dso_cell(int32_t cx, int32_t cz, dso_t *out, int max) {
    float x0 = (float)(cx * DSO_CELL), z0 = (float)(cz * DSO_CELL);
    float mx = x0 + 500, mz = z0 + 500;
    float rr = sqrtf(mx * mx + mz * mz);
    if (rr > 47000) return 0;
    float rho = (float)galaxy_density(mx, 0, mz) / 0.004f;
    if (rho > 3) rho = 3;
    float arm = rr > 3000 ? galaxy_arm(mx, mz) : 0;
    rng_t r = { hash4(galaxy_seed, cx, 0x0D50, cz, -3) };
    int n = 0;
    int no = rng_poisson(&r, rho * 0.6f * (0.3f + 1.7f * arm) * (rr > 4000));
    int ne = rng_poisson(&r, rho * 0.5f * arm * arm * (rr > 4000));
    int np = rng_poisson(&r, rho * 0.25f);
    for (int i = 0; i < no; i++)
        add(out, &n, max, DSO_OPEN, x0 + rng_f(&r) * 1000, rng_normal(&r) * 150, z0 + rng_f(&r) * 1000, &r);
    for (int i = 0; i < ne; i++)
        add(out, &n, max, DSO_EMIS, x0 + rng_f(&r) * 1000, rng_normal(&r) * 90, z0 + rng_f(&r) * 1000, &r);
    for (int i = 0; i < np; i++)
        add(out, &n, max, DSO_PN, x0 + rng_f(&r) * 1000, rng_normal(&r) * 500, z0 + rng_f(&r) * 1000, &r);
    return n;
}

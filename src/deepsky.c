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
    case DSO_REFL: return "Reflection nebula";
    case DSO_SNR: return "Supernova remnant";
    case DSO_DARK: return "Dark nebula";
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
    case DSO_REFL: snprintf(out, len, "%s Veil", n); break;
    case DSO_SNR: snprintf(out, len, "%s Remnant", n); break;
    case DSO_DARK: snprintf(out, len, "%s Dark Cloud", n); break;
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
    memset(d, 0, sizeof *d);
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
    case DSO_EMIS: {
        static const uint8_t EC[6][3] = {
            { 255, 80, 120 },  /* hydrogen alpha */      { 120, 220, 200 }, /* oxygen III */
            { 255, 120, 70 },  /* hydrogen and sulfur */ { 255, 70, 190 },  /* magenta */
            { 255, 190, 90 },  /* gold, sulfur II */     { 150, 120, 255 }, /* violet */
        };
        float u = rng_f(r);
        int a = u < 0.45f ? 0 : u < 0.62f ? 1 : u < 0.74f ? 2 : u < 0.84f ? 3 : u < 0.93f ? 4 : 5;
        int b = (int)(rng_u32(r) % 6);
        d->radius = rng_log(r, 20, 160);
        d->r = EC[a][0]; d->g = EC[a][1]; d->b = EC[a][2];
        d->r2 = EC[b][0]; d->g2 = EC[b][1]; d->b2 = EC[b][2];       /* the knots of another gas */
        d->shape = (uint8_t)(rng_u32(r) % 3);                      /* cloud, pillars, bubble */
        d->members = (uint16_t)rng_range(r, 6, 30);
        d->lum = 2e4f * d->radius / 50;
        break;
    }
    case DSO_REFL:                                     /* dust lit by young blue stars */
        d->radius = rng_log(r, 6, 50);
        d->r = 110; d->g = 160; d->b = 255;
        d->r2 = 200; d->g2 = 220; d->b2 = 255;
        d->members = (uint16_t)rng_range(r, 3, 10);
        d->lum = 3e3f * d->radius / 20;
        break;
    case DSO_SNR:                                      /* an expanding shell of filaments */
        d->radius = rng_log(r, 8, 60);
        d->r = 255; d->g = 90; d->b = 110;
        d->r2 = 100; d->g2 = 220; d->b2 = 255;
        d->shape = (uint8_t)(rng_u32(r) % 2);          /* round shell, or a torn one */
        d->members = 1;
        d->lum = rng_log(r, 2e3f, 2e4f);
        break;
    case DSO_DARK:                                     /* a cold dust cloud: dim, rust-brown */
        d->radius = rng_log(r, 15, 90);
        d->r = 70; d->g = 45; d->b = 35;
        d->r2 = 255; d->g2 = 120; d->b2 = 90;          /* a faint glowing rim */
        d->members = 1;
        d->lum = 200;
        break;
    default:                                                                /* planetary */
        d->radius = rng_log(r, 0.3f, 2.0f);
        if (rng_f(r) < 0.6f) { d->r = 90; d->g = 240; d->b = 200; }
        else { d->r = 140; d->g = 170; d->b = 255; }
        d->r2 = 255; d->g2 = 90; d->b2 = 110;          /* a red outer rim */
        d->shape = (uint8_t)(rng_u32(r) % 3);          /* round, ring, bipolar */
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
    rng_t r2 = { hash4(galaxy_seed, cx, 0x0D51, cz, -4) };          /* a new stream: the others stay put */
    int nr = rng_poisson(&r2, rho * 0.35f * arm * (rr > 4000));
    int ns = rng_poisson(&r2, rho * 0.12f * (0.3f + arm));
    int nd = rng_poisson(&r2, rho * 0.3f * arm * (rr > 4000));
    for (int i = 0; i < no; i++)
        add(out, &n, max, DSO_OPEN, x0 + rng_f(&r) * 1000, rng_normal(&r) * 150, z0 + rng_f(&r) * 1000, &r);
    for (int i = 0; i < ne; i++)
        add(out, &n, max, DSO_EMIS, x0 + rng_f(&r) * 1000, rng_normal(&r) * 90, z0 + rng_f(&r) * 1000, &r);
    for (int i = 0; i < np; i++)
        add(out, &n, max, DSO_PN, x0 + rng_f(&r) * 1000, rng_normal(&r) * 500, z0 + rng_f(&r) * 1000, &r);
    for (int i = 0; i < nr; i++)
        add(out, &n, max, DSO_REFL, x0 + rng_f(&r2) * 1000, rng_normal(&r2) * 100, z0 + rng_f(&r2) * 1000, &r2);
    for (int i = 0; i < ns; i++)
        add(out, &n, max, DSO_SNR, x0 + rng_f(&r2) * 1000, rng_normal(&r2) * 200, z0 + rng_f(&r2) * 1000, &r2);
    for (int i = 0; i < nd; i++)
        add(out, &n, max, DSO_DARK, x0 + rng_f(&r2) * 1000, rng_normal(&r2) * 80, z0 + rng_f(&r2) * 1000, &r2);
    return n;
}

/* Application state shared by the four views. */
#pragma once
#include <stdint.h>
#include "universe.h"
#include "system.h"

enum { V_SPACE, V_SYSTEM, V_BODY, V_MAP };

/* One block of RAM shared by whichever view is active (the device has 520 KB). */
#define ARENA_BYTES (164 * 1024)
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
    camera_t cam;

    /* space view: target star */
    int has_target, autopilot;
    star_t target;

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
} app_t;

extern app_t A;

void app_init(uint32_t seed);
void app_frame(void);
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

void map_enter(void);
void map_key(int k);
void map_frame(void);

void hud_help(const char *const *lines);
void fmt_dist_ly(char *buf, int len, double ly);

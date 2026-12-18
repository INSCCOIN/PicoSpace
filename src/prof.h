/* Per-stage frame timing, shown with the P key. */
#pragma once
#include <stdint.h>
#include "platform.h"

enum { PF_KEYS, PF_MOVE, PF_GEN, PF_MWBUILD, PF_GLOW, PF_CHASE, PF_WAIT, PF_STARS, PF_HUD, PF_VIEW, PF_KBD, PF__N };
extern uint32_t prof_acc[PF__N];

#define PROF_START() uint32_t prof_t0_ = plat_us()
#define PROF_MARK(i) do { uint32_t n_ = plat_us(); prof_acc[i] += n_ - prof_t0_; prof_t0_ = n_; } while (0)

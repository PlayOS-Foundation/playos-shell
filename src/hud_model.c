/**
 * hud_model.c — HUD perf-profile name helper (S60; trimmed in P1-S4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "hud_model.h"
#include "playos/playos_power.h"

const char *
hud_perf_name(int profile)
{
    switch (profile) {
    case PLAYOS_PERF_POWER_SAVE:  return "Power Save";
    case PLAYOS_PERF_PERFORMANCE: return "Performance";
    case PLAYOS_PERF_BALANCED:
    default:                      return "Balanced";
    }
}

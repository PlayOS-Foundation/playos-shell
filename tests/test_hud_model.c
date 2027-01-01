/**
 * test_hud_model.c — host tests for the HUD perf-profile name helper
 * (P1-S4 trimmed hud_model to hud_perf_name)
 *
 * SPDX-License-Identifier: MIT
 */

#include "hud_model.h"
#include "playos/playos_power.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    CHECK(strcmp(hud_perf_name(PLAYOS_PERF_BALANCED), "Balanced") == 0,
          "balanced name");
    CHECK(strcmp(hud_perf_name(PLAYOS_PERF_PERFORMANCE), "Performance") == 0,
          "performance name");
    CHECK(strcmp(hud_perf_name(PLAYOS_PERF_POWER_SAVE), "Power Save") == 0,
          "power save name");
    CHECK(strcmp(hud_perf_name(999), "Balanced") == 0,
          "unknown profile falls back to Balanced");

    if (failures) {
        fprintf(stderr, "test_hud_model: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_hud_model: all checks passed\n");
    return 0;
}

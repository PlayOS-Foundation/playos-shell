/**
 * test_hold_confirm.c — P1-S5 host tests for the pure hold-confirm model
 *
 * SPDX-License-Identifier: MIT
 */

#include "hold_confirm.h"

#include <math.h>
#include <stdio.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
near(float a, float b)
{
    return fabsf(a - b) < 0.0001f;
}

int
main(void)
{
    struct shell_hold_confirm hc = {0};

    /* Idle state: no progress, no fire. */
    shell_hold_confirm_reset(&hc);
    CHECK(!shell_hold_confirm_update(&hc, false, 10.0, 1.5),
          "not held does not fire");
    CHECK(shell_hold_confirm_progress(&hc, 10.0) == 0.0f,
          "idle progress is 0");

    /* Progress 0 / half / full, fire at threshold. */
    CHECK(!shell_hold_confirm_update(&hc, true, 10.0, 1.5),
          "hold starts at t=10 without firing");
    CHECK(near(shell_hold_confirm_progress(&hc, 10.0), 0.0f),
          "progress 0 at hold start");
    CHECK(near(shell_hold_confirm_progress(&hc, 10.75), 0.5f),
          "progress half at midpoint");
    CHECK(near(shell_hold_confirm_progress(&hc, 11.5), 1.0f),
          "progress 1 at threshold");
    CHECK(near(shell_hold_confirm_progress(&hc, 99.0), 1.0f),
          "progress clamps to 1");
    CHECK(shell_hold_confirm_update(&hc, true, 11.5, 1.5),
          "fires once at threshold");
    CHECK(shell_hold_confirm_progress(&hc, 11.5) == 0.0f,
          "cleared after fire");
    CHECK(!shell_hold_confirm_update(&hc, true, 11.5, 1.5),
          "re-held frame starts a new hold instead of refiring");
    CHECK(near(shell_hold_confirm_progress(&hc, 12.25), 0.5f),
          "new hold progresses from its own start");

    /* Cancel on release and re-arm. */
    shell_hold_confirm_reset(&hc);
    CHECK(!shell_hold_confirm_update(&hc, true, 20.0, 1.5),
          "hold start at t=20");
    CHECK(!shell_hold_confirm_update(&hc, false, 20.5, 1.5),
          "release cancels");
    CHECK(shell_hold_confirm_progress(&hc, 20.6) == 0.0f,
          "cancelled hold has no progress");
    CHECK(!shell_hold_confirm_update(&hc, true, 21.0, 1.5),
          "re-armed hold starts at t=21");
    CHECK(near(shell_hold_confirm_progress(&hc, 21.0), 0.0f),
          "re-armed hold restarts from 0");
    CHECK(shell_hold_confirm_update(&hc, true, 22.5, 1.5),
          "re-armed hold fires at its threshold");

    /* Duration captured on start (3 s installer case). */
    shell_hold_confirm_reset(&hc);
    CHECK(!shell_hold_confirm_update(&hc, true, 30.0, 3.0),
          "3 s hold starts");
    CHECK(near(shell_hold_confirm_progress(&hc, 31.5), 0.5f),
          "3 s hold half at 1.5 s");
    CHECK(!shell_hold_confirm_update(&hc, true, 32.9, 1.5),
          "duration stays 3 s even if passed value changes");
    CHECK(shell_hold_confirm_update(&hc, true, 33.0, 1.5),
          "3 s hold fires at 33.0");

    /* Reset clears an active hold; NULL is safe. */
    CHECK(!shell_hold_confirm_update(&hc, true, 40.0, 1.5), "active hold");
    shell_hold_confirm_reset(&hc);
    CHECK(shell_hold_confirm_progress(&hc, 40.5) == 0.0f,
          "reset clears progress");
    shell_hold_confirm_reset(NULL);
    CHECK(!shell_hold_confirm_update(NULL, true, 1.0, 1.0),
          "NULL update is safe");
    CHECK(shell_hold_confirm_progress(NULL, 1.0) == 0.0f,
          "NULL progress is 0");

    if (failures) {
        fprintf(stderr, "test_hold_confirm: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_hold_confirm: all checks passed\n");
    return 0;
}

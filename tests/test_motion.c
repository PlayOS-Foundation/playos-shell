/**
 * test_motion.c — P2-S3 host tests for the pure motion-easing helper
 *
 * SPDX-License-Identifier: MIT
 */

#include "motion.h"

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
    float v;

    /* Disabled: jump straight to the target. */
    CHECK(near(shell_motion_ease(10.0f, 100.0f, 1.0f / 60.0f, 0.09f, false),
               100.0f), "disabled returns target");

    /* Enabled: one frame follows the exponential curve. */
    v = shell_motion_ease(0.0f, 100.0f, 0.09f, 0.09f, true);
    CHECK(near(v, 100.0f * (1.0f - expf(-1.0f))), "one tau step is 1-1/e");
    CHECK(v > 0.0f && v < 100.0f, "eased value is between endpoints");

    /* Enabled with opposite direction. */
    v = shell_motion_ease(10.0f, 0.0f, 0.09f, 0.09f, true);
    CHECK(near(v, 10.0f * expf(-1.0f)), "eases backward toward target");

    /* Convergence over many frames. */
    v = 0.0f;
    for (int i = 0; i < 120; i++)
        v = shell_motion_ease(v, 100.0f, 1.0f / 60.0f, 0.09f, true);
    CHECK(v > 99.0f && v <= 100.0f, "converges to target");

    /* Edge cases: zero/negative/NaN dt and non-positive tau snap to target. */
    CHECK(near(shell_motion_ease(5.0f, 50.0f, 0.0f, 0.09f, true), 50.0f),
          "zero dt returns target");
    CHECK(near(shell_motion_ease(5.0f, 50.0f, -0.1f, 0.09f, true), 50.0f),
          "negative dt returns target");
    CHECK(near(shell_motion_ease(5.0f, 50.0f, NAN, 0.09f, true), 50.0f),
          "NaN dt returns target");
    CHECK(near(shell_motion_ease(5.0f, 50.0f, 0.016f, 0.0f, true), 50.0f),
          "zero tau returns target");
    CHECK(near(shell_motion_ease(5.0f, 50.0f, 0.016f, -0.09f, true), 50.0f),
          "negative tau returns target");
    CHECK(near(shell_motion_ease(5.0f, 50.0f, 0.016f, NAN, true), 50.0f),
          "NaN tau returns target");
    CHECK(near(shell_motion_ease(NAN, 50.0f, 0.016f, 0.09f, true), 50.0f),
          "NaN current returns target");
    CHECK(near(shell_motion_ease(5.0f, INFINITY, 0.016f, 0.09f, true), 5.0f),
          "non-finite target keeps current");
    CHECK(near(shell_motion_ease(NAN, NAN, 0.016f, 0.09f, true), 0.0f),
          "non-finite current and target return zero");

    if (failures) {
        fprintf(stderr, "test_motion: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_motion: all checks passed\n");
    return 0;
}

/**
 * test_time_policy.c — P3-S4 host tests for the pure resume clock helper
 *
 * SPDX-License-Identifier: MIT
 */

#include "time_policy.h"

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
near(double a, double b)
{
    return fabs(a - b) < 1e-9;
}

int
main(void)
{
    /* First sample: no baseline, never a resume. */
    CHECK(near(shell_resume_suspend_seconds(0.0, 123.0), 0.0),
          "zero previous delta is not a resume");
    CHECK(near(shell_resume_suspend_seconds(0.0, 0.0), 0.0),
          "zero/zero is not a resume");

    /* Steady boottime-minus-monotonic delta: no resume. */
    CHECK(near(shell_resume_suspend_seconds(12.5, 12.5), 0.0),
          "unchanged delta is not a resume");
    CHECK(near(shell_resume_suspend_seconds(12.5, 12.0), 0.0),
          "shrinking delta is not a resume");
    CHECK(near(shell_resume_suspend_seconds(12.5, 12.6), 0.0),
          "sub-threshold growth is not a resume");

    /* Threshold is strict (> 1.0 s). */
    CHECK(near(shell_resume_suspend_seconds(10.0, 11.0), 0.0),
          "exactly 1.0 s is not a resume");
    CHECK(near(shell_resume_suspend_seconds(10.0, 11.01), 1.01),
          "1.01 s jump reports resume seconds");

    /* Real suspend durations. */
    CHECK(near(shell_resume_suspend_seconds(100.0, 160.0), 60.0),
          "60 s suspend reported");
    CHECK(near(shell_resume_suspend_seconds(5.0, 3605.0), 3600.0),
          "1 h suspend reported");

    /* Invalid inputs. */
    CHECK(near(shell_resume_suspend_seconds(-1.0, 100.0), 0.0),
          "negative previous delta returns zero");
    CHECK(near(shell_resume_suspend_seconds(10.0, NAN), 0.0),
          "NaN boot delta returns zero");
    CHECK(near(shell_resume_suspend_seconds(NAN, 20.0), 0.0),
          "NaN previous delta returns zero");

    if (failures) {
        fprintf(stderr, "test_time_policy: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_time_policy: all checks passed\n");
    return 0;
}

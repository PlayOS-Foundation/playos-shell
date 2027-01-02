/**
 * time_policy.c — pure suspend/resume clock policy helper (P3-S4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "time_policy.h"

double
shell_resume_suspend_seconds(double prev_boot_delta, double boot_delta)
{
    double delta;

    if (!(prev_boot_delta > 0.0))
        return 0.0;
    delta = boot_delta - prev_boot_delta;
    if (!(delta > SHELL_RESUME_THRESHOLD_S))
        return 0.0;
    return delta;
}

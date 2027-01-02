/**
 * time_policy.h — pure suspend/resume clock policy helper (P3-S4)
 *
 * The shell's elapsed/pacing clock is CLOCK_MONOTONIC (awake time), which
 * freezes during s2idle while CLOCK_BOOTTIME keeps counting. Resume is
 * detected from the boottime-minus-monotonic delta jumping by more than
 * SHELL_RESUME_THRESHOLD_S seconds. No raylib/IPC dependency.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_TIME_POLICY_H
#define PLAYOS_SHELL_TIME_POLICY_H

#define SHELL_RESUME_THRESHOLD_S 1.0

/* Seconds spent suspended since the previous sample, 0.0 when no resume
 * happened (first sample, non-positive delta, or jump within threshold). */
double shell_resume_suspend_seconds(double prev_boot_delta,
                                    double boot_delta);

#endif /* PLAYOS_SHELL_TIME_POLICY_H */

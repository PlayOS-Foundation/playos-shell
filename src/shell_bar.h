/**
 * shell_bar.h — unified Shell status Bar
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_SHELL_BAR_H
#define PLAYOS_SHELL_BAR_H

struct playos_shell;

/* Draw the unified right-aligned status cluster (Time, Wi-Fi, Battery,
 * Profile, Hz) and return its left edge. Respects status_bar_mode == OFF
 * and the per-item status_* visibility flags. */
float shell_bar_draw_status(struct playos_shell *s, float right_x, float y,
                            float u);

#endif /* PLAYOS_SHELL_BAR_H */

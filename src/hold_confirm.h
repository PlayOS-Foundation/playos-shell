/**
 * hold_confirm.h — pure hold-to-confirm timing model (P1-S5)
 *
 * No raylib/IPC dependency: screens feed the held-button level and
 * s->elapsed_time; the model reports progress and a one-shot fire.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_HOLD_CONFIRM_H
#define PLAYOS_SHELL_HOLD_CONFIRM_H

#include <stdbool.h>

#define SHELL_HOLD_CONFIRM_DEFAULT_S 1.5

struct shell_hold_confirm {
    double started_at;   /* 0 = idle */
    double duration;     /* seconds captured when the hold starts */
};

void  shell_hold_confirm_reset(struct shell_hold_confirm *hc);
bool  shell_hold_confirm_update(struct shell_hold_confirm *hc, bool held,
                                double now, double seconds);
float shell_hold_confirm_progress(const struct shell_hold_confirm *hc,
                                  double now);

#endif /* PLAYOS_SHELL_HOLD_CONFIRM_H */

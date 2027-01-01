/**
 * hold_confirm.c — pure hold-to-confirm timing model (P1-S5)
 *
 * SPDX-License-Identifier: MIT
 */

#include "hold_confirm.h"

void
shell_hold_confirm_reset(struct shell_hold_confirm *hc)
{
    if (!hc)
        return;
    hc->started_at = 0.0;
    hc->duration = 0.0;
}

bool
shell_hold_confirm_update(struct shell_hold_confirm *hc, bool held,
                          double now, double seconds)
{
    if (!hc)
        return false;
    if (!held) {
        hc->started_at = 0.0;
        hc->duration = 0.0;
        return false;
    }
    if (hc->started_at == 0.0 || hc->duration <= 0.0) {
        hc->started_at = now;
        hc->duration = seconds;
    }
    if (hc->duration <= 0.0)
        return false;
    if (now - hc->started_at >= hc->duration) {
        hc->started_at = 0.0;
        hc->duration = 0.0;
        return true;
    }
    return false;
}

float
shell_hold_confirm_progress(const struct shell_hold_confirm *hc, double now)
{
    double p;

    if (!hc || hc->started_at == 0.0 || hc->duration <= 0.0)
        return 0.0f;
    p = (now - hc->started_at) / hc->duration;
    if (p < 0.0)
        p = 0.0;
    if (p > 1.0)
        p = 1.0;
    return (float)p;
}

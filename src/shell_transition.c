/**
 * shell_transition.c — pure state/timing/easing for shell screen transitions
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_transition.h"

#include <string.h>

void
shell_transition_reset(struct shell_transition *t)
{
    if (!t)
        return;
    memset(t, 0, sizeof(*t));
}

double
shell_transition_duration_for(int kind)
{
    switch (kind) {
    case SHELL_TRANSITION_FADE:      return SHELL_TRANSITION_FADE_MS;
    case SHELL_TRANSITION_CROSSFADE: return SHELL_TRANSITION_CROSSFADE_MS;
    case SHELL_TRANSITION_SLIDE:     return SHELL_TRANSITION_SLIDE_MS;
    case SHELL_TRANSITION_PUSH:      return SHELL_TRANSITION_PUSH_MS;
    default:                         return 0.0;
    }
}

void
shell_transition_start(struct shell_transition *t, int kind, int direction,
                       int from_screen, int to_screen, double now_ms)
{
    if (!t)
        return;
    memset(t, 0, sizeof(*t));
    if (kind <= SHELL_TRANSITION_NONE || kind > SHELL_TRANSITION_PUSH) {
        t->kind = SHELL_TRANSITION_NONE;
        return;
    }
    t->active = true;
    t->kind = kind;
    t->direction = direction < 0 ? -1 : 1;
    t->started_ms = now_ms;
    t->duration_ms = shell_transition_duration_for(kind);
    t->from_screen = from_screen;
    t->to_screen = to_screen;
}

double
shell_transition_progress(const struct shell_transition *t, double now_ms)
{
    double elapsed;
    double p;

    if (!t || !t->active || t->duration_ms <= 0.0)
        return 1.0;
    elapsed = now_ms - t->started_ms;
    if (elapsed <= 0.0)
        return 0.0;
    if (elapsed >= t->duration_ms)
        return 1.0;
    p = elapsed / t->duration_ms;
    if (p < 0.0)
        p = 0.0;
    if (p > 1.0)
        p = 1.0;
    return p;
}

float
shell_transition_ease_out(float p)
{
    float inv;

    if (p <= 0.0f)
        return 0.0f;
    if (p >= 1.0f)
        return 1.0f;
    inv = 1.0f - p;
    return 1.0f - inv * inv * inv;
}

float
shell_transition_fade_alpha(const struct shell_transition *t, double now_ms)
{
    double p = shell_transition_progress(t, now_ms);
    float local;

    if (p <= 0.5)
        local = (float)(p * 2.0);
    else
        local = (float)((1.0 - p) * 2.0);
    return shell_transition_ease_out(local) * SHELL_TRANSITION_FADE_MAX_ALPHA;
}

float
shell_transition_overlay_alpha(const struct shell_transition *t, double now_ms)
{
    double p = shell_transition_progress(t, now_ms);
    return 1.0f - shell_transition_ease_out((float)p);
}

double
shell_transition_slide_offset(const struct shell_transition *t, double now_ms,
                              double screen_w)
{
    double p = shell_transition_progress(t, now_ms);

    if (!t)
        return 0.0;
    return (double)t->direction * screen_w * (double)SHELL_TRANSITION_SLIDE_FRAC
         * (double)shell_transition_ease_out((float)p);
}

double
shell_transition_slide_offset_full(const struct shell_transition *t,
                                   double now_ms, double screen_w)
{
    if (!t)
        return 0.0;
    return (double)t->direction * screen_w *
           (double)shell_transition_ease_out(
               (float)shell_transition_progress(t, now_ms));
}

bool
shell_transition_needs_fade_switch(const struct shell_transition *t, double now_ms)
{
    if (!t || !t->active || t->kind != SHELL_TRANSITION_FADE)
        return false;
    return shell_transition_progress(t, now_ms) >= 0.5;
}

bool
shell_transition_done(const struct shell_transition *t, double now_ms)
{
    if (!t || !t->active)
        return true;
    return shell_transition_progress(t, now_ms) >= 1.0;
}

bool
shell_transition_uses_snapshot(int kind)
{
    return kind == SHELL_TRANSITION_CROSSFADE ||
           kind == SHELL_TRANSITION_SLIDE ||
           kind == SHELL_TRANSITION_PUSH;
}

int
shell_transition_fallback_kind(int kind)
{
    return shell_transition_uses_snapshot(kind) ? SHELL_TRANSITION_FADE : kind;
}

int
shell_transition_slide_direction_for_step(int nav_step)
{
    if (nav_step > 0)
        return -1;  /* moving forward/higher: outgoing shifts left */
    if (nav_step < 0)
        return 1;   /* moving back/lower: outgoing shifts right */
    return 0;
}

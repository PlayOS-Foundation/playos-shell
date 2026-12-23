/**
 * shell_transition.h — shell screen transition state machine (Sprint 81)
 *
 * Pure timing/easing/state helpers shared by the main loop and host tests.
 * Rendering (veil scrim or snapshot compositing) lives in main.c; screen
 * modules never implement transitions themselves.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_TRANSITION_H
#define PLAYOS_SHELL_TRANSITION_H

#include <stdbool.h>

enum shell_transition_kind {
    SHELL_TRANSITION_NONE = 0,
    SHELL_TRANSITION_FADE,       /* veil through the backdrop, no snapshot */
    SHELL_TRANSITION_CROSSFADE,  /* outgoing snapshot fades over live incoming */
    SHELL_TRANSITION_SLIDE,      /* directional slide + fade */
    SHELL_TRANSITION_PUSH        /* depth fade */
};

struct shell_transition {
    bool   active;
    int    kind;
    int    direction;       /* -1 left/back, +1 right/forward */
    double started_ms;
    double duration_ms;
    int    from_screen;
    int    to_screen;
    bool   switched;        /* enter() for to_screen has run */
    bool   snapshot_ready;  /* outgoing snapshot captured successfully */
};

#define SHELL_TRANSITION_FADE_MS       180.0
#define SHELL_TRANSITION_CROSSFADE_MS  200.0
#define SHELL_TRANSITION_SLIDE_MS      200.0
#define SHELL_TRANSITION_PUSH_MS       220.0
#define SHELL_TRANSITION_FADE_MAX_ALPHA 0.55f
#define SHELL_TRANSITION_SLIDE_FRAC     0.16f

void   shell_transition_reset(struct shell_transition *t);
void   shell_transition_start(struct shell_transition *t, int kind, int direction,
                              int from_screen, int to_screen, double now_ms);
double shell_transition_duration_for(int kind);
double shell_transition_progress(const struct shell_transition *t, double now_ms);
float  shell_transition_ease_out(float p);
float  shell_transition_fade_alpha(const struct shell_transition *t, double now_ms);
float  shell_transition_overlay_alpha(const struct shell_transition *t, double now_ms);
double shell_transition_slide_offset(const struct shell_transition *t, double now_ms,
                                     double screen_w);
/* S82 PS5-like full-width slide: the outgoing snapshot exits the screen. */
double shell_transition_slide_offset_full(const struct shell_transition *t,
                                          double now_ms, double screen_w);
bool   shell_transition_needs_fade_switch(const struct shell_transition *t,
                                          double now_ms);
bool   shell_transition_done(const struct shell_transition *t, double now_ms);
bool   shell_transition_uses_snapshot(int kind);
int    shell_transition_fallback_kind(int kind);
/* S82: map an actual top-bar nav step (+1 = right/higher index, -1 = left/
 * lower index, with wrap) to the outgoing snapshot offset sign used by
 * shell_transition_slide_offset() (+1 right, -1 left). */
int    shell_transition_slide_direction_for_step(int nav_step);

#endif /* PLAYOS_SHELL_TRANSITION_H */

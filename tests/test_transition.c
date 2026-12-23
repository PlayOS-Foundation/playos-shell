/**
 * test_transition.c — Sprint 81 host tests for pure shell transition timing
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_transition.h"

#include <stdio.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int near(double a, double b, double eps)
{
    double d = a - b;
    if (d < 0)
        d = -d;
    return d <= eps;
}

int
main(void)
{
    struct shell_transition t;

    shell_transition_reset(&t);
    CHECK(!t.active, "reset idle");
    CHECK(shell_transition_done(&t, 1000.0), "idle is done");
    CHECK(shell_transition_duration_for(SHELL_TRANSITION_FADE) == 180.0,
          "fade duration");
    CHECK(shell_transition_duration_for(SHELL_TRANSITION_CROSSFADE) == 200.0,
          "crossfade duration");
    CHECK(shell_transition_duration_for(SHELL_TRANSITION_SLIDE) == 200.0,
          "slide duration");
    CHECK(shell_transition_duration_for(SHELL_TRANSITION_PUSH) == 220.0,
          "push duration");

    shell_transition_start(&t, SHELL_TRANSITION_CROSSFADE, 1, 0, 1, 1000.0);
    CHECK(t.active, "started active");
    CHECK(t.kind == SHELL_TRANSITION_CROSSFADE, "kind stored");
    CHECK(t.direction == 1, "direction stored");
    CHECK(near(shell_transition_progress(&t, 1000.0), 0.0, 0.001),
          "progress starts at 0");
    CHECK(near(shell_transition_progress(&t, 1100.0), 0.5, 0.001),
          "progress midpoint");
    CHECK(near(shell_transition_progress(&t, 1200.0), 1.0, 0.001),
          "progress clamps at 1");
    CHECK(shell_transition_done(&t, 1200.0), "done at duration");
    CHECK(!shell_transition_done(&t, 1199.0), "not done before duration");
    CHECK(near(shell_transition_overlay_alpha(&t, 1000.0), 1.0, 0.001),
          "overlay alpha starts opaque");
    CHECK(near(shell_transition_overlay_alpha(&t, 1200.0), 0.0, 0.001),
          "overlay alpha ends clear");

    /* Direction only flips the sign, magnitude scales with width and ease. */
    CHECK(shell_transition_slide_offset(&t, 1000.0, 1920.0) == 0.0,
          "slide offset starts zero");
    CHECK(near(shell_transition_slide_offset(&t, 1200.0, 1920.0),
               1920.0 * SHELL_TRANSITION_SLIDE_FRAC, 0.01),
          "slide offset end positive");
    shell_transition_start(&t, SHELL_TRANSITION_SLIDE, -1, 1, 0, 0.0);
    CHECK(near(shell_transition_slide_offset(&t, 200.0, 1920.0),
               -1920.0 * SHELL_TRANSITION_SLIDE_FRAC, 0.01),
          "slide offset reverse negative");

    /* FADE: scrim rises to midpoint, switches there, then falls to zero. */
    shell_transition_start(&t, SHELL_TRANSITION_FADE, 1, 0, 1, 0.0);
    CHECK(!shell_transition_needs_fade_switch(&t, 89.0), "fade no switch before midpoint");
    CHECK(shell_transition_needs_fade_switch(&t, 90.0), "fade switches at midpoint");
    CHECK(near(shell_transition_fade_alpha(&t, 90.0),
               SHELL_TRANSITION_FADE_MAX_ALPHA, 0.001),
          "fade peaks at midpoint");
    CHECK(shell_transition_fade_alpha(&t, 0.0) == 0.0,
          "fade starts transparent");
    CHECK(near(shell_transition_fade_alpha(&t, 180.0), 0.0, 0.001),
          "fade ends transparent");
    CHECK(near(shell_transition_fade_alpha(&t, 45.0),
               shell_transition_ease_out(0.5f) * SHELL_TRANSITION_FADE_MAX_ALPHA,
               0.001),
          "fade monotonic ease-out");

    /* Easing endpoints and validity. */
    CHECK(shell_transition_ease_out(0.0f) == 0.0f, "ease 0");
    CHECK(shell_transition_ease_out(1.0f) == 1.0f, "ease 1");
    CHECK(shell_transition_ease_out(-1.0f) == 0.0f, "ease clamp low");
    CHECK(shell_transition_ease_out(2.0f) == 1.0f, "ease clamp high");

    /* Snapshot kinds degrade to the veil fade when capture is unavailable. */
    CHECK(shell_transition_uses_snapshot(SHELL_TRANSITION_CROSSFADE), "crossfade needs snapshot");
    CHECK(shell_transition_uses_snapshot(SHELL_TRANSITION_SLIDE), "slide needs snapshot");
    CHECK(shell_transition_uses_snapshot(SHELL_TRANSITION_PUSH), "push needs snapshot");
    CHECK(!shell_transition_uses_snapshot(SHELL_TRANSITION_FADE), "fade no snapshot");
    CHECK(!shell_transition_uses_snapshot(SHELL_TRANSITION_NONE), "none no snapshot");
    CHECK(shell_transition_fallback_kind(SHELL_TRANSITION_CROSSFADE) == SHELL_TRANSITION_FADE,
          "crossfade falls back to fade");
    CHECK(shell_transition_fallback_kind(SHELL_TRANSITION_SLIDE) == SHELL_TRANSITION_FADE,
          "slide falls back to fade");
    CHECK(shell_transition_fallback_kind(SHELL_TRANSITION_PUSH) == SHELL_TRANSITION_FADE,
          "push falls back to fade");
    CHECK(shell_transition_fallback_kind(SHELL_TRANSITION_FADE) == SHELL_TRANSITION_FADE,
          "fade stays fade");
    CHECK(shell_transition_fallback_kind(SHELL_TRANSITION_NONE) == SHELL_TRANSITION_NONE,
          "none stays none");

    /* PS5-like SLIDE exits the full screen width in the nav direction. */
    shell_transition_start(&t, SHELL_TRANSITION_SLIDE, -1, 0, 1, 0.0);
    CHECK(shell_transition_slide_offset_full(&t, 200.0, 1920.0) == -1920.0,
          "full slide exits left");
    shell_transition_start(&t, SHELL_TRANSITION_SLIDE, 1, 1, 0, 0.0);
    CHECK(shell_transition_slide_offset_full(&t, 200.0, 1920.0) == 1920.0,
          "full slide exits right");

    /* S82 top-bar nav step maps to the outgoing slide offset sign. */
    CHECK(shell_transition_slide_direction_for_step(1) == -1,
          "forward step shifts outgoing left");
    CHECK(shell_transition_slide_direction_for_step(-1) == 1,
          "back step shifts outgoing right");
    CHECK(shell_transition_slide_direction_for_step(0) == 0,
          "no step no direction");

    /* Starting a transition clears the renderer-adjacent state. */
    t.switched = true;
    t.snapshot_ready = true;
    shell_transition_start(&t, SHELL_TRANSITION_FADE, 1, 0, 1, 2000.0);
    CHECK(!t.switched && !t.snapshot_ready, "start clears switched/snapshot flags");

    /* Unknown kind becomes NONE and is inactive. */
    shell_transition_start(&t, 99, 1, 0, 1, 0.0);
    CHECK(!t.active && t.kind == SHELL_TRANSITION_NONE, "unknown kind no-op");

    if (failures) {
        fprintf(stderr, "test_transition: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_transition: all checks passed\n");
    return 0;
}

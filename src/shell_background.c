/**
 * shell_background.c — themed XMB-inspired animated background (S60; moved
 * from media_bar_background.c in Sprint 71)
 *
 * Vertical theme gradient + flowing translucent ribbon bands + soft corner
 * glows. The animation phase (`bg_anim_time`) is advanced by the main loop
 * only while the shell is busy, so idle stays static. High-contrast and OLED
 * themes render the gradient only.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"

#include <math.h>
#include <string.h>

static float
clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static void
draw_ribbon(struct playos_shell *s, float base_y_frac, float amp_frac,
            float wavelength_frac, float phase, float thick_frac,
            float r, float g, float b, float alpha)
{
    int w = s->output_width;
    int h = s->output_height;
    const int segments = 16;
    float time = (float)s->bg_anim_time;

    float px = 0.0f, py = 0.0f;
    for (int i = 0; i <= segments; i++) {
        float t = (float)i / (float)segments;
        float x = -w * 0.06f + t * (float)w * 1.12f;
        float u = x / ((float)w * wavelength_frac);
        float y = ((float)h) * base_y_frac
                + ((float)h) * amp_frac
                  * sinf(u * 6.2831853f + phase + time * 0.55f)
                + ((float)h) * amp_frac * 0.35f
                  * sinf(u * 11.3f - phase * 0.7f + time * 0.32f);
        if (i > 0) {
            float a = alpha * (0.55f + 0.45f * sinf(t * 3.14159f));
            render_draw_line(px, py, x, y,
                             ((float)h) * thick_frac, r, g, b, a);
        }
        px = x;
        py = y;
    }
}

static void
draw_glow(float cx, float cy, float radius, float r, float g, float b,
          float alpha)
{
    for (int i = 0; i < 2; i++) {
        float k = 1.0f - (float)i * 0.35f;
        render_draw_circle(cx, cy, radius * k, r, g, b,
                           alpha * (0.48f + 0.30f * (float)i));
    }
}

void
shell_background_static_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    if (w <= 0 || h <= 0 || !s)
        return;
    const struct shell_theme *t = shell_theme_get();
    float r0 = clamp01(t->bg_r * 1.50f + t->accent_r * 0.06f);
    float g0 = clamp01(t->bg_g * 1.50f + t->accent_g * 0.06f);
    float b0 = clamp01(t->bg_b * 1.50f + t->accent_b * 0.06f);
    float r1 = clamp01(t->bg_r * 0.50f);
    float g1 = clamp01(t->bg_g * 0.50f);
    float b1 = clamp01(t->bg_b * 0.50f);
    render_draw_rect_gradient_v(0.0f, 0.0f, (float)w, (float)h,
                                r0, g0, b0, 1.0f,
                                r1, g1, b1, 1.0f);
}

void
shell_background_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;

    if (w <= 0 || h <= 0 || !s)
        return;

    const struct shell_theme *t = shell_theme_get();
    const bool hc = strcmp(shell_theme_id(), "high-contrast") == 0;
    const bool oled = strcmp(shell_theme_id(), "oled") == 0;
    const bool subdued = strcmp(shell_theme_id(), "dark") == 0 ||
                         strcmp(shell_theme_id(), "midnight") == 0;

    shell_background_static_draw(s);

    if (hc || oled)
        return;

    float dim = subdued ? 0.62f : 1.0f;

    /* Soft bokeh glows anchored bottom-left/right and upper-left. */
    float ar = ui_lerpf(t->bg_r, t->accent_r, 0.65f);
    float ag = ui_lerpf(t->bg_g, t->accent_g, 0.65f);
    float ab = ui_lerpf(t->bg_b, t->accent_b, 0.65f);
    draw_glow((float)w * 0.03f, (float)h * 1.00f, (float)h * 0.62f,
              ar, ag, ab, 0.16f * dim);
    draw_glow((float)w * 0.99f, (float)h * 0.94f, (float)h * 0.50f,
              t->focus_r, t->focus_g, t->focus_b, 0.08f * dim);
    draw_glow((float)w * 0.12f, (float)h * 0.12f, (float)h * 0.42f,
              ar, ag, ab, 0.07f * dim);

    /* Flowing ribbon bands, lower-left to upper-right. */
    float fr = ui_lerpf(t->bg_r, t->focus_r, 0.72f);
    float fg = ui_lerpf(t->bg_g, t->focus_g, 0.72f);
    float fb = ui_lerpf(t->bg_b, t->focus_b, 0.72f);

    draw_ribbon(s, 0.78f, 0.060f, 1.10f, 0.2f, 0.030f,
                ar, ag, ab, 0.14f * dim);
    draw_ribbon(s, 0.70f, 0.075f, 0.92f, 1.6f, 0.022f,
                fr, fg, fb, 0.10f * dim);
    draw_ribbon(s, 0.86f, 0.050f, 1.35f, 3.0f, 0.016f,
                ar, ag, ab, 0.11f * dim);
}

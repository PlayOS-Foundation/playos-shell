/**
 * media_bar_background.c — clean gradient background for the Media Bar
 *
 * A single vertical gradient derived from the active theme: a slightly lifted,
 * accent-tinted top fading into a darker bottom. No ribbons, no sparkles.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"

static float
clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

void
media_bar_background_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;

    if (w <= 0 || h <= 0)
        return;

    const struct media_bar_theme *t = media_bar_theme_get();

    /* Top: lift the theme background and tint it toward the accent.
     * Bottom: settle to a darker shade of the same background. */
    const float top_lift = 1.45f;
    const float top_tint = 0.05f;
    const float bottom_dim = 0.50f;

    float r0 = clamp01(t->bg_r * top_lift + t->accent_r * top_tint);
    float g0 = clamp01(t->bg_g * top_lift + t->accent_g * top_tint);
    float b0 = clamp01(t->bg_b * top_lift + t->accent_b * top_tint);

    float r1 = clamp01(t->bg_r * bottom_dim);
    float g1 = clamp01(t->bg_g * bottom_dim);
    float b1 = clamp01(t->bg_b * bottom_dim);

    render_draw_rect_gradient_v(0.0f, 0.0f, (float)w, (float)h,
                                r0, g0, b0, 1.0f,
                                r1, g1, b1, 1.0f);
}

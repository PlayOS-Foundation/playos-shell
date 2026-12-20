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
#include "shell_effects.h"

#include <math.h>
#include <string.h>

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
    /* Same palette gradient as the OpenXMB backdrop so every screen shares
     * the active palette's exact background tones. */
    render_draw_rect_gradient_v(0.0f, 0.0f, (float)w, (float)h * 0.5f,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                1.0f,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B, 1.0f);
    render_draw_rect_gradient_v(0.0f, (float)h * 0.5f, (float)w,
                                (float)h * 0.5f,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B, 1.0f,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                1.0f);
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
    shell_effects_draw_classic_waves(s);
}

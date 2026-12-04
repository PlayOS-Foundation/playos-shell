/**
 * media_bar_background.c — layered wave background for the Media Bar
 *
 * The ribbons are triangle strips rebuilt per frame from a small fixed number
 * of segments: no allocation, no textures, and cheap enough for the 60 fps
 * budget on the Ally. The shape is the existing PlayOS wave, slowed down.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"

#include <math.h>

#define WAVE_LAYERS 4
#define WAVE_STEPS  80

void
media_bar_background_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    const struct media_bar_theme *t = media_bar_theme_get();
    float time = (float)s->elapsed_time;

    if (w <= 0 || h <= 0)
        return;

    /* Depth wash bands: a cheap vertical gradient behind the ribbons. */
    for (int band = 0; band < 4; band++) {
        float y = (float)h * (0.52f + 0.08f * (float)band);
        float hgt = (float)h * 0.10f;
        float a = 0.05f - 0.01f * (float)band;
        render_draw_rect(0.0f, y, (float)w, hgt,
                         t->accent_r, t->accent_g, t->accent_b, a);
    }

    for (int layer = 0; layer < WAVE_LAYERS; layer++) {
        float phase  = time * (1.1f + 0.12f * (float)layer)
                       + (float)layer * 1.7f;
        float base   = (float)h * (0.56f + 0.035f * (float)layer);
        float amp    = (float)h * (0.085f - 0.008f * (float)layer);
        float thick  = (float)h * (0.050f - 0.004f * (float)layer);
        float freq   = 0.0060f / (1.0f + 0.10f * (float)layer);
        float dx     = (float)w / (float)WAVE_STEPS;
        float alpha  = 0.34f - 0.06f * (float)layer;
        float cr     = t->accent_r * (0.35f + 0.10f * (float)layer);
        float cg     = t->accent_g * (0.55f + 0.10f * (float)layer);
        float cb     = t->accent_b;

        for (int i = 0; i < WAVE_STEPS; i++) {
            float x0 = (float)i * dx;
            float x1 = x0 + dx;
            float y0 = base + sinf(x0 * freq + phase) * amp;
            float y1 = base + sinf(x1 * freq + phase) * amp;

            render_draw_triangle(x0, y0, x1, y1, x0, y0 + thick,
                                 cr, cg, cb, alpha);
            render_draw_triangle(x1, y1, x1, y1 + thick, x0, y0 + thick,
                                 cr, cg, cb, alpha);
        }
    }
}

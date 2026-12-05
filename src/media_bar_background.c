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
#define SPARKLE_COUNT 56

struct sparkle {
    float x, y;       /* normalized 0..1 */
    float phase;
    float size;       /* pixels at 1080p */
};

static struct sparkle s_sparkles[SPARKLE_COUNT];
static bool s_sparkles_ready;

static unsigned
sparkle_rand(unsigned *seed)
{
    *seed = (*seed * 1103515245u) + 12345u;
    return (*seed >> 8) & 0x00ffffffu;
}

static void
sparkles_init(void)
{
    unsigned seed = 0x5eed1234u;

    for (int i = 0; i < SPARKLE_COUNT; i++) {
        float x, y;
        do {
            x = 0.03f + (float)(sparkle_rand(&seed) % 1000) / 1000.0f * 0.92f;
            y = 0.03f + (float)(sparkle_rand(&seed) % 1000) / 1000.0f * 0.86f;
        } while (x > 0.52f && y > 0.55f);   /* keep the item column clean */

        s_sparkles[i].x = x;
        s_sparkles[i].y = y;
        s_sparkles[i].phase = (float)(sparkle_rand(&seed) % 628) / 100.0f;
        s_sparkles[i].size = 1.0f + (float)(sparkle_rand(&seed) % 20) / 10.0f;
    }
    s_sparkles_ready = true;
}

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

    /* Sparse sparkles (S36). Precomputed; frozen under reduce motion. */
    if (!s_sparkles_ready)
        sparkles_init();

    for (int i = 0; i < SPARKLE_COUNT; i++) {
        const struct sparkle *sp = &s_sparkles[i];
        float twinkle = 0.5f + 0.5f * sinf(time * 0.8f + sp->phase);
        float a = s->reduce_motion ? 0.16f : 0.08f + 0.18f * twinkle;
        float scale = sqrtf((float)h / 1080.0f);

        render_draw_circle(sp->x * (float)w, sp->y * (float)h,
                           sp->size * scale, t->text_r, t->text_g,
                           t->text_b, a);
    }
}

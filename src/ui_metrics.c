/**
 * ui_metrics.c — pure typography metrics (Sprint 36)
 *
 * Silkscreen is loaded at 96 px; draw sizes must divide that atlas exactly.
 *
 * SPDX-License-Identifier: MIT
 */

#include "ui_metrics.h"

static const int k_ui_sizes[] = { 16, 24, 32, 48, 96 };

int
render_font_size(float scale)
{
    float want = scale * 7.0f;
    int best = k_ui_sizes[0];
    float bestd = 1.0e9f;

    for (unsigned i = 0; i < sizeof(k_ui_sizes) / sizeof(k_ui_sizes[0]); i++) {
        float d = want - (float)k_ui_sizes[i];
        if (d < 0)
            d = -d;
        if (d < bestd) {
            bestd = d;
            best = k_ui_sizes[i];
        }
    }
    return best;
}

float
render_font_spacing(int size)
{
    float sp = (float)(size / 16);
    return sp < 1.0f ? 1.0f : sp;
}

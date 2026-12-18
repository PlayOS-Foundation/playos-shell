/**
 * ui_metrics.c — pure typography metrics (Sprint 36)
 *
 * The UI font atlas is loaded at 96 px. S60 switched the default UI font to
 * Inter (OFL); keep a broader quantized size set so body/meta roles land
 * close to their requested pixel size without blurry fractional scaling.
 *
 * SPDX-License-Identifier: MIT
 */

#include "ui_metrics.h"

static const int k_ui_sizes[] = { 16, 20, 24, 28, 32, 40, 48, 64, 96 };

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
    float sp = (float)size * 0.03f;
    return sp < 0.5f ? 0.5f : sp;
}

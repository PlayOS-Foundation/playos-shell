/**
 * ui_metrics.c — pure typography metrics (Sprint 36; Sprint 79 text scale)
 *
 * The UI font atlas is loaded at 96 px. Font sizes quantize to even pixel
 * values (minimum 16) so small increases stay visible without blurry
 * fractional scaling. A process-global text scale (applied from per-user
 * settings) multiplies the requested pixel size before quantization.
 *
 * SPDX-License-Identifier: MIT
 */

#include "ui_metrics.h"

#include <math.h>

static float s_text_scale = 1.0f;

void
ui_metrics_set_text_scale(float scale)
{
    if (!(scale > 0.0f))
        scale = 1.0f;
    if (scale < 0.75f)
        scale = 0.75f;
    if (scale > 1.50f)
        scale = 1.50f;
    s_text_scale = scale;
}

float
ui_metrics_text_scale(void)
{
    return s_text_scale;
}

int
render_font_size(float scale)
{
    float want = scale * 7.0f * s_text_scale;
    int px;

    if (!(want > 0.0f))
        return 16;
    px = (int)floorf(want * 0.5f + 0.5f) * 2;
    if (px < 16)
        px = 16;
    return px;
}

float
render_font_spacing(int size)
{
    float sp = (float)size * 0.03f;
    return sp < 0.5f ? 0.5f : sp;
}

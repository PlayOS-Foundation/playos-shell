/**
 * render_math.c — pure helpers for shader safety in render_util.c (P1-S3)
 *
 * SPDX-License-Identifier: MIT
 */

#include "render_math.h"

float
render_gradient_range_span(float lo, float hi)
{
    float span = hi - lo;

    /* NaN-safe: a failed/NaN computation falls back to the 1 px minimum. */
    return (span >= RENDER_GRADIENT_MIN_SPAN) ? span : RENDER_GRADIENT_MIN_SPAN;
}

int
render_uniforms_valid(const int *locs, int count)
{
    if (!locs || count <= 0)
        return 0;
    for (int i = 0; i < count; i++) {
        if (locs[i] < 0)
            return 0;
    }
    return 1;
}

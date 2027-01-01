/**
 * render_math.h — pure helpers for shader safety in render_util.c (P1-S3)
 *
 * Kept free of raylib so host tests can compile them alone.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_RENDER_MATH_H
#define PLAYOS_RENDER_MATH_H

#define RENDER_GRADIENT_MIN_SPAN 1.0f

/* Vertical gradient span in pixels; never below 1.0 so the gradient shader's
 * divisor cannot be zero. Mirrors the GLSL
 * `max(gradientRange.y - gradientRange.x, 1.0)` guard. NaN maps to 1.0. */
float render_gradient_range_span(float lo, float hi);

/* True (1) when every shader uniform location in locs[0..count-1] resolved
 * (>= 0). count must be > 0 and locs non-NULL. */
int render_uniforms_valid(const int *locs, int count);

#endif /* PLAYOS_RENDER_MATH_H */

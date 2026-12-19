/**
 * sdf_math.h — pure-C signed distance helpers for the shell SDF shader
 *
 * Coordinates are shell pixels (origin top-left, y down). Distances are in
 * pixels; negative means inside. `sdf_coverage()` converts a signed distance
 * to an analytic pixel coverage in [0, 1]. The GLSL fragment shader in
 * render_util.c mirrors these formulas exactly.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SDF_MATH_H
#define PLAYOS_SDF_MATH_H

float sdf_round_box(float px, float py, float cx, float cy,
                    float hx, float hy, float radius);
float sdf_round_box_outline(float px, float py, float cx, float cy,
                            float hx, float hy, float radius, float thick);
float sdf_circle(float px, float py, float cx, float cy, float radius);
float sdf_ring(float px, float py, float cx, float cy,
               float inner, float outer);
float sdf_arc_ring(float px, float py, float cx, float cy,
                   float inner, float outer, float start_deg, float end_deg);
float sdf_coverage(float dist);

#endif /* PLAYOS_SDF_MATH_H */

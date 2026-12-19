/**
 * sdf_math.c — pure-C signed distance helpers for the shell SDF shader
 *
 * Coordinates are shell pixels (origin top-left, y down). Distances are in
 * pixels; negative means inside. Angles are degrees, measured from +x toward
 * +y (matching Raylib's y-down circle/arc convention).
 *
 * SPDX-License-Identifier: MIT
 */

#include "sdf_math.h"

#include <math.h>

static float
clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float
sdf_round_box(float px, float py, float cx, float cy,
              float hx, float hy, float radius)
{
    float r, qx, qy, mx, my, inside;

    if (hx < 0.0f)
        hx = 0.0f;
    if (hy < 0.0f)
        hy = 0.0f;
    r = radius;
    if (r < 0.0f)
        r = 0.0f;
    {
        float min_h = hx < hy ? hx : hy;
        if (r > min_h)
            r = min_h;
    }
    qx = fabsf(px - cx) - hx + r;
    qy = fabsf(py - cy) - hy + r;
    mx = qx > 0.0f ? qx : 0.0f;
    my = qy > 0.0f ? qy : 0.0f;
    inside = qx > qy ? qx : qy;
    if (inside > 0.0f)
        inside = 0.0f;
    return sqrtf(mx * mx + my * my) + inside - r;
}

float
sdf_round_box_outline(float px, float py, float cx, float cy,
                      float hx, float hy, float radius, float thick)
{
    float inner, outer;

    if (thick < 0.0f)
        thick = 0.0f;
    inner = sdf_round_box(px, py, cx, cy, hx, hy, radius);
    outer = sdf_round_box(px, py, cx, cy, hx + thick, hy + thick,
                          radius + thick);
    return outer > -inner ? outer : -inner;
}

float
sdf_circle(float px, float py, float cx, float cy, float radius)
{
    float dx = px - cx;
    float dy = py - cy;
    return sqrtf(dx * dx + dy * dy) - radius;
}

float
sdf_ring(float px, float py, float cx, float cy,
         float inner, float outer)
{
    float len;

    if (outer < inner) {
        float tmp = outer;
        outer = inner;
        inner = tmp;
    }
    if (inner < 0.0f)
        inner = 0.0f;
    if (outer <= 0.0f)
        return 1.0e9f;
    len = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
    if (inner <= 0.0f)
        return len - outer;
    {
        float d_outer = len - outer;
        float d_inner = inner - len;
        return d_outer > d_inner ? d_outer : d_inner;
    }
}

float
sdf_arc_ring(float px, float py, float cx, float cy,
             float inner, float outer, float start_deg, float end_deg)
{
    float radial;
    float dx, dy, len, angle, mid, half_span, delta, angular;

    if (start_deg == end_deg)
        return 1.0e9f;
    if (end_deg < start_deg) {
        float tmp = start_deg;
        start_deg = end_deg;
        end_deg = tmp;
    }
    radial = sdf_ring(px, py, cx, cy, inner, outer);
    if (end_deg - start_deg >= 360.0f)
        return radial;

    dx = px - cx;
    dy = py - cy;
    len = sqrtf(dx * dx + dy * dy);
    if (len <= 0.0f)
        return radial;

    angle = atan2f(dy, dx) * 57.29577951308232f;
    mid = (start_deg + end_deg) * 0.5f;
    half_span = (end_deg - start_deg) * 0.5f;
    delta = fmodf(angle - mid + 180.0f, 360.0f);
    if (delta < 0.0f)
        delta += 360.0f;
    delta -= 180.0f;
    angular = (fabsf(delta) - half_span) * 0.017453292519943295f * len;
    return radial > angular ? radial : angular;
}

float
sdf_coverage(float dist)
{
    return clampf(0.5f - dist, 0.0f, 1.0f);
}

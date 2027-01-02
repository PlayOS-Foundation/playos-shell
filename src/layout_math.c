/**
 * layout_math.c — S60 pure layout geometry and hit-testing helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "layout_math.h"
#include "shell_tokens.h"

#include <math.h>

float
layout_hud_height(float h, int status_mode)
{
    if (status_mode == 2)   /* SHELL_STATUS_BAR_OFF */
        return h * UI_TOP_SAFE_OFF_FRAC;
    return h * UI_TOP_HUD_FRAC < UI_HUD_MIN_PX ? UI_HUD_MIN_PX
                                               : h * UI_TOP_HUD_FRAC;
}

float
layout_top_inset(float h, int status_mode)
{
    return layout_hud_height(h, status_mode);
}

float
layout_hint_height(float h)
{
    (void)h;
    return 0.0f;
}

float
layout_bottom_inset(float h)
{
    return layout_hint_height(h);
}

void
layout_safe_area(float w, float h, int status_mode, ui_rect *out)
{
    if (!out)
        return;
    out->x = w * UI_SIDE_MARGIN_FRAC;
    out->y = layout_top_inset(h, status_mode) + h * UI_CONTENT_PAD_FRAC;
    out->w = w - 2.0f * out->x;
    out->h = h - out->y - layout_bottom_inset(h) - h * UI_CONTENT_PAD_FRAC;
    if (out->h < 0.0f)
        out->h = 0.0f;
}

void
layout_rail_bounds(float w, float h, ui_rect *out)
{
    if (!out)
        return;
    out->x = w * UI_RAIL_LEFT_FRAC;
    out->y = layout_top_inset(h, 0);
    out->w = w * (UI_RAIL_RIGHT_FRAC - UI_RAIL_LEFT_FRAC);
    out->h = h - out->y - layout_bottom_inset(h);
}

float
layout_rail_category_x(float w)
{
    return w * (UI_RAIL_LEFT_FRAC + UI_RAIL_RIGHT_FRAC) * 0.5f;
}

float
layout_rail_category_y(float h, int idx, int count)
{
    float span = h * UI_RAIL_SPAN_FRAC;
    float pitch = count > 1 ? span / (float)(count - 1) : 0.0f;
    return h * UI_RAIL_FIRST_CY_FRAC + (float)idx * pitch;
}

int
layout_rail_hit_category(float w, float h, float x, float y, int count,
                         int status_mode)
{
    if (count <= 0)
        return -1;
    if (x < 0.0f || x > w * UI_RAIL_RIGHT_FRAC)
        return -1;
    if (y < layout_top_inset(h, status_mode) ||
        y > h - layout_bottom_inset(h))
        return -1;

    int best = -1;
    float best_d = 1.0e9f;
    for (int i = 0; i < count; i++) {
        float cy = layout_rail_category_y(h, i, count);
        float d = fabsf(y - cy);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    /* Reject taps far from any rail entry (e.g. top HUD). */
    if (best_d > h * 0.09f)
        return -1;
    return best;
}

void
layout_content_bounds(float w, float h, int status_mode, ui_rect *out)
{
    if (!out)
        return;
    out->x = w * UI_CONTENT_LEFT_FRAC;
    out->y = layout_top_inset(h, status_mode) + h * UI_CONTENT_PAD_FRAC;
    out->w = w * (UI_CONTENT_RIGHT_FRAC - UI_CONTENT_LEFT_FRAC);
    out->h = h - out->y - layout_bottom_inset(h) - h * UI_CONTENT_PAD_FRAC;
    if (out->h < 0.0f)
        out->h = 0.0f;
}

float
layout_content_focus_x(float w)
{
    return w * UI_CONTENT_FOCUS_X_FRAC;
}

float
layout_content_focus_y(float h)
{
    return h * UI_CONTENT_FOCUS_Y_FRAC;
}

float
layout_item_center_x(float w, int idx, float offset, float pitch)
{
    return layout_content_focus_x(w) + (float)idx * pitch - offset;
}

int
layout_item_from_x(float w, float x, float offset, float pitch, int count)
{
    if (count <= 0 || pitch <= 0.0f)
        return 0;
    int idx = (int)lroundf((x - layout_content_focus_x(w) + offset) / pitch);
    if (idx < 0)
        idx = 0;
    if (idx >= count)
        idx = count - 1;
    return idx;
}

int
layout_category_step(int current, int delta, int count)
{
    if (count <= 0)
        return 0;
    int next = (current + delta) % count;
    if (next < 0)
        next += count;
    return next;
}

float
layout_bar_fraction(float frac)
{
    if (!(frac > 0.0f))
        return 0.0f;
    if (frac > 1.0f)
        return 1.0f;
    return frac;
}

void
layout_modal_box(float w, float h, float wfrac, float hfrac, ui_rect *out)
{
    if (!out)
        return;
    if (!(wfrac > 0.0f))
        wfrac = 0.0f;
    if (wfrac > 1.0f)
        wfrac = 1.0f;
    if (!(hfrac > 0.0f))
        hfrac = 0.0f;
    if (hfrac > 1.0f)
        hfrac = 1.0f;
    out->w = w * wfrac;
    out->h = h * hfrac;
    out->x = (w - out->w) * 0.5f;
    out->y = (h - out->h) * 0.5f;
}

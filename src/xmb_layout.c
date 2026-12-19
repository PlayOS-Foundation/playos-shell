/**
 * xmb_layout.c — pure OpenXMB footer geometry (Sprint 68)
 *
 * SPDX-License-Identifier: MIT
 */

#include "xmb_layout.h"
#include "shell_tokens.h"

float
xmb_footer_badge_width(float u, float badge_text_w, int pill)
{
    if (u < 0.0f)
        u = 0.0f;
    if (badge_text_w < 0.0f)
        badge_text_w = 0.0f;
    if (pill)
        return badge_text_w + 16.0f * u;
    return XMB_HINT_CIRCLE * u;
}

float
xmb_footer_item_width(float u, float badge_text_w, float label_text_w,
                      int pill)
{
    if (label_text_w < 0.0f)
        label_text_w = 0.0f;
    return xmb_footer_badge_width(u, badge_text_w, pill) + 10.0f * u
         + label_text_w;
}

struct xmb_footer_item_layout
xmb_footer_layout_item(float x, float cy, float u, float badge_text_w,
                       float label_text_w, int pill)
{
    struct xmb_footer_item_layout out;
    (void)cy;
    if (label_text_w < 0.0f)
        label_text_w = 0.0f;

    out.badge_w = xmb_footer_badge_width(u, badge_text_w, pill);
    out.badge_cx = x + out.badge_w * 0.5f;
    out.label_x = x + out.badge_w + 10.0f * u;
    out.label_w = label_text_w;
    out.item_w = out.badge_w + 10.0f * u + label_text_w;
    return out;
}

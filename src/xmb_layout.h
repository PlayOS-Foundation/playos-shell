/**
 * xmb_layout.h — pure OpenXMB footer geometry (Sprint 68)
 *
 * Takes precomputed text widths so the geometry is host-testable without
 * Raylib or loaded fonts. xmb_ui.c measures text and feeds widths here.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_XMB_LAYOUT_H
#define PLAYOS_XMB_LAYOUT_H

struct xmb_rect {
    float x, y, w, h;
};

struct xmb_footer_item_layout {
    float badge_w;
    float badge_cx;
    float label_x;
    float label_w;
    float item_w;
};

float xmb_footer_badge_width(float u, float badge_text_w, int pill);
float xmb_footer_item_width(float u, float badge_text_w, float label_text_w,
                            int pill);
struct xmb_footer_item_layout xmb_footer_layout_item(float x, float cy,
                                                     float u,
                                                     float badge_text_w,
                                                     float label_text_w,
                                                     int pill);

#endif /* PLAYOS_XMB_LAYOUT_H */

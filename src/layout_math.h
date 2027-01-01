/**
 * layout_math.h — S60 pure layout geometry and hit-testing helpers
 *
 * No raylib dependency: compiled into the shell and the headless layout test.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_LAYOUT_MATH_H
#define PLAYOS_LAYOUT_MATH_H

#include <stdbool.h>

typedef struct ui_rect {
    float x, y, w, h;
} ui_rect;

float layout_hud_height(float h, int status_mode);
float layout_top_inset(float h, int status_mode);
float layout_hint_height(float h);
float layout_bottom_inset(float h);
void  layout_safe_area(float w, float h, int status_mode, ui_rect *out);

void  layout_rail_bounds(float w, float h, ui_rect *out);
float layout_rail_category_y(float h, int idx, int count);
float layout_rail_category_x(float w);
int   layout_rail_hit_category(float w, float h, float x, float y, int count,
                               int status_mode);

void  layout_content_bounds(float w, float h, int status_mode, ui_rect *out);
float layout_content_focus_x(float w);
float layout_content_focus_y(float h);
float layout_item_center_x(float w, int idx, float offset, float pitch);
int   layout_item_from_x(float w, float x, float offset, float pitch,
                         int count);

int   layout_category_step(int current, int delta, int count);

/* P2-S1 shared bar/modal geometry (pure, host-tested). */
float layout_bar_fraction(float frac);
void  layout_modal_box(float w, float h, float wfrac, float hfrac, ui_rect *out);

#endif /* PLAYOS_LAYOUT_MATH_H */

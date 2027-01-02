/**
 * test_layout_math.c — S60 host tests for pure layout geometry
 *
 * SPDX-License-Identifier: MIT
 */

#include "layout_math.h"
#include "shell_tokens.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

int
main(void)
{
    const float w = 1920.0f;
    const float h = 1080.0f;

    /* Safe areas: full HUD, compact, off. */
    CHECK(near(layout_hud_height(h, 0), h * UI_TOP_HUD_FRAC, 0.01f),
          "full hud height 6%");
    CHECK(near(layout_hud_height(h, 1), h * UI_TOP_HUD_FRAC, 0.01f),
          "compact hud same height");
    CHECK(near(layout_hud_height(h, 2), h * UI_TOP_SAFE_OFF_FRAC, 0.01f),
          "off safe inset 2%");
    CHECK(near(layout_hint_height(h), 0.0f, 0.01f),
          "bottom hint band removed");
    CHECK(near(layout_hud_height(200.0f, 0), UI_HUD_MIN_PX, 0.01f),
          "hud height floors at UI_HUD_MIN_PX");
    CHECK(near(layout_hud_height(600.0f, 0), 600.0f * UI_TOP_HUD_FRAC, 0.01f),
          "hud height uses fraction above floor");

    ui_rect safe;
    layout_safe_area(w, h, 0, &safe);
    CHECK(near(safe.x, w * UI_SIDE_MARGIN_FRAC, 0.01f), "safe left margin");
    CHECK(safe.y > layout_hud_height(h, 0), "safe starts below HUD");
    CHECK(safe.y + safe.h <= h, "safe area stays within screen");

    /* Rail geometry: 5 categories spread from 20% to 71.2%. */
    CHECK(near(layout_rail_category_y(h, 0, 5), h * 0.20f, 0.5f),
          "first rail category at 20%");
    CHECK(near(layout_rail_category_y(h, 4, 5), h * 0.712f, 0.5f),
          "last rail category at 71.2%");
    CHECK(near(layout_rail_category_x(w),
               w * (UI_RAIL_LEFT_FRAC + UI_RAIL_RIGHT_FRAC) * 0.5f, 0.1f),
          "rail center x");

    /* Rail hit testing. */
    int cat = layout_rail_hit_category(w, h,
                                       layout_rail_category_x(w),
                                       layout_rail_category_y(h, 2, 5),
                                       5, 0);
    CHECK(cat == 2, "hit center of category 2");
    CHECK(layout_rail_hit_category(w, h, w * 0.6f, h * 0.5f, 5, 0) == -1,
          "content x rejects rail hit");
    CHECK(layout_rail_hit_category(w, h, layout_rail_category_x(w),
                                   h * 0.04f, 5, 0) == -1,
          "HUD y rejects rail hit");
    CHECK(layout_rail_hit_category(w, h, layout_rail_category_x(w),
                                   layout_rail_category_y(h, 0, 5),
                                   5, 0) == 0,
          "hit category 0");

    /* Content geometry + item positions. */
    ui_rect content;
    layout_content_bounds(w, h, 0, &content);
    CHECK(near(content.x, w * UI_CONTENT_LEFT_FRAC, 0.01f),
          "content left 26%");
    CHECK(near(content.w, w * (UI_CONTENT_RIGHT_FRAC - UI_CONTENT_LEFT_FRAC),
               0.01f), "content width 70%");
    CHECK(near(layout_content_focus_x(w), w * UI_CONTENT_FOCUS_X_FRAC, 0.01f),
          "content focus x 60%");
    CHECK(near(layout_content_focus_y(h), h * UI_CONTENT_FOCUS_Y_FRAC, 0.01f),
          "content focus y 50%");

    float pitch = w * UI_GAME_CARD_W_FRAC;
    float offset = 2.0f * pitch;
    CHECK(near(layout_item_center_x(w, 2, offset, pitch),
               layout_content_focus_x(w), 0.01f),
          "focused item centered at focus x");
    CHECK(layout_item_from_x(w, layout_content_focus_x(w), offset, pitch, 10) == 2,
          "item hit center -> 2");
    CHECK(layout_item_from_x(w, layout_content_focus_x(w) - pitch,
                             offset, pitch, 10) == 1,
          "item hit left -> 1");
    CHECK(layout_item_from_x(w, -10000.0f, offset, pitch, 10) == 0,
          "item hit clamps low");
    CHECK(layout_item_from_x(w, 100000.0f, offset, pitch, 10) == 9,
          "item hit clamps high");
    CHECK(layout_item_from_x(w, 0.0f, 0.0f, pitch, 0) == 0,
          "empty item list safe");

    /* Category stepping wraps. */
    CHECK(layout_category_step(0, -1, 5) == 4, "category wraps backward");
    CHECK(layout_category_step(4, 1, 5) == 0, "category wraps forward");
    CHECK(layout_category_step(2, 1, 5) == 3, "category step forward");
    CHECK(layout_category_step(0, 0, 0) == 0, "empty category list safe");

    /* P2-S1: bar fill clamp + centered modal box. */
    CHECK(layout_bar_fraction(-0.5f) == 0.0f, "negative bar fraction clamps to 0");
    CHECK(layout_bar_fraction(0.0f) == 0.0f, "zero bar fraction stays 0");
    CHECK(near(layout_bar_fraction(0.5f), 0.5f, 0.0001f), "half bar fraction");
    CHECK(layout_bar_fraction(1.0f) == 1.0f, "full bar fraction");
    CHECK(layout_bar_fraction(2.0f) == 1.0f, "overflow bar fraction clamps to 1");
    CHECK(layout_bar_fraction(NAN) == 0.0f, "NaN bar fraction clamps to 0");

    ui_rect box;
    layout_modal_box(w, h, 0.52f, 0.30f, &box);
    CHECK(near(box.w, w * 0.52f, 0.01f) && near(box.h, h * 0.30f, 0.01f),
          "modal box 52% x 30%");
    CHECK(near(box.x, (w - box.w) * 0.5f, 0.01f) &&
          near(box.y, (h - box.h) * 0.5f, 0.01f), "modal box centered");
    layout_modal_box(w, h, 0.84f, 0.58f, &box);
    CHECK(near(box.w, w * 0.84f, 0.01f) && near(box.h, h * 0.58f, 0.01f) &&
          near(box.y, (h - box.h) * 0.5f, 0.01f), "installer modal box centered");
    layout_modal_box(w, h, 2.0f, -1.0f, &box);
    CHECK(box.w == w && box.h == 0.0f && near(box.x, 0.0f, 0.01f),
          "modal box fractions clamp");
    layout_modal_box(w, h, 0.5f, 0.3f, NULL);

    if (failures == 0)
        printf("test_layout_math: all checks passed\n");
    return failures ? 1 : 0;
}

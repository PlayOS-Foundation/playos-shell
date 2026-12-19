/**
 * test_xmb_layout.c — Sprint 68 host tests for pure OpenXMB footer geometry
 *
 * SPDX-License-Identifier: MIT
 */

#include "xmb_layout.h"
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
    struct xmb_footer_item_layout l;

    /* 1280x720 reference (u = 1.0). */
    CHECK(near(xmb_footer_badge_width(1.0f, 17.0f, 0), XMB_HINT_CIRCLE, 0.001f),
          "circle badge ignores text width");
    CHECK(near(xmb_footer_badge_width(1.0f, 17.0f, 1), 17.0f + 16.0f, 0.001f),
          "pill badge adds 16u");
    CHECK(near(xmb_footer_item_width(1.0f, 17.0f, 40.0f, 0),
               XMB_HINT_CIRCLE + 10.0f + 40.0f, 0.001f),
          "circle item width");

    l = xmb_footer_layout_item(100.0f, 680.0f, 1.0f, 17.0f, 40.0f, 0);
    CHECK(near(l.badge_w, XMB_HINT_CIRCLE, 0.001f), "layout circle badge w");
    CHECK(near(l.badge_cx, 100.0f + XMB_HINT_CIRCLE * 0.5f, 0.001f),
          "layout badge center");
    CHECK(near(l.label_x, 100.0f + XMB_HINT_CIRCLE + 10.0f, 0.001f),
          "layout label x");
    CHECK(near(l.label_w, 40.0f, 0.001f), "layout label w");
    CHECK(near(l.item_w, l.label_x - 100.0f + 40.0f, 0.001f),
          "layout item width");

    /* 1920x1080 (u = H/720 = 1.5). */
    CHECK(near(xmb_footer_badge_width(1.5f, 20.0f, 0),
               XMB_HINT_CIRCLE * 1.5f, 0.001f),
          "circle badge scales with u");
    CHECK(near(xmb_footer_badge_width(1.5f, 20.0f, 1), 20.0f + 24.0f, 0.001f),
          "pill badge 16u at 1080p");
    CHECK(near(xmb_footer_item_width(1.5f, 20.0f, 60.0f, 1),
              20.0f + 24.0f + 15.0f + 60.0f, 0.001f),
          "pill item width at 1080p");

    l = xmb_footer_layout_item(48.0f, 1020.0f, 1.5f, 20.0f, 60.0f, 1);
    CHECK(near(l.badge_w, 44.0f, 0.001f), "layout pill badge w 1080p");
    CHECK(near(l.badge_cx, 48.0f + 22.0f, 0.001f), "layout pill center 1080p");
    CHECK(near(l.label_x, 48.0f + 44.0f + 15.0f, 0.001f),
          "layout pill label x 1080p");
    CHECK(near(l.item_w, 44.0f + 15.0f + 60.0f, 0.001f),
          "layout pill item width 1080p");

    /* Safety: zero/negative inputs never produce negative geometry. */
    CHECK(xmb_footer_badge_width(-1.0f, 10.0f, 1) >= 0.0f,
          "negative u clamps");
    CHECK(xmb_footer_badge_width(1.0f, 10.0f, 1) > 0.0f,
          "pill width stays positive");
    CHECK(xmb_footer_item_width(1.0f, -5.0f, -7.0f, 0) >= 0.0f,
          "negative widths clamp");
    l = xmb_footer_layout_item(0.0f, 0.0f, 1.0f, -5.0f, -7.0f, 0);
    CHECK(l.badge_w >= 0.0f && l.label_w >= 0.0f && l.item_w >= 0.0f,
          "negative layout widths clamp");
    CHECK(near(l.badge_cx, l.badge_w * 0.5f, 0.001f),
          "zero x badge center");

    if (failures == 0)
        printf("test_xmb_layout: all checks passed\n");
    return failures ? 1 : 0;
}

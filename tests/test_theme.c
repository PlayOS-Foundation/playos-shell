/**
 * test_theme.c — host tests for palettes, accents and font sizing (S36)
 *
 * SPDX-License-Identifier: MIT
 */

#include "media_bar.h"
#include "media_bar_theme.h"
#include "ui_metrics.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
near(float a, float b)
{
    return fabsf(a - b) < 0.02f;
}

int
main(void)
{
    float r, g, b;

    /* Palettes + fallback. */
    CHECK(media_bar_theme_apply("midnight") == 0, "apply midnight");
    CHECK(strcmp(media_bar_theme_id(), "midnight") == 0, "id midnight");
    CHECK(near(media_bar_theme_get()->bg_b, 0.31f), "midnight navy bg");

    CHECK(media_bar_theme_apply("bogus") != 0, "unknown palette rejected");
    CHECK(strcmp(media_bar_theme_id(), "midnight") == 0,
          "unknown palette leaves the active one");

    CHECK(media_bar_theme_apply("high-contrast") == 0, "apply contrast");
    CHECK(near(media_bar_theme_get()->bg_r, 0.0f), "contrast black bg");

    /* Accents. */
    CHECK(media_bar_theme_apply("blue") == 0, "back to blue");
    CHECK(media_bar_accent_apply("auto") == 0, "accent auto");

    media_bar_accent_rgb(MEDIA_BAR_GAMES, &r, &g, &b);
    CHECK(near(r, 0.24f) && near(g, 0.62f) && near(b, 0.95f),
          "auto games accent");
    media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &r, &g, &b);
    CHECK(near(r, 0.65f) && near(g, 0.45f) && near(b, 0.95f),
          "auto settings accent");

    CHECK(media_bar_accent_apply("teal") == 0, "fixed teal");
    media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &r, &g, &b);
    CHECK(near(r, 0.20f) && near(g, 0.75f) && near(b, 0.65f),
          "fixed accent is category-independent");
    CHECK(media_bar_accent_apply("bogus") != 0, "unknown accent rejected");

    /* High-contrast lifts the accent. */
    media_bar_theme_apply("high-contrast");
    media_bar_accent_apply("auto");
    media_bar_accent_rgb(MEDIA_BAR_GAMES, &r, &g, &b);
    CHECK(r > 0.50f, "contrast accent lifted");

    /* Font size snapping. */
    CHECK(render_font_size(7.65f) == 48, "title 53.5 -> 48");
    CHECK(render_font_size(4.50f) == 32, "body 31.5 -> 32");
    CHECK(render_font_size(3.78f) == 24, "hint 26.5 -> 24");
    CHECK(render_font_size(5.90f) == 48, "status 41.3 -> 48");
    CHECK(render_font_spacing(96) == 6.0f, "spacing 96/16");
    CHECK(render_font_spacing(16) == 1.0f, "spacing floor");

    if (failures == 0)
        printf("test_theme: all checks passed\n");
    return failures ? 1 : 0;
}

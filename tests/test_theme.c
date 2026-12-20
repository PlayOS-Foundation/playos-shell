/**
 * test_theme.c — host tests for palettes, accents and font sizing (S36)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_theme.h"
#include "shell_tokens.h"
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
    CHECK(shell_theme_apply("midnight") == 0, "apply midnight");
    CHECK(strcmp(shell_theme_id(), "midnight") == 0, "id midnight");
    CHECK(near(shell_theme_get()->bg_b, 0.16f), "midnight navy bg (XMB deep)");

    CHECK(shell_theme_apply("bogus") != 0, "unknown palette rejected");
    CHECK(strcmp(shell_theme_id(), "midnight") == 0,
          "unknown palette leaves the active one");

    CHECK(shell_theme_apply("high-contrast") == 0, "apply contrast");
    CHECK(near(shell_theme_get()->bg_r, 0.0f), "contrast black bg");

    /* Accents. */
    CHECK(shell_theme_apply("blue") == 0, "back to blue");
    CHECK(shell_accent_apply("auto") == 0, "accent auto");

    shell_accent_rgb(SHELL_THEME_SLOT_GAMES, &r, &g, &b);
    CHECK(near(r, 0.24f) && near(g, 0.62f) && near(b, 0.95f),
          "auto games accent");
    shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &r, &g, &b);
    CHECK(near(r, 0.65f) && near(g, 0.45f) && near(b, 0.95f),
          "auto settings accent");

    CHECK(shell_accent_apply("teal") == 0, "fixed teal");
    shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &r, &g, &b);
    CHECK(near(r, 0.20f) && near(g, 0.75f) && near(b, 0.65f),
          "fixed accent is category-independent");
    CHECK(shell_accent_apply("bogus") != 0, "unknown accent rejected");

    /* High-contrast lifts the accent. */
    shell_theme_apply("high-contrast");
    shell_accent_apply("auto");
    shell_accent_rgb(SHELL_THEME_SLOT_GAMES, &r, &g, &b);
    CHECK(r > 0.50f, "contrast accent lifted");

    /* Ordered palette/accent descriptors (S72): single source for Settings. */
    CHECK(shell_palette_count() == 5, "five palettes");
    CHECK(shell_palette_at(-1) == NULL && shell_palette_at(5) == NULL,
          "palette bounds checked");
    CHECK(strcmp(shell_palette_at(0)->id, "blue") == 0 &&
          strcmp(shell_palette_at(0)->label, "Blue") == 0 &&
          strcmp(shell_palette_at(2)->id, "high-contrast") == 0 &&
          strcmp(shell_palette_at(2)->label, "Contrast") == 0 &&
          strcmp(shell_palette_at(4)->id, "midnight") == 0,
          "palette order/labels");
    for (int i = 0; i < shell_palette_count(); i++) {
        const struct shell_palette_desc *d = shell_palette_at(i);
        CHECK(d != NULL, "palette desc present");
        if (!d)
            continue;
        CHECK(shell_theme_apply(d->id) == 0, "apply palette by descriptor");
        CHECK(shell_palette_index() == i, "palette index tracks apply");
        CHECK(near(shell_theme_get()->bg_b, xmb_colors()->bg_deep_b),
              "classic bg matches XMB deep");
        CHECK(near(shell_theme_get()->text_r, xmb_colors()->on_surf_r) &&
              near(shell_theme_get()->dim_g, xmb_colors()->on_surf_var_g),
              "classic text/dim match XMB");
        CHECK(near(shell_theme_get()->focus_r, xmb_colors()->focus_r),
              "classic focus matches XMB focus");
        CHECK(strcmp(shell_theme_id(), d->id) == 0, "theme id matches");
    }
    CHECK(shell_theme_apply("blue") == 0 && shell_palette_index() == 0,
          "reset blue palette");
    CHECK(xmb_colors()->bg_deep_b > 0.15f, "blue XMB tokens");

    /* S80: OpenXMB color tokens follow the active palette and accent. */
    CHECK(shell_theme_apply("high-contrast") == 0, "xmb contrast");
    CHECK(xmb_colors()->bg_deep_r == 0.0f && xmb_colors()->on_surf_r == 1.0f,
          "contrast XMB tokens");
    CHECK(shell_theme_apply("midnight") == 0, "xmb midnight");
    CHECK(xmb_colors()->bg_deep_b > 0.10f && xmb_colors()->bg_deep_b < 0.30f,
          "midnight XMB background");
    shell_accent_apply("teal");
    CHECK(near(xmb_colors()->primary_g, 0.75f * 0.65f + 0.35f),
          "fixed accent drives XMB primary");
    CHECK(near(shell_theme_get()->accent_r, xmb_colors()->primary_r) &&
          near(shell_theme_get()->accent_g, xmb_colors()->primary_g) &&
          near(shell_theme_get()->accent_b, xmb_colors()->primary_b),
          "classic accent matches XMB primary for fixed accent");
    shell_accent_apply("auto");
    shell_theme_apply("blue");
    CHECK(near(xmb_colors()->bg_deep_b, 0.180392f), "blue XMB restored");

    CHECK(shell_accent_count() == 5, "five accents");
    CHECK(shell_accent_at(-1) == NULL && shell_accent_at(5) == NULL,
          "accent bounds checked");
    CHECK(strcmp(shell_accent_at(0)->id, "auto") == 0 &&
          shell_accent_at(0)->is_auto &&
          strcmp(shell_accent_at(1)->label, "Blue") == 0 &&
          strcmp(shell_accent_at(4)->id, "violet") == 0,
          "accent order/labels/auto flag");
    for (int i = 0; i < shell_accent_count(); i++) {
        const struct shell_accent_desc *a = shell_accent_at(i);
        CHECK(a != NULL, "accent desc present");
        if (!a)
            continue;
        CHECK(shell_accent_apply(a->id) == 0, "apply accent by descriptor");
        CHECK(shell_accent_index() == i, "accent index tracks apply");
        CHECK(strcmp(shell_accent_id(), a->id) == 0, "accent id matches");
        if (!a->is_auto) {
            shell_accent_rgb(SHELL_THEME_SLOT_GAMES, &r, &g, &b);
            CHECK(near(r, a->r) && near(g, a->g) && near(b, a->b),
                  "fixed accent matches descriptor");
        }
    }
    CHECK(shell_accent_apply("auto") == 0 && shell_accent_index() == 0,
          "reset auto accent");

    /* S79: nearest-even quantization with a 16 px floor + text scale. */
    ui_metrics_set_text_scale(1.0f);
    CHECK(render_font_size(7.65f) == 54, "title 53.55 -> 54");
    CHECK(render_font_size(4.50f) == 32, "body 31.5 -> 32");
    CHECK(render_font_size(3.78f) == 26, "hint 26.46 -> 26");
    CHECK(render_font_size(5.90f) == 42, "status 41.3 -> 42");
    CHECK(render_font_size(2.85f) == 20, "meta 19.95 -> 20");
    CHECK(render_font_size(9.10f) == 64, "display 63.7 -> 64");
    CHECK(render_font_size(1.0f) == 16, "small floor 16");
    CHECK(render_font_size(2.0f) == 16, "floor below 16");
    ui_metrics_set_text_scale(1.10f);
    CHECK(render_font_size(2.85f) == 22, "110% meta 19.95 -> 22");
    CHECK(render_font_size(3.0f) == 24, "110% small 21 -> 24");
    ui_metrics_set_text_scale(1.20f);
    CHECK(render_font_size(2.85f) == 24, "120% meta 19.95 -> 24");
    CHECK(render_font_size(4.50f) == 38, "120% body 31.5 -> 38");
    ui_metrics_set_text_scale(1.0f);
    CHECK(near(render_font_spacing(96), 2.88f), "spacing 96*0.03");
    CHECK(near(render_font_spacing(16), 0.5f), "spacing floor");
    CHECK(near(render_font_spacing(40), 1.2f), "spacing 40*0.03");

    if (failures == 0)
        printf("test_theme: all checks passed\n");
    return failures ? 1 : 0;
}

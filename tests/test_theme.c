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

static float
contrast_channel(float c)
{
    if (c <= 0.03928f)
        return c / 12.92f;
    return powf((c + 0.055f) / 1.055f, 2.4f);
}

static float
contrast_ratio(float r1, float g1, float b1, float r2, float g2, float b2)
{
    float l1 = 0.2126f * contrast_channel(r1) + 0.7152f * contrast_channel(g1)
             + 0.0722f * contrast_channel(b1);
    float l2 = 0.2126f * contrast_channel(r2) + 0.7152f * contrast_channel(g2)
             + 0.0722f * contrast_channel(b2);
    float hi = l1 > l2 ? l1 : l2;
    float lo = l1 > l2 ? l2 : l1;
    return (hi + 0.05f) / (lo + 0.05f);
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

    /* P1-S3: single effective accent for tokens, shell_accent_rgb() and the
     * classic theme; the high-contrast lift applies once; a fixed accent owns
     * the focus ring. */
    {
        static const float k_auto_slots[SHELL_THEME_SLOT_COUNT][3] = {
            { 0.24f, 0.62f, 0.95f },   /* games */
            { 0.65f, 0.45f, 0.95f },   /* settings */
            { 0.20f, 0.75f, 0.65f },   /* network */
            { 0.95f, 0.68f, 0.25f },   /* system */
            { 0.95f, 0.38f, 0.36f },   /* power */
        };
        static const float k_auto_default[3] = { 0.30f, 0.60f, 1.00f };

        for (int pi = 0; pi < shell_palette_count(); pi++) {
            const struct shell_palette_desc *pd = shell_palette_at(pi);
            int hc;
            float base_glow[3], base_wave[3], base_primary[3], base_focus[3];

            CHECK(pd != NULL, "matrix: palette desc");
            if (!pd)
                continue;
            hc = strcmp(pd->id, "high-contrast") == 0;
            CHECK(shell_theme_apply(pd->id) == 0, "matrix: apply palette");
            CHECK(shell_accent_apply("auto") == 0, "matrix: apply auto");

            base_glow[0] = xmb_colors()->glow_cyan_r;
            base_glow[1] = xmb_colors()->glow_cyan_g;
            base_glow[2] = xmb_colors()->glow_cyan_b;
            base_wave[0] = xmb_colors()->wave_r;
            base_wave[1] = xmb_colors()->wave_g;
            base_wave[2] = xmb_colors()->wave_b;
            base_primary[0] = xmb_colors()->primary_r;
            base_primary[1] = xmb_colors()->primary_g;
            base_primary[2] = xmb_colors()->primary_b;
            base_focus[0] = xmb_colors()->focus_r;
            base_focus[1] = xmb_colors()->focus_g;
            base_focus[2] = xmb_colors()->focus_b;
            CHECK(near(shell_theme_get()->accent_r, xmb_colors()->primary_r) &&
                  near(shell_theme_get()->accent_g, xmb_colors()->primary_g) &&
                  near(shell_theme_get()->accent_b, xmb_colors()->primary_b),
                  "matrix: classic accent matches XMB primary (auto)");
            CHECK(near(shell_theme_get()->focus_r, xmb_colors()->focus_r) &&
                  near(shell_theme_get()->focus_g, xmb_colors()->focus_g) &&
                  near(shell_theme_get()->focus_b, xmb_colors()->focus_b),
                  "matrix: classic focus matches XMB focus (auto)");

            for (int ai = 0; ai < shell_accent_count(); ai++) {
                const struct shell_accent_desc *ad = shell_accent_at(ai);

                CHECK(ad != NULL, "matrix: accent desc");
                if (!ad)
                    continue;
                CHECK(shell_accent_apply(ad->id) == 0, "matrix: apply accent");

                if (ad->is_auto) {
                    for (int slot = 0; slot < SHELL_THEME_SLOT_COUNT; slot++) {
                        float er = k_auto_slots[slot][0];
                        float eg = k_auto_slots[slot][1];
                        float eb = k_auto_slots[slot][2];

                        if (hc) {
                            er = er * 0.60f + 0.40f;
                            eg = eg * 0.60f + 0.40f;
                            eb = eb * 0.60f + 0.40f;
                        }
                        shell_accent_rgb(slot, &r, &g, &b);
                        CHECK(near(r, er) && near(g, eg) && near(b, eb),
                              "matrix: auto slot effective colour");
                    }
                    {
                        float er = k_auto_default[0];
                        float eg = k_auto_default[1];
                        float eb = k_auto_default[2];

                        if (hc) {
                            er = er * 0.60f + 0.40f;
                            eg = eg * 0.60f + 0.40f;
                            eb = eb * 0.60f + 0.40f;
                        }
                        shell_accent_rgb(99, &r, &g, &b);
                        CHECK(near(r, er) && near(g, eg) && near(b, eb),
                              "matrix: auto default slot fallback");
                    }
                    CHECK(near(xmb_colors()->glow_cyan_r, base_glow[0]) &&
                          near(xmb_colors()->glow_cyan_g, base_glow[1]) &&
                          near(xmb_colors()->glow_cyan_b, base_glow[2]) &&
                          near(xmb_colors()->wave_r, base_wave[0]) &&
                          near(xmb_colors()->wave_g, base_wave[1]) &&
                          near(xmb_colors()->wave_b, base_wave[2]) &&
                          near(xmb_colors()->primary_r, base_primary[0]) &&
                          near(xmb_colors()->primary_g, base_primary[1]) &&
                          near(xmb_colors()->primary_b, base_primary[2]) &&
                          near(xmb_colors()->focus_r, base_focus[0]) &&
                          near(xmb_colors()->focus_g, base_focus[1]) &&
                          near(xmb_colors()->focus_b, base_focus[2]),
                          "matrix: auto accent leaves palette tokens unchanged");
                } else {
                    float er = ad->r, eg = ad->g, eb = ad->b;

                    if (hc) {
                        er = er * 0.60f + 0.40f;
                        eg = eg * 0.60f + 0.40f;
                        eb = eb * 0.60f + 0.40f;
                    }
                    for (int slot = 0; slot < SHELL_THEME_SLOT_COUNT; slot++) {
                        shell_accent_rgb(slot, &r, &g, &b);
                        CHECK(near(r, er) && near(g, eg) && near(b, eb),
                              "matrix: fixed accent ignores slot");
                    }
                    CHECK(near(xmb_colors()->glow_cyan_r, er) &&
                          near(xmb_colors()->glow_cyan_g, eg) &&
                          near(xmb_colors()->glow_cyan_b, eb),
                          "matrix: fixed accent drives glow_cyan");
                    CHECK(near(xmb_colors()->wave_r, er) &&
                          near(xmb_colors()->wave_g, eg) &&
                          near(xmb_colors()->wave_b, eb),
                          "matrix: fixed accent drives wave");
                    CHECK(near(xmb_colors()->focus_r, er) &&
                          near(xmb_colors()->focus_g, eg) &&
                          near(xmb_colors()->focus_b, eb),
                          "matrix: fixed accent drives XMB focus");
                    CHECK(near(shell_theme_get()->focus_r, er) &&
                          near(shell_theme_get()->focus_g, eg) &&
                          near(shell_theme_get()->focus_b, eb),
                          "matrix: fixed accent drives classic focus");
                    CHECK(near(xmb_colors()->primary_r, er * 0.65f + 0.35f) &&
                          near(xmb_colors()->primary_g, eg * 0.65f + 0.35f) &&
                          near(xmb_colors()->primary_b, eb * 0.65f + 0.35f),
                          "matrix: primary is the 0.35 white mix");
                    CHECK(near(shell_theme_get()->accent_r, xmb_colors()->primary_r) &&
                          near(shell_theme_get()->accent_g, xmb_colors()->primary_g) &&
                          near(shell_theme_get()->accent_b, xmb_colors()->primary_b),
                          "matrix: classic accent matches XMB primary");
                }
            }
        }
        CHECK(shell_accent_apply("auto") == 0, "matrix: reset auto accent");
        CHECK(shell_theme_apply("blue") == 0, "matrix: reset blue palette");
    }

    /* P2-S3: WCAG contrast thresholds across the palette × accent matrix. */
    for (int pi = 0; pi < shell_palette_count(); pi++) {
        const struct shell_palette_desc *pd = shell_palette_at(pi);
        const struct shell_theme *th;

        CHECK(pd != NULL, "contrast: palette desc");
        if (!pd)
            continue;
        CHECK(shell_theme_apply(pd->id) == 0, "contrast: apply palette");
        th = shell_theme_get();
        for (int ai = 0; ai < shell_accent_count(); ai++) {
            const struct shell_accent_desc *ad = shell_accent_at(ai);
            const struct xmb_colors *xc;

            CHECK(ad != NULL, "contrast: accent desc");
            if (!ad)
                continue;
            CHECK(shell_accent_apply(ad->id) == 0, "contrast: apply accent");
            xc = xmb_colors();
            CHECK(contrast_ratio(xc->on_surf_r, xc->on_surf_g, xc->on_surf_b,
                                 xc->bg_deep_r, xc->bg_deep_g,
                                 xc->bg_deep_b) >= 7.0f,
                  "contrast: on_surf vs bg >= 7:1");
            CHECK(contrast_ratio(xc->on_surf_var_r, xc->on_surf_var_g,
                                 xc->on_surf_var_b, xc->surf_cont_r,
                                 xc->surf_cont_g, xc->surf_cont_b) >= 4.5f,
                  "contrast: on_surf_var vs surface >= 4.5:1");
            CHECK(contrast_ratio(xc->outline_r, xc->outline_g, xc->outline_b,
                                 xc->surf_cont_r, xc->surf_cont_g,
                                 xc->surf_cont_b) >= 3.0f,
                  "contrast: outline vs surface >= 3:1");
            CHECK(contrast_ratio(xc->focus_r, xc->focus_g, xc->focus_b,
                                 xc->surf_cont_r, xc->surf_cont_g,
                                 xc->surf_cont_b) >= 3.0f,
                  "contrast: focus vs surface >= 3:1");
            CHECK(contrast_ratio(th->text_r, th->text_g, th->text_b,
                                 th->bg_r, th->bg_g, th->bg_b) >= 4.5f,
                  "contrast: classic text vs bg >= 4.5:1");
            CHECK(contrast_ratio(th->dim_r, th->dim_g, th->dim_b,
                                 th->bg_r, th->bg_g, th->bg_b) >= 4.5f,
                  "contrast: classic dim vs bg >= 4.5:1");
        }
    }
    CHECK(shell_accent_apply("auto") == 0, "contrast: reset auto accent");
    CHECK(shell_theme_apply("blue") == 0, "contrast: reset blue palette");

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

    /* P2-S6: design tokens, xmb_px helper and pixel constants. */
    CHECK(near(xmb_px(XMB_TOPBAR_PILL_H, 0.5f), 21.0f),
          "xmb_px scales topbar pill token");
    CHECK(near(XMB_TOPBAR_PILL_H, 42.0f) && near(XMB_TOPBAR_NAV_H, 34.0f) &&
          near(XMB_TOPBAR_NAV_PAD_X, 16.0f) && near(XMB_TOPBAR_GAP, 16.0f) &&
          near(XMB_TOPBAR_RADIUS, 6.0f) &&
          near(XMB_TOPBAR_SETTINGS_ICON, 24.0f) &&
          near(XMB_TOPBAR_AVATAR, 30.0f) &&
          near(XMB_TOPBAR_AVATAR_ICON, 20.0f) &&
          near(XMB_TOPBAR_USER_GAP, 8.0f) &&
          near(XMB_TOPBAR_GLOW_INNER, 1.8f) &&
          near(XMB_TOPBAR_GLOW_OUTER, 3.2f),
          "topbar token values");
    CHECK(near(UI_MODAL_RADIUS_FACTOR, 1.8f), "modal radius factor token");
    CHECK(near(UI_HUD_MIN_PX, 24.0f) && near(UI_SDF_AA_PAD_PX, 2.0f),
          "pixel token values");

    if (failures == 0)
        printf("test_theme: all checks passed\n");
    return failures ? 1 : 0;
}

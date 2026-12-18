/**
 * media_bar_theme.c — Media Bar palette and original category glyphs
 *
 * The glyphs are deliberately simple and self-drawn: no external assets, no
 * Sony-derived iconography. They can be replaced without touching the layout.
 *
 * SPDX-License-Identifier: MIT
 */

#include "media_bar.h"
#include "media_bar_theme.h"

#include <string.h>


static const struct media_bar_theme k_blue = {
    .bg_r = 0.030f, .bg_g = 0.050f, .bg_b = 0.100f,
    .text_r = 0.930f, .text_g = 0.950f, .text_b = 1.000f,
    .dim_r = 0.430f, .dim_g = 0.490f, .dim_b = 0.610f,
    .accent_r = 0.300f, .accent_g = 0.600f, .accent_b = 1.000f,
    .focus_r = 0.850f, .focus_g = 0.920f, .focus_b = 1.000f,
};

static const struct media_bar_theme k_dark = {
    .bg_r = 0.025f, .bg_g = 0.025f, .bg_b = 0.035f,
    .text_r = 0.940f, .text_g = 0.940f, .text_b = 0.960f,
    .dim_r = 0.500f, .dim_g = 0.510f, .dim_b = 0.560f,
    .accent_r = 0.910f, .accent_g = 0.700f, .accent_b = 0.350f,
    .focus_r = 0.950f, .focus_g = 0.790f, .focus_b = 0.450f,
};

static const struct media_bar_theme k_contrast = {
    .bg_r = 0.000f, .bg_g = 0.000f, .bg_b = 0.000f,
    .text_r = 1.000f, .text_g = 1.000f, .text_b = 1.000f,
    .dim_r = 0.720f, .dim_g = 0.720f, .dim_b = 0.720f,
    .accent_r = 1.000f, .accent_g = 0.850f, .accent_b = 0.200f,
    .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
};

static const struct media_bar_theme k_oled = {
    .bg_r = 0.000f, .bg_g = 0.000f, .bg_b = 0.000f,
    .text_r = 0.980f, .text_g = 0.980f, .text_b = 0.980f,
    .dim_r = 0.550f, .dim_g = 0.550f, .dim_b = 0.600f,
    .accent_r = 0.300f, .accent_g = 0.600f, .accent_b = 1.000f,
    .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
};

static const struct media_bar_theme k_midnight = {
    .bg_r = 0.020f, .bg_g = 0.040f, .bg_b = 0.310f,
    .text_r = 0.780f, .text_g = 0.830f, .text_b = 0.910f,
    .dim_r = 0.450f, .dim_g = 0.500f, .dim_b = 0.620f,
    .accent_r = 0.350f, .accent_g = 0.750f, .accent_b = 0.950f,
    .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
};

static const struct media_bar_theme *g_active = &k_blue;
static const char *g_theme_id = "blue";
static const char *g_accent_id = "auto";

const struct media_bar_theme *
media_bar_theme_get(void)
{
    return g_active;
}

const char *
media_bar_theme_id(void)
{
    return g_theme_id;
}

int
media_bar_theme_apply(const char *id)
{
    if (!id)
        return -1;

    if (strcmp(id, "blue") == 0) {
        g_active = &k_blue;
        g_theme_id = "blue";
    } else if (strcmp(id, "dark") == 0) {
        g_active = &k_dark;
        g_theme_id = "dark";
    } else if (strcmp(id, "high-contrast") == 0) {
        g_active = &k_contrast;
        g_theme_id = "high-contrast";
    } else if (strcmp(id, "oled") == 0) {
        g_active = &k_oled;
        g_theme_id = "oled";
    } else if (strcmp(id, "midnight") == 0) {
        g_active = &k_midnight;
        g_theme_id = "midnight";
    } else {
        return -1;
    }
    return 0;
}

const char *
media_bar_accent_id(void)
{
    return g_accent_id;
}

int
media_bar_accent_apply(const char *id)
{
    if (!id)
        return -1;
    if (strcmp(id, "auto") == 0)      g_accent_id = "auto";
    else if (strcmp(id, "blue") == 0) g_accent_id = "blue";
    else if (strcmp(id, "teal") == 0) g_accent_id = "teal";
    else if (strcmp(id, "amber") == 0) g_accent_id = "amber";
    else if (strcmp(id, "violet") == 0) g_accent_id = "violet";
    else return -1;
    return 0;
}

static void
fixed_accent(char id, float *r, float *g, float *b)
{
    switch (id) {
    case 'b': *r = 0.24f; *g = 0.62f; *b = 0.95f; break;  /* blue */
    case 't': *r = 0.20f; *g = 0.75f; *b = 0.65f; break;  /* teal */
    case 'a': *r = 0.95f; *g = 0.68f; *b = 0.25f; break;  /* amber */
    case 'v': *r = 0.65f; *g = 0.45f; *b = 0.95f; break;  /* violet */
    default:  *r = 0.30f; *g = 0.60f; *b = 1.00f; break;
    }
}

void
media_bar_accent_rgb(int category, float *r, float *g, float *b)
{
    if (!r || !g || !b)
        return;

    if (strcmp(g_accent_id, "auto") != 0) {
        fixed_accent(g_accent_id[0], r, g, b);
    } else {
        switch (category) {
        case MEDIA_BAR_GAMES:    *r = 0.24f; *g = 0.62f; *b = 0.95f; break;
        case MEDIA_BAR_SETTINGS: *r = 0.65f; *g = 0.45f; *b = 0.95f; break;
        case MEDIA_BAR_NETWORK:  *r = 0.20f; *g = 0.75f; *b = 0.65f; break;
        case MEDIA_BAR_SYSTEM:   *r = 0.95f; *g = 0.68f; *b = 0.25f; break;
        case MEDIA_BAR_POWER:    *r = 0.95f; *g = 0.38f; *b = 0.36f; break;
        default:                 *r = 0.30f; *g = 0.60f; *b = 1.00f; break;
        }
    }

    /* Keep chrome visible on the high-contrast palette. */
    if (g_active == &k_contrast) {
        *r = *r * 0.60f + 0.40f;
        *g = *g * 0.60f + 0.40f;
        *b = *b * 0.60f + 0.40f;
    }
}


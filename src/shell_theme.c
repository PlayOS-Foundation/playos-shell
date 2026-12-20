/**
 * shell_theme.c — shell palette/accent registry (Sprint 71; descriptors in
 * Sprint 72)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_theme.h"
#include "shell_tokens.h"

#include <string.h>

static const struct shell_palette_desc k_palettes[] = {
    {
        .id = "blue",
        .label = "Blue",
        .colors = {
            .bg_r = 0.030f, .bg_g = 0.050f, .bg_b = 0.100f,
            .text_r = 0.930f, .text_g = 0.950f, .text_b = 1.000f,
            .dim_r = 0.430f, .dim_g = 0.490f, .dim_b = 0.610f,
            .accent_r = 0.300f, .accent_g = 0.600f, .accent_b = 1.000f,
            .focus_r = 0.850f, .focus_g = 0.920f, .focus_b = 1.000f,
        },
    },
    {
        .id = "dark",
        .label = "Dark",
        .colors = {
            .bg_r = 0.025f, .bg_g = 0.025f, .bg_b = 0.035f,
            .text_r = 0.940f, .text_g = 0.940f, .text_b = 0.960f,
            .dim_r = 0.500f, .dim_g = 0.510f, .dim_b = 0.560f,
            .accent_r = 0.910f, .accent_g = 0.700f, .accent_b = 0.350f,
            .focus_r = 0.950f, .focus_g = 0.790f, .focus_b = 0.450f,
        },
    },
    {
        .id = "high-contrast",
        .label = "Contrast",
        .colors = {
            .bg_r = 0.000f, .bg_g = 0.000f, .bg_b = 0.000f,
            .text_r = 1.000f, .text_g = 1.000f, .text_b = 1.000f,
            .dim_r = 0.720f, .dim_g = 0.720f, .dim_b = 0.720f,
            .accent_r = 1.000f, .accent_g = 0.850f, .accent_b = 0.200f,
            .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
        },
    },
    {
        .id = "oled",
        .label = "OLED",
        .colors = {
            .bg_r = 0.000f, .bg_g = 0.000f, .bg_b = 0.000f,
            .text_r = 0.980f, .text_g = 0.980f, .text_b = 0.980f,
            .dim_r = 0.550f, .dim_g = 0.550f, .dim_b = 0.600f,
            .accent_r = 0.300f, .accent_g = 0.600f, .accent_b = 1.000f,
            .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
        },
    },
    {
        .id = "midnight",
        .label = "Midnight",
        .colors = {
            .bg_r = 0.020f, .bg_g = 0.040f, .bg_b = 0.310f,
            .text_r = 0.780f, .text_g = 0.830f, .text_b = 0.910f,
            .dim_r = 0.450f, .dim_g = 0.500f, .dim_b = 0.620f,
            .accent_r = 0.350f, .accent_g = 0.750f, .accent_b = 0.950f,
            .focus_r = 1.000f, .focus_g = 1.000f, .focus_b = 1.000f,
        },
    },
};

static const struct shell_accent_desc k_accents[] = {
    { "auto",   "Auto",   1, 0.00f, 0.00f, 0.00f },
    { "blue",   "Blue",   0, 0.24f, 0.62f, 0.95f },
    { "teal",   "Teal",   0, 0.20f, 0.75f, 0.65f },
    { "amber",  "Amber",  0, 0.95f, 0.68f, 0.25f },
    { "violet", "Violet", 0, 0.65f, 0.45f, 0.95f },
};

static const struct xmb_colors k_xmb_palettes[] = {
    { /* blue */
        0.023529f, 0.078431f, 0.180392f,
        0.043137f, 0.145098f, 0.313725f,
        0.050980f, 0.141176f, 0.282353f,
        0.219608f, 0.713725f, 1.000000f,
        0.901961f, 0.949020f, 1.000000f,
        0.929412f, 0.945098f, 0.968627f,
        0.745098f, 0.784314f, 0.823529f,
        0.541176f, 0.690196f, 0.807843f,
        0.137255f, 0.290196f, 0.396078f,
        0.058824f, 0.152941f, 0.321569f,
        0.043137f, 0.125490f, 0.266667f,
        0.082353f, 0.196078f, 0.388235f,
        0.564706f, 0.811765f, 1.000000f,
        0.298039f, 0.760784f, 1.000000f,
    },
    { /* dark */
        0.020000f, 0.020000f, 0.028000f,
        0.045000f, 0.045000f, 0.062000f,
        0.060000f, 0.060000f, 0.080000f,
        0.950000f, 0.720000f, 0.350000f,
        0.980000f, 0.920000f, 0.780000f,
        0.940000f, 0.940000f, 0.960000f,
        0.700000f, 0.700000f, 0.740000f,
        0.620000f, 0.580000f, 0.520000f,
        0.200000f, 0.190000f, 0.170000f,
        0.070000f, 0.070000f, 0.090000f,
        0.045000f, 0.045000f, 0.060000f,
        0.120000f, 0.115000f, 0.140000f,
        1.000000f, 0.840000f, 0.520000f,
        0.960000f, 0.740000f, 0.380000f,
    },
    { /* high-contrast */
        0.000000f, 0.000000f, 0.000000f,
        0.020000f, 0.020000f, 0.020000f,
        0.060000f, 0.060000f, 0.060000f,
        1.000000f, 0.900000f, 0.200000f,
        1.000000f, 1.000000f, 1.000000f,
        1.000000f, 1.000000f, 1.000000f,
        0.820000f, 0.820000f, 0.820000f,
        0.850000f, 0.850000f, 0.850000f,
        0.420000f, 0.420000f, 0.420000f,
        0.040000f, 0.040000f, 0.040000f,
        0.020000f, 0.020000f, 0.020000f,
        0.100000f, 0.100000f, 0.100000f,
        1.000000f, 0.920000f, 0.350000f,
        1.000000f, 0.900000f, 0.250000f,
    },
    { /* oled */
        0.000000f, 0.000000f, 0.000000f,
        0.004000f, 0.004000f, 0.008000f,
        0.020000f, 0.020000f, 0.030000f,
        0.300000f, 0.620000f, 1.000000f,
        1.000000f, 1.000000f, 1.000000f,
        0.980000f, 0.980000f, 0.980000f,
        0.680000f, 0.680000f, 0.720000f,
        0.580000f, 0.580000f, 0.620000f,
        0.160000f, 0.160000f, 0.180000f,
        0.028000f, 0.028000f, 0.036000f,
        0.012000f, 0.012000f, 0.018000f,
        0.070000f, 0.070000f, 0.085000f,
        0.480000f, 0.750000f, 1.000000f,
        0.300000f, 0.620000f, 1.000000f,
    },
    { /* midnight */
        0.015000f, 0.030000f, 0.160000f,
        0.035000f, 0.080000f, 0.360000f,
        0.040000f, 0.090000f, 0.250000f,
        0.350000f, 0.760000f, 0.960000f,
        0.950000f, 0.980000f, 1.000000f,
        0.800000f, 0.850000f, 0.930000f,
        0.620000f, 0.680000f, 0.800000f,
        0.480000f, 0.600000f, 0.780000f,
        0.130000f, 0.220000f, 0.420000f,
        0.040000f, 0.080000f, 0.240000f,
        0.030000f, 0.060000f, 0.190000f,
        0.080000f, 0.160000f, 0.400000f,
        0.520000f, 0.820000f, 1.000000f,
        0.350000f, 0.760000f, 0.960000f,
    },
};

static int g_palette_idx = 0;
static int g_accent_idx = 0;
static struct xmb_colors g_xmb_active;
static struct shell_theme g_classic_active;
static int g_xmb_ready = 0;

static void
xmb_refresh_colors(void)
{
    int idx = g_palette_idx;

    if (idx < 0 || idx >= (int)(sizeof(k_xmb_palettes) /
                               sizeof(k_xmb_palettes[0])))
        idx = 0;
    g_xmb_active = k_xmb_palettes[idx];
    if (!k_accents[g_accent_idx].is_auto) {
        float r = k_accents[g_accent_idx].r;
        float g = k_accents[g_accent_idx].g;
        float b = k_accents[g_accent_idx].b;

        if (strcmp(k_palettes[g_palette_idx].id, "high-contrast") == 0) {
            r = r * 0.60f + 0.40f;
            g = g * 0.60f + 0.40f;
            b = b * 0.60f + 0.40f;
        }
        g_xmb_active.glow_cyan_r = r;
        g_xmb_active.glow_cyan_g = g;
        g_xmb_active.glow_cyan_b = b;
        g_xmb_active.wave_r = r;
        g_xmb_active.wave_g = g;
        g_xmb_active.wave_b = b;
        g_xmb_active.primary_r = r * 0.65f + 0.35f;
        g_xmb_active.primary_g = g * 0.65f + 0.35f;
        g_xmb_active.primary_b = b * 0.65f + 0.35f;
    }
    /* Classic screens derive their active colours from the same XMB tokens,
     * so palette + accent selection is consistent across every screen. */
    g_classic_active = k_palettes[idx].colors;
    g_classic_active.bg_r = g_xmb_active.bg_deep_r;
    g_classic_active.bg_g = g_xmb_active.bg_deep_g;
    g_classic_active.bg_b = g_xmb_active.bg_deep_b;
    g_classic_active.text_r = g_xmb_active.on_surf_r;
    g_classic_active.text_g = g_xmb_active.on_surf_g;
    g_classic_active.text_b = g_xmb_active.on_surf_b;
    g_classic_active.dim_r = g_xmb_active.on_surf_var_r;
    g_classic_active.dim_g = g_xmb_active.on_surf_var_g;
    g_classic_active.dim_b = g_xmb_active.on_surf_var_b;
    g_classic_active.accent_r = g_xmb_active.primary_r;
    g_classic_active.accent_g = g_xmb_active.primary_g;
    g_classic_active.accent_b = g_xmb_active.primary_b;
    g_classic_active.focus_r = g_xmb_active.focus_r;
    g_classic_active.focus_g = g_xmb_active.focus_g;
    g_classic_active.focus_b = g_xmb_active.focus_b;
    g_xmb_ready = 1;
}

const struct xmb_colors *
xmb_colors(void)
{
    if (!g_xmb_ready)
        xmb_refresh_colors();
    return &g_xmb_active;
}

const struct shell_theme *
shell_theme_get(void)
{
    if (!g_xmb_ready)
        xmb_refresh_colors();
    return &g_classic_active;
}

const char *
shell_theme_id(void)
{
    return k_palettes[g_palette_idx].id;
}

int
shell_theme_apply(const char *id)
{
    if (!id)
        return -1;

    for (int i = 0; i < shell_palette_count(); i++) {
        if (strcmp(k_palettes[i].id, id) == 0) {
            g_palette_idx = i;
            xmb_refresh_colors();
            return 0;
        }
    }
    return -1;
}

int
shell_palette_count(void)
{
    return (int)(sizeof(k_palettes) / sizeof(k_palettes[0]));
}

const struct shell_palette_desc *
shell_palette_at(int index)
{
    if (index < 0 || index >= shell_palette_count())
        return NULL;
    return &k_palettes[index];
}

int
shell_palette_index(void)
{
    return g_palette_idx;
}

const char *
shell_accent_id(void)
{
    return k_accents[g_accent_idx].id;
}

int
shell_accent_apply(const char *id)
{
    if (!id)
        return -1;

    for (int i = 0; i < shell_accent_count(); i++) {
        if (strcmp(k_accents[i].id, id) == 0) {
            g_accent_idx = i;
            xmb_refresh_colors();
            return 0;
        }
    }
    return -1;
}

void
shell_accent_rgb(int slot, float *r, float *g, float *b)
{
    if (!r || !g || !b)
        return;

    if (!k_accents[g_accent_idx].is_auto) {
        *r = k_accents[g_accent_idx].r;
        *g = k_accents[g_accent_idx].g;
        *b = k_accents[g_accent_idx].b;
    } else {
        switch (slot) {
        case SHELL_THEME_SLOT_GAMES:
            *r = 0.24f; *g = 0.62f; *b = 0.95f; break;
        case SHELL_THEME_SLOT_SETTINGS:
            *r = 0.65f; *g = 0.45f; *b = 0.95f; break;
        case SHELL_THEME_SLOT_NETWORK:
            *r = 0.20f; *g = 0.75f; *b = 0.65f; break;
        case SHELL_THEME_SLOT_SYSTEM:
            *r = 0.95f; *g = 0.68f; *b = 0.25f; break;
        case SHELL_THEME_SLOT_POWER:
            *r = 0.95f; *g = 0.38f; *b = 0.36f; break;
        default:
            *r = 0.30f; *g = 0.60f; *b = 1.00f; break;
        }
    }

    /* Keep chrome visible on the high-contrast palette. */
    if (strcmp(k_palettes[g_palette_idx].id, "high-contrast") == 0) {
        *r = *r * 0.60f + 0.40f;
        *g = *g * 0.60f + 0.40f;
        *b = *b * 0.60f + 0.40f;
    }
}

int
shell_accent_count(void)
{
    return (int)(sizeof(k_accents) / sizeof(k_accents[0]));
}

const struct shell_accent_desc *
shell_accent_at(int index)
{
    if (index < 0 || index >= shell_accent_count())
        return NULL;
    return &k_accents[index];
}

int
shell_accent_index(void)
{
    return g_accent_idx;
}

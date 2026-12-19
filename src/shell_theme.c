/**
 * shell_theme.c — shell palette/accent registry (Sprint 71; descriptors in
 * Sprint 72)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_theme.h"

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

static int g_palette_idx = 0;
static int g_accent_idx = 0;

const struct shell_theme *
shell_theme_get(void)
{
    return &k_palettes[g_palette_idx].colors;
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

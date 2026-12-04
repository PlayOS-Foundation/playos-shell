/**
 * media_bar_theme.c — Media Bar palette and original category glyphs
 *
 * The glyphs are deliberately simple and self-drawn: no external assets, no
 * Sony-derived iconography. They can be replaced without touching the layout.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"

#include "raylib.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>


/* ── Lucide category icons (ISC) ────────────────────────────────────────
 * Loaded once after the raylib context exists. Paths mirror render_util.c:
 * the installed location first, then the repository-relative location used
 * by host runs. Missing files fall back to the procedural glyphs. */
static Texture2D s_icons[MEDIA_BAR_CATEGORY_COUNT];
static bool      s_icons_loaded[MEDIA_BAR_CATEGORY_COUNT];
static bool      s_icons_attempted;

static const char *const k_icon_files[MEDIA_BAR_CATEGORY_COUNT] = {
    "gamepad-2", "settings", "wifi", "power",
};

static void
load_category_icons(void)
{
    if (s_icons_attempted)
        return;
    s_icons_attempted = true;

    for (int i = 0; i < MEDIA_BAR_CATEGORY_COUNT; i++) {
        char path[512];

        snprintf(path, sizeof(path),
                 "/usr/share/playos-shell/assets/media_bar/icons/%s.png",
                 k_icon_files[i]);
        s_icons[i] = LoadTexture(path);

        if (s_icons[i].id == 0) {
            snprintf(path, sizeof(path),
                     "assets/media_bar/icons/%s.png", k_icon_files[i]);
            s_icons[i] = LoadTexture(path);
        }

        s_icons_loaded[i] = (s_icons[i].id != 0);
    }
}

#define THEME_CONF "/data/config/theme"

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

static const struct media_bar_theme *g_active = &k_blue;

const struct media_bar_theme *
media_bar_theme_get(void)
{
    return g_active;
}

const char *
media_bar_theme_id(void)
{
    return (g_active == &k_dark) ? "dark" : "blue";
}

void
media_bar_theme_load(void)
{
    char buf[32] = {0};
    FILE *f = fopen(THEME_CONF, "r");
    if (f) {
        if (fgets(buf, sizeof(buf), f))
            buf[strcspn(buf, "\n\r")] = '\0';
        fclose(f);
    }
    g_active = (strcmp(buf, "dark") == 0) ? &k_dark : &k_blue;
}

int
media_bar_theme_set(const char *id)
{
    if (!id || (strcmp(id, "blue") != 0 && strcmp(id, "dark") != 0))
        return -1;
    g_active = (strcmp(id, "dark") == 0) ? &k_dark : &k_blue;

    mkdir("/data/config", 0755);
    FILE *f = fopen(THEME_CONF, "w");
    if (!f)
        return -1;
    fprintf(f, "%s\n", media_bar_theme_id());
    fclose(f);
    return 0;
}

static const char *
category_letter(int category)
{
    switch (category) {
    case MEDIA_BAR_GAMES:    return "G";
    case MEDIA_BAR_SETTINGS: return "S";
    case MEDIA_BAR_NETWORK:  return "N";
    case MEDIA_BAR_SYSTEM:   return "P";
    default:                 return "?";
    }
}

void
media_bar_category_icon(int category, float x, float y, float size,
                        float alpha)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float border = size * 0.045f;

    if (size <= 0.0f || alpha <= 0.0f)
        return;

    load_category_icons();

    if (s_icons_loaded[category]) {
        Texture2D tex = s_icons[category];
        Rectangle src = { 0.0f, 0.0f, (float)tex.width, (float)tex.height };
        Rectangle dst = { x, y, size, size };
        Color tint = {
            (unsigned char)(t->focus_r * 255.0f),
            (unsigned char)(t->focus_g * 255.0f),
            (unsigned char)(t->focus_b * 255.0f),
            (unsigned char)(alpha * 255.0f),
        };

        if (alpha > 0.80f) {
            render_draw_circle(x + size * 0.5f, y + size * 0.5f,
                               size * 0.56f,
                               t->accent_r, t->accent_g, t->accent_b,
                               0.10f * alpha);
        }

        DrawTexturePro(tex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
        return;
    }

    /* Fallback: original plate + letter, used only if the assets are missing. */
    /* Plate */
    render_draw_rect(x, y, size, size,
                     t->accent_r * 0.22f, t->accent_g * 0.28f,
                     t->accent_b * 0.42f, alpha * 0.55f);

    /* Thin edge, drawn as four bars (render_util has no outlined rect) */
    render_draw_rect(x, y, size, border,
                     t->accent_r, t->accent_g, t->accent_b, alpha * 0.75f);
    render_draw_rect(x, y + size - border, size, border,
                     t->accent_r, t->accent_g, t->accent_b, alpha * 0.75f);
    render_draw_rect(x, y, border, size,
                     t->accent_r, t->accent_g, t->accent_b, alpha * 0.75f);
    render_draw_rect(x + size - border, y, border, size,
                     t->accent_r, t->accent_g, t->accent_b, alpha * 0.75f);

    /* Letter placeholder, centred */
    const char *letter = category_letter(category);
    float scale = size / 72.0f;
    float tw = render_text_width(letter, scale);
    float th = scale * 10.0f;
    render_draw_text(letter, x + (size - tw) * 0.5f,
                     y + (size - th) * 0.5f, scale,
                     t->focus_r, t->focus_g, t->focus_b, alpha);
}

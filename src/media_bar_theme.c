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

static const struct media_bar_theme k_theme = {
    .bg_r = 0.030f, .bg_g = 0.050f, .bg_b = 0.100f,
    .text_r = 0.930f, .text_g = 0.950f, .text_b = 1.000f,
    .dim_r = 0.430f, .dim_g = 0.490f, .dim_b = 0.610f,
    .accent_r = 0.300f, .accent_g = 0.600f, .accent_b = 1.000f,
    .focus_r = 0.850f, .focus_g = 0.920f, .focus_b = 1.000f,
};

const struct media_bar_theme *
media_bar_theme_get(void)
{
    return &k_theme;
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

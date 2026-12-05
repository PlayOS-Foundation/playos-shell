/**
 * media_bar_theme.h — palette and original category glyphs (Sprint 28)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_MEDIA_BAR_THEME_H
#define PLAYOS_MEDIA_BAR_THEME_H

struct media_bar_theme {
    float bg_r, bg_g, bg_b;
    float text_r, text_g, text_b;
    float dim_r, dim_g, dim_b;
    float accent_r, accent_g, accent_b;
    float focus_r, focus_g, focus_b;
};

const struct media_bar_theme *media_bar_theme_get(void);

/* Active theme: blue (default), dark, high-contrast, oled, midnight;
 * persisted in /data/config/theme. */
void        media_bar_theme_load(void);
int         media_bar_theme_set(const char *id);
int         media_bar_theme_apply(const char *id);   /* no I/O */
const char *media_bar_theme_id(void);

/* Accent mode: auto (per category) or a fixed colour; /data/config/accent. */
void        media_bar_accent_load(void);
int         media_bar_accent_set(const char *id);
int         media_bar_accent_apply(const char *id);  /* no I/O */
const char *media_bar_accent_id(void);
void        media_bar_accent_rgb(int category, float *r, float *g, float *b);

/* Draws an original placeholder glyph for a category. x/y are the top-left of
 * the requested size; alpha scales the whole glyph. */
void media_bar_category_icon(int category, float x, float y, float size,
                             float alpha);

#endif /* PLAYOS_MEDIA_BAR_THEME_H */

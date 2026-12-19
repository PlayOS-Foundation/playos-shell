/**
 * shell_theme.h — shell palette and accent slots (Sprint 71; descriptors in
 * Sprint 72)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_THEME_H
#define PLAYOS_SHELL_THEME_H

struct shell_theme {
    float bg_r, bg_g, bg_b;
    float text_r, text_g, text_b;
    float dim_r, dim_g, dim_b;
    float accent_r, accent_g, accent_b;
    float focus_r, focus_g, focus_b;
};

/* Numeric values match the retired Media Bar category order so the automatic
 * accent colours stay unchanged. */
enum shell_theme_slot {
    SHELL_THEME_SLOT_GAMES = 0,
    SHELL_THEME_SLOT_SETTINGS,
    SHELL_THEME_SLOT_NETWORK,
    SHELL_THEME_SLOT_SYSTEM,
    SHELL_THEME_SLOT_POWER,
    SHELL_THEME_SLOT_COUNT
};

struct shell_palette_desc {
    const char *id;
    const char *label;
    struct shell_theme colors;
};

struct shell_accent_desc {
    const char *id;
    const char *label;
    int   is_auto;          /* 1 for "auto"; r/g/b unused */
    float r, g, b;
};

const struct shell_theme *shell_theme_get(void);

/* Active theme: blue (default), dark, high-contrast, oled, midnight.
 * Persistence lives in settings.c (S37). */
int         shell_theme_apply(const char *id);
const char *shell_theme_id(void);

/* Ordered palette registry consumed by Settings → Appearance and the theme
 * switcher; values/order/labels are the single source of truth. */
int  shell_palette_count(void);
const struct shell_palette_desc *shell_palette_at(int index);
int  shell_palette_index(void);

/* Accent mode: auto (per slot) or a fixed colour. */
int         shell_accent_apply(const char *id);
const char *shell_accent_id(void);
void        shell_accent_rgb(int slot, float *r, float *g, float *b);

int  shell_accent_count(void);
const struct shell_accent_desc *shell_accent_at(int index);
int  shell_accent_index(void);

#endif /* PLAYOS_SHELL_THEME_H */

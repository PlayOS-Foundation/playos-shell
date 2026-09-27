/*
 * playos-shell/src/theme.h — Sprint 18 T3: the shell theme subsystem.
 *
 * A single palette struct, two instances (Blue primary/default, Dark
 * secondary), bundled LVGL styles that screens add by reference, live
 * re-apply on switch, and persistence to /data/config/theme ("blue" | "dark";
 * a missing file means blue). Adding a third theme later is data, not code.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_SHELL_THEME_H
#define PLAYOS_SHELL_THEME_H

#include <lvgl.h>

struct playos_theme {
    const char *id;             /* "blue" | "dark" | "concept"   */
    lv_color_t  bg;             /* screen background */
    lv_color_t  bg_grad;        /* screen gradient end (== bg for flat) */
    lv_color_t  surface;        /* cards, panels     */
    lv_color_t  panel;          /* list rows, inputs */
    lv_color_t  text;           /* primary           */
    lv_color_t  text_secondary; /* hints, values     */
    lv_color_t  accent;         /* selection, CTA    */
    lv_color_t  accent_focus;   /* focus pill        */
    lv_color_t  on_accent;      /* text on accent buttons */
    lv_color_t  danger;         /* errors, confirm   */
};

/* Bundled styles, rebuilt on theme switch. Screens add them by reference:
 *
 *   lv_obj_add_style(scr, ts->screen, 0);
 *   lv_obj_add_style(row, ts->surface, 0);
 *   lv_obj_add_style(btn, ts->button, 0);
 *   lv_obj_add_style(btn, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
 *
 * Text colour and font inherit from the screen style; only secondary text
 * needs its own style. */
struct playos_theme_styles {
    lv_style_t *screen;
    lv_style_t *surface;
    lv_style_t *panel;
    lv_style_t *text;
    lv_style_t *text_secondary;
    lv_style_t *button;
    lv_style_t *focus;
};

/* Active theme (never NULL after playos_theme_init()). */
const struct playos_theme *playos_theme_get(void);

/* Active style bundle (never NULL after playos_theme_init()). */
const struct playos_theme_styles *playos_theme_styles(void);

/* Read /data/config/theme; missing or invalid -> blue. Call once at startup
 * after lv_init(). */
void playos_theme_init(void);

/* Switch to "blue" or "dark": rebuild the shared styles, persist to
 * /data/config/theme, and refresh every screen (styles are added by
 * reference, so rewriting them + report_style_change restyles live).
 * Returns 1 when the theme changed. */
int playos_theme_set(const char *id);

#endif /* PLAYOS_SHELL_THEME_H */

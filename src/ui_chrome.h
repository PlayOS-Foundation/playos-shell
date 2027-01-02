/**
 * ui_chrome.h — S60 shared glass/card/chip + bar/modal helpers
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UI_CHROME_H
#define PLAYOS_UI_CHROME_H

#include <stdbool.h>

#include "layout_math.h"

#define UI_UNAVAILABLE_LABEL "Not available yet"

struct playos_shell;
struct shell_hold_confirm;

struct ui_bar_colors {
    float br, bg, bb, ba;   /* track */
    float fr, fg, fb, fa;   /* fill */
};

void ui_glass_panel(float x, float y, float w, float h, float radius,
                    bool focused, float alpha_scale);
void ui_glass_modal_backdrop(float w, float h);
void ui_focus_halo(float x, float y, float w, float h, float radius,
                   float alpha);
void ui_chip_draw(const char *text, float x, float y, float scale,
                  float r, float g, float b, float a);
void ui_header_draw(struct playos_shell *s, const char *title,
                    const char *subtitle);

/* P2-S1: shared progress/hold bars and centered modal helper. */
void ui_bar_draw(float x, float y, float w, float h, float frac, float radius,
                 const struct ui_bar_colors *c);
void ui_hold_gauge_draw(const struct shell_hold_confirm *hc, double now,
                        float x, float y, float w, float h, float radius,
                        const struct ui_bar_colors *c);
void ui_modal_begin(struct playos_shell *s, float wfrac, float hfrac,
                    ui_rect *out);
void ui_unavailable_toast(struct playos_shell *s, const char *feature);
#endif /* PLAYOS_UI_CHROME_H */

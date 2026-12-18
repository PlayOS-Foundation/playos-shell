/**
 * ui_chrome.h — S60 shared glass/card/chip/hint-bar helpers
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UI_CHROME_H
#define PLAYOS_UI_CHROME_H

#include <stdbool.h>

struct playos_shell;

struct ui_hint {
    const char *badge;
    const char *label;
};

void ui_hint_badge_rgb(const char *badge, float *r, float *g, float *b);

void ui_glass_panel(float x, float y, float w, float h, float radius,
                    bool focused, float alpha_scale);
void ui_glass_modal_backdrop(float w, float h);
void ui_focus_halo(float x, float y, float w, float h, float radius,
                   float alpha);
void ui_chip_draw(const char *text, float x, float y, float scale,
                  float r, float g, float b, float a);
void ui_header_draw(struct playos_shell *s, const char *title,
                    const char *subtitle);
void ui_hint_bar_draw(struct playos_shell *s, const struct ui_hint *hints,
                      int count);
void ui_hint_row_draw(struct playos_shell *s, const struct ui_hint *hints,
                      int count, float y);

#endif /* PLAYOS_UI_CHROME_H */

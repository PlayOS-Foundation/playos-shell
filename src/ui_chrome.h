/**
 * ui_chrome.h — S60 shared glass/card/chip helpers
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UI_CHROME_H
#define PLAYOS_UI_CHROME_H

#include <stdbool.h>

struct playos_shell;

void ui_glass_panel(float x, float y, float w, float h, float radius,
                    bool focused, float alpha_scale);
void ui_glass_modal_backdrop(float w, float h);
void ui_focus_halo(float x, float y, float w, float h, float radius,
                   float alpha);
void ui_chip_draw(const char *text, float x, float y, float scale,
                  float r, float g, float b, float a);
void ui_header_draw(struct playos_shell *s, const char *title,
                    const char *subtitle);
#endif /* PLAYOS_UI_CHROME_H */

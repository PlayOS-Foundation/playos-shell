/**
 * shell_icons.h — S60 icon loader/tint/procedural fallback
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_ICONS_H
#define PLAYOS_SHELL_ICONS_H

struct playos_shell;

void shell_icons_draw_icon(struct playos_shell *s, int icon_id,
                           float x, float y, float size,
                           float r, float g, float b, float alpha);
void shell_icons_procedural(int icon_id, float x, float y, float size,
                            float r, float g, float b, float alpha);
void shell_icons_draw_category_icon(int slot, float x, float y, float size,
                                    float alpha);

/* S116: draw a named Lucide icon from assets/xmb/icons/lucide/<name>.svg.
 * Returns 1 when drawn, 0 when the asset could not be rasterized (callers
 * keep their procedural fallback). */
int shell_icons_draw_lucide(const char *name, float x, float y, float size,
                            float r, float g, float b, float alpha);

#endif /* PLAYOS_SHELL_ICONS_H */

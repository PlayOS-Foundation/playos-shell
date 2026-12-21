/**
 * screen_library_view.h — OpenXMB Game Library screen (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SCREEN_LIBRARY_VIEW_H
#define PLAYOS_SCREEN_LIBRARY_VIEW_H

#include <stdbool.h>

struct playos_shell;

void screen_library_view_set_filter(struct playos_shell *s, int filter);
void screen_library_view_enter(struct playos_shell *s);
void screen_library_view_update(struct playos_shell *s);
void screen_library_view_draw(struct playos_shell *s);
void screen_library_view_draw_preview(struct playos_shell *s, float u,
                                      float x, float y, float w, float h,
                                      float alpha);
bool screen_library_view_hud_owns(const struct playos_shell *s);

#endif /* PLAYOS_SCREEN_LIBRARY_VIEW_H */

/**
 * screen_system_view.h — OpenXMB System & Power screen (Sprint 71)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SCREEN_SYSTEM_VIEW_H
#define PLAYOS_SCREEN_SYSTEM_VIEW_H

#include <stdbool.h>

struct playos_shell;

void screen_system_view_enter(struct playos_shell *s);
void screen_system_view_update(struct playos_shell *s);
void screen_system_view_draw(struct playos_shell *s);
bool screen_system_view_hud_owns(const struct playos_shell *s);

#endif /* PLAYOS_SCREEN_SYSTEM_VIEW_H */

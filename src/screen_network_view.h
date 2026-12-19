/**
 * screen_network_view.h — OpenXMB Network screen (Sprint 71)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SCREEN_NETWORK_VIEW_H
#define PLAYOS_SCREEN_NETWORK_VIEW_H

#include <stdbool.h>

struct playos_shell;

void screen_network_view_enter(struct playos_shell *s);
void screen_network_view_update(struct playos_shell *s);
void screen_network_view_draw(struct playos_shell *s);
bool screen_network_view_hud_owns(const struct playos_shell *s);

#endif /* PLAYOS_SCREEN_NETWORK_VIEW_H */

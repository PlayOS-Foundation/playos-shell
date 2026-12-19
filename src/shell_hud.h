/**
 * shell_hud.h — S60 top status HUD rendering
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_HUD_H
#define PLAYOS_SHELL_HUD_H

struct playos_shell;

void shell_hud_draw(struct playos_shell *s);
void shell_hud_draw_login(struct playos_shell *s);

#endif /* PLAYOS_SHELL_HUD_H */

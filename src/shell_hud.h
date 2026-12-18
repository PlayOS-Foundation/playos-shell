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
float shell_hud_draw_brand(struct playos_shell *s, float left_x, float y, float u);
float shell_hud_draw_telemetry(struct playos_shell *s, float right_x, float y, float u);

#endif /* PLAYOS_SHELL_HUD_H */

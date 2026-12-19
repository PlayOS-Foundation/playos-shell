/**
 * shell_background.h — shared classic shell backgrounds (Sprint 71; moved
 * from media_bar_background.c)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_BACKGROUND_H
#define PLAYOS_SHELL_BACKGROUND_H

struct playos_shell;

/* Themed gradient + flowing ribbons + soft glows. */
void shell_background_draw(struct playos_shell *s);

/* Static gradient only (no waves/glows) for Recovery/Installer. */
void shell_background_static_draw(struct playos_shell *s);

#endif /* PLAYOS_SHELL_BACKGROUND_H */

/**
 * shell_screens.h — single screen registry and lookup dispatch (P2-S4)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_SCREENS_H
#define PLAYOS_SHELL_SCREENS_H

#include "shell.h"

struct shell_screen_desc {
    enum playos_screen id;
    const char *name;          /* canonical PERF scene + debug screen name */
    int topbar_section;        /* 0..4, or -1 (no topbar section) */
    void (*enter)(struct playos_shell *s);
    void (*update)(struct playos_shell *s);
    void (*draw)(struct playos_shell *s);
    bool (*hud_owns)(const struct playos_shell *s);
    bool (*busy)(const struct playos_shell *s);
};

const struct shell_screen_desc *shell_screen_desc(enum playos_screen id);
const struct shell_screen_desc *shell_screen_lookup_debug(const char *name);
const char *shell_screen_scene(enum playos_screen id);
int shell_screen_topbar_section(enum playos_screen id);

void shell_screen_enter(struct playos_shell *s);
void shell_screen_update(struct playos_shell *s);
void shell_screen_draw(struct playos_shell *s);
bool shell_screen_hud_owns(const struct playos_shell *s);
bool shell_screen_busy(const struct playos_shell *s);

#endif /* PLAYOS_SHELL_SCREENS_H */

/**
 * settings.h — versioned shell settings store (Sprint 37)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SETTINGS_H
#define PLAYOS_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#define SETTINGS_MAX_FAVORITES 64
#define SETTINGS_FAVORITE_LEN  128

struct shell_settings {
    char theme[16];
    char accent[16];
    char status_bar[8];
    bool screenshot;
    bool reduce_motion;
    bool ui_sounds;
    int  favorite_count;
    char favorites[SETTINGS_MAX_FAVORITES][SETTINGS_FAVORITE_LEN];
};

struct playos_shell;

void settings_init(const char *dir);          /* production: "/data/config" */
void settings_load(struct playos_shell *s);   /* migrate if needed, then apply */
void settings_apply(struct playos_shell *s);
void settings_mark_dirty(struct playos_shell *s);
void settings_flush(struct playos_shell *s);
void settings_flush_now(struct playos_shell *s);

/* Test/diagnostics helpers. */
const char *settings_path(void);
bool settings_is_dirty(void);

#endif /* PLAYOS_SETTINGS_H */

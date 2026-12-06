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
    char hdmi_mode[16];
    bool screenshot;
    bool reduce_motion;
    bool ui_sounds;
    char time_zone[40];     /* Sprint 49: IANA id, e.g. "Europe/Athens" */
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

/* Sprint 49: the display time zone (IANA id). The system clock stays UTC
 * (ADR-0019); this only decides what the shell renders. */
const char *settings_time_zone(void);
int  settings_set_time_zone(const char *zone);

/* Sprint 40: project the display policy to the compositor's contract file
 * (/data/config/hdmi-mode). Atomic write; "mirror" when mode is NULL/empty. */
int  settings_write_hdmi_mode(const char *mode);

/* Test/diagnostics helpers. */
const char *settings_path(void);
bool settings_is_dirty(void);

#endif /* PLAYOS_SETTINGS_H */

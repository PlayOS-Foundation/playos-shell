/**
 * settings.h — versioned shell settings store (Sprint 37, split in Sprint 21)
 *
 * System settings live in /data/config/settings.json (time zone, HDMI output).
 * Per-user settings live in /data/profiles/<profile-id>/settings/settings.json
 * (theme, accent, status bar, screenshot, reduce motion, UI sounds, favorites).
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
    char font[16];
    char language[16];     /* P3-S5: UI language (en default) */
    char icon_pack[16];     /* S116: "playos" | "lucide" */
    char status_bar[8];
    char hdmi_mode[16];
    bool screenshot;
    bool reduce_motion;
    bool ui_sounds;
    int  text_scale;        /* Sprint 79: per-user typography percent 100..120 */
    bool status_time;
    bool status_wifi;
    bool status_battery;
    bool status_profile;
    bool status_hz;
    bool waves_stars;
    char time_zone[40];     /* Sprint 49: IANA id, e.g. "Europe/Athens" */
    int  brightness;        /* system-wide backlight 0..100, -1 = not stored */
    int  volume;            /* system-wide master volume 0..100, -1 = default */
    int  favorite_count;
    char favorites[SETTINGS_MAX_FAVORITES][SETTINGS_FAVORITE_LEN];
};

struct playos_shell;

/* P2-S5: owned settings-store context (one per shell, embedded in
 * struct playos_shell; no settings.c file-scope globals). */
struct shell_settings_ctx {
    char dir[256];
    char sys_path[320];
    char profiles_root[256];
    char profile_id[33];
    char profile_dir[360];
    char profile_path[400];
    bool dirty;
    double next_flush;
    char time_zone[40];
};

void settings_init(struct playos_shell *s, const char *dir);
/* Sprint 21: select the active profile store. Call after flushing the old
 * profile; then settings_load()/settings_apply() applies the new profile. */
int  settings_set_profile(struct playos_shell *s, const char *profile_id);
const char *settings_profile_id(const struct playos_shell *s);
/* P1-S2: select `requested` when it is a valid profile id, otherwise fall
 * back to "default"; returns the canonical active id (settings_profile_id()). */
const char *settings_canonical_profile_id(struct playos_shell *s,
                                          const char *requested);
/* Test/diagnostics seam: where profile dirs live (production "/data/profiles"). */
void settings_set_profiles_root(struct playos_shell *s, const char *root);

void settings_load(struct playos_shell *s);   /* migrate if needed, then apply */
void settings_apply(struct playos_shell *s);
void settings_mark_dirty(struct playos_shell *s);
void settings_flush(struct playos_shell *s);
void settings_flush_now(struct playos_shell *s);

/* Sprint 49: the display time zone (IANA id). The system clock stays UTC
 * (ADR-0019); this only decides what the shell renders. */
const char *settings_time_zone(struct playos_shell *s);
int  settings_set_time_zone(const struct playos_shell *s, const char *zone);

/* Sprint 40: project the display policy to the compositor's contract file
 * (/data/config/hdmi-mode). Atomic write; "mirror" when mode is NULL/empty. */
int  settings_write_hdmi_mode(const struct playos_shell *s, const char *mode);

/* Sprint 98: atomic one-value plain files under the config dir
 * (/data/config/<name>, name must not contain '/'). */
int  settings_write_plain_file(const struct playos_shell *s,
                               const char *name, const char *value);

/* Sprint 98 pure hardware-policy helpers (host-tested). */
int  settings_cycle_battery_limit(int current, int left);
const char *settings_cycle_tdp_preset(const char *current, int left);
const char *settings_tdp_preset_label(const char *preset);
int  settings_perf_row_count(int battery_supported, int tdp_supported);
int  settings_perf_row_kind(int row, int battery_supported, int tdp_supported);

/* Test/diagnostics helpers. */
const char *settings_path(const struct playos_shell *s);
const char *settings_profile_path(const struct playos_shell *s);
bool settings_is_dirty(const struct playos_shell *s);

#endif /* PLAYOS_SETTINGS_H */

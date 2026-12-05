/**
 * test_settings.c — host tests for the versioned store (Sprint 37)
 *
 * SPDX-License-Identifier: MIT
 */

#include "settings.h"
#include "shell.h"
#include "media_bar_theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static void
write_file(const char *dir, const char *name, const char *body)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    fputs(body, f);
    fclose(f);
}

static void
read_file(const char *dir, const char *name, char *out, size_t out_sz)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    size_t n = fread(out, 1, out_sz - 1, f);
    fclose(f);
    out[n] = '\0';
}

static int
file_exists(const char *dir, const char *name)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    return access(path, F_OK) == 0;
}

int
main(void)
{
    char dir[] = "/tmp/playos-settings-XXXXXX";
    struct playos_shell s;

    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 2;
    }

    /* 1. Fresh directory → documented defaults. */
    settings_init(dir);
    memset(&s, 0, sizeof(s));
    s.elapsed_time = 10.0;
    settings_load(&s);
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_FULL, "default status full");
    CHECK(s.screenshot_enabled, "default screenshot on");
    CHECK(!s.reduce_motion, "default reduce motion off");
    CHECK(s.ui_sounds, "default UI sounds on");
    CHECK(strcmp(media_bar_theme_id(), "blue") == 0, "default theme blue");
    CHECK(strcmp(s.hdmi_mode, "mirror") == 0, "default hdmi mirror");
    char policy[32];
    read_file(dir, "hdmi-mode", policy, sizeof(policy));
    CHECK(strcmp(policy, "mirror\n") == 0, "policy file mirror");
    CHECK(file_exists(dir, "settings.json"), "store written on first load");

    /* 2. Legacy migration. */
    char dir2[] = "/tmp/playos-settings-mig-XXXXXX";
    if (!mkdtemp(dir2))
        return 2;
    write_file(dir2, "theme", "midnight\n");
    write_file(dir2, "accent", "teal\n");
    write_file(dir2, "status-bar", "0\n");
    write_file(dir2, "screenshot", "0\n");
    write_file(dir2, "reduce-motion", "1\n");
    write_file(dir2, "ui-sounds", "0\n");
    write_file(dir2, "favorites", "hades\nceleste\nhades\n../bad\n");

    settings_init(dir2);
    memset(&s, 0, sizeof(s));
    s.elapsed_time = 20.0;
    settings_load(&s);
    CHECK(strcmp(media_bar_theme_id(), "midnight") == 0, "migrated theme");
    CHECK(strcmp(media_bar_accent_id(), "teal") == 0, "migrated accent");
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_OFF, "migrated 0 -> off");
    CHECK(!s.screenshot_enabled, "migrated screenshot");
    CHECK(s.reduce_motion, "migrated reduce motion");
    CHECK(!s.ui_sounds, "migrated UI sounds");
    CHECK(s.favorite_count == 2, "favorites dedup + invalid dropped");
    CHECK(file_exists(dir2, "settings.json"), "migrated store written");

    /* 3. Round-trip through capture + flush. */
    s.status_bar_mode = SHELL_STATUS_BAR_COMPACT;
    s.reduce_motion = false;
    snprintf(s.hdmi_mode, sizeof(s.hdmi_mode), "external");
    settings_mark_dirty(&s);
    settings_flush_now(&s);
    CHECK(!settings_is_dirty(), "flush clears dirty");

    memset(&s, 0, sizeof(s));
    settings_load(&s);
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_COMPACT, "round-trip status");
    CHECK(!s.reduce_motion, "round-trip reduce motion");
    CHECK(strcmp(s.hdmi_mode, "external") == 0, "round-trip hdmi external");
    read_file(dir2, "hdmi-mode", policy, sizeof(policy));
    CHECK(strcmp(policy, "external\n") == 0, "policy file external");

    /* 4. Corrupt live file falls back to the backup. */
    settings_mark_dirty(&s);
    settings_flush_now(&s);          /* bak = previous live */
    s.reduce_motion = true;
    settings_mark_dirty(&s);
    settings_flush_now(&s);          /* bak = compact/false state */

    write_file(dir2, "settings.json", "{not json");
    memset(&s, 0, sizeof(s));
    settings_load(&s);
    CHECK(file_exists(dir2, "settings.json.bad"), "corrupt file moved aside");
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_COMPACT,
          "backup restored the last good state");

    /* 5. Favorites cap. */
    char dir3[] = "/tmp/playos-settings-fav-XXXXXX";
    if (!mkdtemp(dir3))
        return 2;
    char favpath[320];
    snprintf(favpath, sizeof(favpath), "%s/favorites", dir3);
    FILE *f = fopen(favpath, "w");
    if (f) {
        for (int i = 0; i < 70; i++)
            fprintf(f, "game-%02d\n", i);
        fclose(f);
    }
    settings_init(dir3);
    memset(&s, 0, sizeof(s));
    settings_load(&s);
    CHECK(s.favorite_count == 64, "favorites capped at 64");

    if (failures == 0)
        printf("test_settings: all checks passed\n");
    return failures ? 1 : 0;
}

/**
 * test_settings.c — host tests for the versioned store (Sprint 37)
 *
 * SPDX-License-Identifier: MIT
 */

#include "settings.h"
#include "shell.h"
#include "shell_theme.h"
#include "shell_fonts.h"
#include "shell_strings.h"
#include "icon_registry.h"
#include "ui_metrics.h"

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

static void
init_shell(struct playos_shell *s, const char *dir)
{
    char root[360];

    memset(s, 0, sizeof(*s));
    settings_init(s, dir);
    snprintf(root, sizeof(root), "%s/profiles", dir);
    settings_set_profiles_root(s, root);
}

static void
reset_shell(struct playos_shell *s)
{
    struct shell_settings_ctx keep = s->settings_ctx;

    memset(s, 0, sizeof(*s));
    s->settings_ctx = keep;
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
    init_shell(&s, dir);
    s.elapsed_time = 10.0;
    icon_registry_set_pack(SHELL_ICON_PACK_PLAYOS);
    settings_load(&s);
    CHECK(icon_registry_pack() == SHELL_ICON_PACK_LUCIDE,
          "default icon pack lucide applied");
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_FULL, "default status full");
    CHECK(s.screenshot_enabled, "default screenshot on");
    CHECK(!s.reduce_motion, "default reduce motion off");
    CHECK(s.ui_sounds, "default UI sounds on");
    CHECK(s.text_scale == 100 || s.text_scale == 110,
          "default text scale handheld rule");
    CHECK(s.status_time && s.status_wifi && s.status_battery &&
          s.status_profile && s.status_hz,
          "default status items all visible");
    CHECK(s.waves_stars, "default waves & stars enabled");
    CHECK(ui_metrics_text_scale() >
              ((float)s.text_scale / 100.0f) - 0.001f &&
          ui_metrics_text_scale() <
              ((float)s.text_scale / 100.0f) + 0.001f,
          "text scale applied to resolver");
    CHECK(strcmp(shell_theme_id(), "blue") == 0, "default theme blue");
    CHECK(strcmp(shell_font_id(), "default") == 0, "default font family");
    CHECK(strcmp(s.hdmi_mode, "mirror") == 0, "default hdmi mirror");
    char policy[32];
    read_file(dir, "hdmi-mode", policy, sizeof(policy));
    CHECK(strcmp(policy, "mirror\n") == 0, "policy file mirror");
    CHECK(file_exists(dir, "settings.json"), "system store written on first load");
    CHECK(strstr(settings_profile_path(&s), "/profiles/default/settings/settings.json") != NULL &&
          access(settings_profile_path(&s), F_OK) == 0,
          "default profile store written on first load");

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

    init_shell(&s, dir2);
    s.elapsed_time = 20.0;
    settings_load(&s);
    CHECK(strcmp(shell_theme_id(), "midnight") == 0, "migrated theme");
    CHECK(strcmp(shell_accent_id(), "teal") == 0, "migrated accent");
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_OFF, "migrated 0 -> off");
    CHECK(!s.screenshot_enabled, "migrated screenshot");
    CHECK(s.reduce_motion, "migrated reduce motion");
    CHECK(!s.ui_sounds, "migrated UI sounds");
    CHECK(s.favorite_count == 2, "favorites dedup + invalid dropped");
    CHECK(file_exists(dir2, "settings.json"), "migrated system store written");
    CHECK(access(settings_profile_path(&s), F_OK) == 0,
          "migrated default profile store written");

    /* 3. Round-trip through capture + flush. */
    s.status_bar_mode = SHELL_STATUS_BAR_COMPACT;
    s.reduce_motion = false;
    snprintf(s.hdmi_mode, sizeof(s.hdmi_mode), "external");
    settings_mark_dirty(&s);
    settings_flush_now(&s);
    CHECK(!settings_is_dirty(&s), "flush clears dirty");

    reset_shell(&s);
    settings_load(&s);
    CHECK(s.status_bar_mode == SHELL_STATUS_BAR_COMPACT, "round-trip status");
    CHECK(!s.reduce_motion, "round-trip reduce motion");
    CHECK(strcmp(s.hdmi_mode, "external") == 0, "round-trip hdmi external");
    read_file(dir2, "hdmi-mode", policy, sizeof(policy));
    CHECK(strcmp(policy, "external\n") == 0, "policy file external");

    /* System brightness/volume persist in the system store, not per profile. */
    s.display_brightness = 35;
    s.display_brightness_valid = true;
    s.audio_volume_percent = 45;
    s.text_scale = 120;
    CHECK(shell_font_apply("plex") == 0, "apply plex font");
    icon_registry_set_pack(SHELL_ICON_PACK_PLAYOS);
    s.status_wifi = false;
    s.status_hz = false;
    s.waves_stars = false;
    settings_mark_dirty(&s);
    settings_flush_now(&s);
    {
        char sysj[512], profj[512];
        read_file(dir2, "settings.json", sysj, sizeof(sysj));
        {
            char ppath[400];
            snprintf(ppath, sizeof(ppath), "%s", settings_profile_path(&s));
            FILE *pf = fopen(ppath, "r");
            size_t n = pf ? fread(profj, 1, sizeof(profj) - 1, pf) : 0;
            if (pf)
                fclose(pf);
            profj[n] = '\0';
        }
        CHECK(strstr(sysj, "\"brightness\":35") != NULL,
              "brightness persisted in system store");
        CHECK(strstr(sysj, "\"volume\":45") != NULL,
              "volume persisted in system store");
        CHECK(strstr(profj, "\"brightness\"") == NULL &&
              strstr(profj, "\"volume\"") == NULL,
              "brightness/volume are not per-profile keys");
        CHECK(strstr(profj, "\"text_scale\":120") != NULL,
              "text scale persisted per profile");
        CHECK(strstr(profj, "\"font\":\"plex\"") != NULL,
              "font family persisted per profile");
        CHECK(strstr(profj, "\"language\":\"en\"") != NULL,
              "language persisted per profile");
        CHECK(strstr(profj, "\"icon_pack\":\"playos\"") != NULL,
              "icon pack persisted per profile");
        CHECK(strstr(profj, "\"status_wifi\":false") != NULL &&
              strstr(profj, "\"status_hz\":false") != NULL &&
              strstr(profj, "\"waves_stars\":false") != NULL,
              "status/effects flags persisted per profile");
        reset_shell(&s);
        settings_load(&s);
        CHECK(s.audio_volume_percent == 45,
              "volume restored on settings load");
        CHECK(s.text_scale == 120, "text scale restored on load");
        CHECK(strcmp(shell_font_id(), "plex") == 0,
              "font family restored on load");
        CHECK(strcmp(shell_strings_locale(), "en") == 0,
              "language restored on load");
        CHECK(icon_registry_pack() == SHELL_ICON_PACK_PLAYOS,
              "icon pack restored on load");
        CHECK(!s.status_wifi && !s.status_hz && s.status_time &&
              s.status_battery && s.status_profile,
              "status item flags restored on load");
        CHECK(!s.waves_stars, "waves & stars restored on load");
    }

    /* 4. Corrupt live profile file falls back to its backup. */
    settings_mark_dirty(&s);
    settings_flush_now(&s);          /* bak = previous live */
    s.reduce_motion = true;
    settings_mark_dirty(&s);
    settings_flush_now(&s);          /* bak = compact/false state */

    {
        char ppath[400];
        snprintf(ppath, sizeof(ppath), "%s", settings_profile_path(&s));
        FILE *cf = fopen(ppath, "w");
        if (cf) {
            fputs("{not json", cf);
            fclose(cf);
        }
        reset_shell(&s);
        settings_load(&s);
        CHECK(access("/tmp/unused", F_OK) != 0, "sanity");
        CHECK(s.status_bar_mode == SHELL_STATUS_BAR_COMPACT,
              "backup restored the last good profile state");
    }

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
    init_shell(&s, dir3);
    settings_load(&s);
    CHECK(s.favorite_count == 64, "favorites capped at 64");

    /* 6. Sprint 21: combined file splits into system + default profile. */
    {
        char dir4[] = "/tmp/playos-settings-split-XXXXXX";
        if (!mkdtemp(dir4))
            return 2;
        write_file(dir4, "settings.json",
                   "{\"v\":1,\"theme\":\"midnight\",\"accent\":\"amber\","
                   "\"status_bar\":\"compact\",\"hdmi_mode\":\"external\","
                   "\"screenshot\":false,\"reduce_motion\":true,"
                   "\"ui_sounds\":false,\"time_zone\":\"Europe/Athens\","
                   "\"favorites\":[\"hades\"]}\n");
        init_shell(&s, dir4);
        settings_load(&s);
        CHECK(strcmp(shell_theme_id(), "midnight") == 0,
              "split: theme migrated to profile");
        CHECK(strcmp(shell_accent_id(), "amber") == 0,
              "split: accent migrated to profile");
        CHECK(s.status_bar_mode == SHELL_STATUS_BAR_COMPACT,
              "split: status migrated to profile");
        CHECK(!s.screenshot_enabled && s.reduce_motion && !s.ui_sounds,
              "split: booleans migrated to profile");
        CHECK(s.favorite_count == 1, "split: favorites migrated to profile");
        CHECK(strcmp(s.hdmi_mode, "external") == 0,
              "split: hdmi stays in system store");
        CHECK(strcmp(settings_time_zone(&s), "Europe/Athens") == 0,
              "split: time zone stays in system store");
        char sysj[512], profj[512];
        read_file(dir4, "settings.json", sysj, sizeof(sysj));
        CHECK(strstr(sysj, "\"theme\"") == NULL &&
              strstr(sysj, "\"time_zone\"") != NULL,
              "split: system file slimmed to system keys");
        {
            char ppath[400];
            snprintf(ppath, sizeof(ppath), "%s", settings_profile_path(&s));
            FILE *pf = fopen(ppath, "r");
            size_t n = pf ? fread(profj, 1, sizeof(profj) - 1, pf) : 0;
            if (pf)
                fclose(pf);
            profj[n] = '\0';
        }
        CHECK(strstr(profj, "\"theme\":\"midnight\"") != NULL &&
              strstr(profj, "\"time_zone\"") == NULL,
              "split: profile file has profile keys only");

        /* Profile switch: flush current, select u2, defaults then changes
         * don't leak into default. */
        s.reduce_motion = false;
        settings_mark_dirty(&s);
        settings_flush_now(&s);
        CHECK(settings_set_profile(&s, "u2") == 0, "switch: valid profile id");
        reset_shell(&s);
        settings_load(&s);
        CHECK(strcmp(shell_theme_id(), "blue") == 0 &&
              s.status_bar_mode == SHELL_STATUS_BAR_FULL &&
              s.reduce_motion == false,
              "switch: new profile starts from defaults");
        CHECK(strcmp(settings_time_zone(&s), "Europe/Athens") == 0,
              "switch: system settings remain");
        s.reduce_motion = true;
        settings_mark_dirty(&s);
        settings_flush_now(&s);

        CHECK(settings_set_profile(&s, "default") == 0, "switch: back to default");
        reset_shell(&s);
        settings_load(&s);
        CHECK(strcmp(shell_theme_id(), "midnight") == 0 &&
              s.reduce_motion == false && s.status_bar_mode == SHELL_STATUS_BAR_COMPACT,
              "switch: default profile state restored");

        CHECK(settings_set_profile(&s, "../bad") != 0,
              "switch: invalid profile id rejected");
        {
            const char *canon = settings_canonical_profile_id(&s, "../bad");
            CHECK(canon && strcmp(canon, "default") == 0,
                  "canonical: invalid id falls back to default");
            canon = settings_canonical_profile_id(&s, "u2");
            CHECK(canon && strcmp(canon, "u2") == 0,
                  "canonical: valid id kept");
        }
        CHECK(settings_set_profile(&s, "guest") == 0, "switch: guest id valid");
        reset_shell(&s);
        settings_load(&s);
        CHECK(strcmp(shell_theme_id(), "blue") == 0,
              "guest: starts from defaults");
    }

    /* 7. Sprint 79: text_scale clamps to 100..120. */
    {
        char ppath[400];
        CHECK(settings_set_profile(&s, "default") == 0, "clamp test profile");
        snprintf(ppath, sizeof(ppath), "%s", settings_profile_path(&s));
        FILE *cf = fopen(ppath, "w");
        if (cf) {
            fputs("{\"v\":1,\"text_scale\":150}", cf);
            fclose(cf);
        }
        reset_shell(&s);
        settings_load(&s);
        CHECK(s.text_scale == 120, "text scale clamps high to 120");
        cf = fopen(ppath, "w");
        if (cf) {
            fputs("{\"v\":1,\"text_scale\":50}", cf);
            fclose(cf);
        }
        reset_shell(&s);
        settings_load(&s);
        CHECK(s.text_scale == 100, "text scale clamps low to 100");
        cf = fopen(ppath, "w");
        if (cf) {
            fputs("{\"v\":1,\"font\":\"bogus\"}", cf);
            fclose(cf);
        }
        reset_shell(&s);
        settings_load(&s);
        CHECK(strcmp(shell_font_id(), "default") == 0,
              "invalid font falls back to default");
    }

    /* 8. Sprint 98: hardware-policy plain files and pure row/cycling helpers. */
    {
        CHECK(settings_write_plain_file(&s, "battery-limit", "80") == 0,
              "hw: write battery-limit plain file");
        CHECK(settings_write_plain_file(&s, "tdp-preset", "low") == 0,
              "hw: write tdp-preset plain file");
        CHECK(settings_write_plain_file(&s, "panel-overdrive", "1") == 0,
              "hw: write panel-overdrive plain file");
        CHECK(settings_write_plain_file(&s, "bad/name", "1") != 0,
              "hw: plain file name with slash rejected");

        reset_shell(&s);
        settings_load(&s);
        CHECK(s.hw_battery_limit == 80, "hw: battery limit loaded");
        CHECK(strcmp(s.hw_tdp_preset, "low") == 0, "hw: tdp preset loaded");
        CHECK(s.hw_panel_overdrive == 1, "hw: panel overdrive loaded");

        CHECK(settings_write_plain_file(&s, "battery-limit", "55") == 0 &&
              settings_write_plain_file(&s, "tdp-preset", "turbo") == 0 &&
              settings_write_plain_file(&s, "panel-overdrive", "7") == 0,
              "hw: write invalid fixtures");
        reset_shell(&s);
        settings_load(&s);
        CHECK(s.hw_battery_limit == 100, "hw: invalid battery falls back 100");
        CHECK(strcmp(s.hw_tdp_preset, "auto") == 0,
              "hw: invalid tdp falls back auto");
        CHECK(s.hw_panel_overdrive == 0,
              "hw: invalid overdrive falls back 0");

        CHECK(settings_cycle_battery_limit(100, 0) == 80, "hw: 100 right -> 80");
        CHECK(settings_cycle_battery_limit(80, 0) == 60, "hw: 80 right -> 60");
        CHECK(settings_cycle_battery_limit(60, 0) == 100, "hw: 60 right -> 100");
        CHECK(settings_cycle_battery_limit(100, 1) == 60, "hw: 100 left -> 60");
        CHECK(strcmp(settings_cycle_tdp_preset("auto", 0), "low") == 0,
              "hw: tdp auto right -> low");
        CHECK(strcmp(settings_cycle_tdp_preset("performance", 0), "auto") == 0,
              "hw: tdp performance right wraps to auto");
        CHECK(strcmp(settings_cycle_tdp_preset("auto", 1), "performance") == 0,
              "hw: tdp auto left wraps to performance");
        CHECK(strcmp(settings_tdp_preset_label("balanced"), "Balanced") == 0,
              "hw: tdp label balanced");
        CHECK(strcmp(settings_tdp_preset_label(NULL), "Auto") == 0,
              "hw: tdp label fallback auto");

        CHECK(settings_perf_row_count(0, 0) == 1, "hw rows: profile only");
        CHECK(settings_perf_row_count(1, 1) == 3, "hw rows: all three");
        CHECK(settings_perf_row_kind(0, 1, 1) == 0, "hw row 0 profile");
        CHECK(settings_perf_row_kind(1, 1, 1) == 1, "hw row 1 battery");
        CHECK(settings_perf_row_kind(2, 1, 1) == 2, "hw row 2 tdp");
        CHECK(settings_perf_row_kind(1, 0, 1) == 2,
              "hw row 1 tdp when battery hidden");
        CHECK(settings_perf_row_kind(2, 0, 1) == -1,
              "hw out-of-range row hidden");
    }

    if (failures == 0)
        printf("test_settings: all checks passed\n");
    return failures ? 1 : 0;
}

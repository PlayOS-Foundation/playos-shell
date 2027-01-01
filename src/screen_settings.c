/**
 * screen_settings.c — Settings panel (Sprint 29)
 *
 * Five tabs: Display, Audio, Power, Input, Appearance. The tab strip is gone:
 * Home's Settings pill opens this panel with the pending tab selected.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_paths.h"
#include "shell.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "xmb_ui.h"
#include "ui_metrics.h"
#include "settings.h"
#include "shell_fonts.h"
#include "ui_chrome.h"
#include "settings_hub_model.h"

#include "playos/playos_audio.h"
#include "playos/playos_display.h"
#include "playos/playos_power.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"
#include "playos/playos_device.h"
#include "playos-runtime/trusted_control.h"

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>
#include <ctype.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define TAB_DISPLAY    SHELL_TAB_DISPLAY
#define TAB_AUDIO      SHELL_TAB_AUDIO
#define TAB_POWER      SHELL_TAB_POWER
#define TAB_INPUT      SHELL_TAB_INPUT
#define TAB_BLUETOOTH  SHELL_TAB_BLUETOOTH
#define TAB_APPEARANCE SHELL_TAB_APPEARANCE
#define TAB_COUNT      SHELL_TAB_COUNT

#define SETTINGS_HUB_CARDS 9

static const char *const k_area_titles[SETTINGS_HUB_CARDS] = {
    "Display & Video", "Appearance & Theme", "Audio & Voice",
    "Controller & Input", "Bluetooth", "Performance & Power",
    "Network", "Storage & Saves", "System & Updates"
};

static const char *const k_area_details[SETTINGS_HUB_CARDS] = {
    "Brightness, HDMI output mode, and display refresh diagnostics.",
    "Theme palette, accent colour, status bar, motion, and UI sounds.",
    "Audio output, volume, and mixer diagnostics.",
    "Live controller button and analog stick diagnostics.",
    "Pair controllers, keyboards and mice; connect or forget paired devices.",
    "Performance profile, TDP preset, battery limit and thermal status.",
    "Wi-Fi networks, downloads, and cloud/remote services.",
    "Internal storage usage and save data overview.",
    "Updates, profiles, date & time, about, and power actions."
};

static int
settings_area_tab(int idx)
{
    switch (idx) {
    case 0: return TAB_DISPLAY;
    case 1: return TAB_APPEARANCE;
    case 2: return TAB_AUDIO;
    case 3: return TAB_INPUT;
    case 4: return TAB_BLUETOOTH;
    case 5: return TAB_POWER;
    default: return -1;
    }
}

static int
settings_hub_from_tab(int tab)
{
    switch (tab) {
    case TAB_DISPLAY:    return 0;
    case TAB_APPEARANCE: return 1;
    case TAB_AUDIO:      return 2;
    case TAB_INPUT:      return 3;
    case TAB_BLUETOOTH:  return 4;
    case TAB_POWER:      return 5;
    default:             return 0;
    }
}

static void
settings_area_summary(struct playos_shell *s, int idx, char *out,
                      size_t out_sz)
{
    if (!out || out_sz == 0)
        return;
    out[0] = '\0';
    switch (idx) {
    case 0: {
        int p = s->display_brightness_valid ? s->display_brightness : -1;
        const char *hdmi = strcmp(s->hdmi_mode, "external") == 0
                         ? "External" : "Mirror";
        if (p >= 0 && s->display_info_valid && s->display_refresh_hz > 0.5f)
            snprintf(out, out_sz, "%d%% • %s • %dHz", p, hdmi,
                     (int)(s->display_refresh_hz + 0.5f));
        else if (p >= 0)
            snprintf(out, out_sz, "%d%% • %s", p, hdmi);
        else
            snprintf(out, out_sz, "%s", hdmi);
        break;
    }
    case 1: {
        const struct shell_palette_desc *pal =
            shell_palette_at(shell_palette_index());
        const struct shell_accent_desc *acc =
            shell_accent_at(shell_accent_index());
        snprintf(out, out_sz, "%s • %s",
                 pal ? pal->label : "Blue",
                 acc ? acc->label : "Auto");
        break;
    }
    case 2: {
        int vol = s->audio_volume_percent;
        if (vol < 0) vol = 0;
        if (vol > 100) vol = 100;
        snprintf(out, out_sz, "%d%% Volume • ALSA", vol);
        break;
    }
    case 3: {
        const char *model = playos_system_device_model();
        snprintf(out, out_sz, "%s • Live Test",
                 (model && model[0]) ? model : "Controller");
        break;
    }
    case 4: {
        int valid = s->settings_bt_status_valid;
        char summary[64];

        bt_model_summary(&s->settings_bt, valid, s->hw_cap_bluetooth,
                         summary, sizeof(summary));
        snprintf(out, out_sz, "%s", summary);
        break;
    }
    case 5: {
        const char *profile = "Balanced";
        if (s->power_info.active_profile == PLAYOS_PERF_POWER_SAVE)
            profile = "Power Save";
        else if (s->power_info.active_profile == PLAYOS_PERF_PERFORMANCE)
            profile = "Performance";
        if (s->power_info_valid && s->power_info.battery_percent >= 0)
            snprintf(out, out_sz, "%s • %d%%", profile,
                     s->power_info.battery_percent);
        else
            snprintf(out, out_sz, "%s", profile);
        break;
    }
    case 6: {
        const char *st = net_state(s);
        const char *ssid = net_ssid(s);
        const char *label = "Offline";
        if (st && strcmp(st, "connected") == 0)
            label = "Connected";
        else if (st && strcmp(st, "connecting") == 0)
            label = "Connecting";
        else if (st && strcmp(st, "failed") == 0)
            label = "Failed";
        if (strcmp(label, "Connected") == 0 && ssid && ssid[0])
            snprintf(out, out_sz, "%s • %.42s", label, ssid);
        else
            snprintf(out, out_sz, "%s", label);
        break;
    }
    case 7: {
        struct statvfs st;
        if (statvfs(shell_data_dir(), &st) == 0 && st.f_frsize > 0) {
            unsigned long long gb =
                (unsigned long long)st.f_bavail *
                (unsigned long long)st.f_frsize / (1024ULL * 1024ULL * 1024ULL);
            snprintf(out, out_sz, "%llu GB Free • /data", gb);
        } else {
            snprintf(out, out_sz, "Storage overview");
        }
        break;
    }
    default:
        snprintf(out, out_sz, "Updates • Profiles • Time");
        break;
    }
}

static void
settings_area_summary_power(struct playos_shell *s)
{
    if (!s->power_info_valid &&
        playos_power_get_info(&s->power_info) == 0)
        s->power_info_valid = true;
}

int
settings_adjust_brightness(struct playos_shell *s, int delta)
{
    int current = s->display_brightness_valid ? s->display_brightness : 50;
    int target = current + delta;

    if (target < 0)
        target = 0;
    if (target > 100)
        target = 100;

    if (playos_display_set_brightness(target) == 0) {
        s->display_brightness = target;
        s->display_brightness_valid = true;
        settings_mark_dirty(s);
        return target;
    }

    /* Re-sync from the real value: the write may have been rejected but the
     * node may still be readable, and on no-node hardware both fail. */
    {
        int p = -1;
        if (playos_display_get_brightness(&p) == 0) {
            s->display_brightness = p;
            s->display_brightness_valid = true;
            return p;
        }
    }

    s->display_brightness = -1;
    s->display_brightness_valid = false;
    return -1;
}

/* Scan /data/updates for exactly one *.playosb bundle. Returns true and
 * records its path in s->update_bundle_path when there is exactly one;
 * otherwise clears the found flag and returns false. */
bool
settings_scan_update_bundle(struct playos_shell *s)
{
    s->update_bundle_found = false;
    s->update_bundle_path[0] = '\0';

    char upd_dir[512];
    if (shell_data_path(upd_dir, sizeof(upd_dir), "updates") != 0)
        return false;
    DIR *dir = opendir(upd_dir);
    if (!dir)
        return false;

    struct dirent *de;
    while ((de = readdir(dir)) != NULL) {
        const char *name = de->d_name;
        if (name[0] == '.')
            continue;

        size_t len = strlen(name);
        if (len <= 8)
            continue;
        if (strcmp(name + len - 8, ".playosb") != 0)
            continue;

        if (s->update_bundle_found) {
            /* More than one bundle: ambiguous, clear and bail. */
            s->update_bundle_found = false;
            s->update_bundle_path[0] = '\0';
            closedir(dir);
            return false;
        }

        snprintf(s->update_bundle_path, sizeof(s->update_bundle_path),
                 "%s/updates/%s", shell_data_dir(), name);
        s->update_bundle_found = true;
    }

    closedir(dir);
    return s->update_bundle_found;
}

/* ── Enter ─────────────────────────────────────────────────────────────── */

/* S13.7: detect the install payload on the boot medium. A live/installer USB
 * image carries rootfs.squashfs + BOOTX64.EFI on its playos-a partition; an
 * installed system has no such partition, so the Settings action is hidden.
 *
 * The internal NVMe of a previously-installed PlayOS also carries a partition
 * labeled playos-a (a raw squashfs slot), so we MUST only accept the payload
 * when it lives on a removable disk — otherwise booting the USB while an
 * installed system exists would resolve to the NVMe slot and hide the action. */

static int
settings_read_int_file(const char *path, int *out)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    int r = fscanf(f, "%d", out) == 1 ? 0 : -1;
    fclose(f);
    return r;
}

/* /dev/sda2 -> /dev/sda; /dev/nvme0n1p2 -> /dev/nvme0n1. */
static void
settings_strip_partition_suffix(const char *dev, char *out, size_t out_sz)
{
    size_t len = strlen(dev);
    while (len > 0 && isdigit((unsigned char)dev[len - 1]))
        len--;
    if (len > 0 && dev[len - 1] == 'p')
        len--;
    if (len >= out_sz)
        len = out_sz - 1;
    memcpy(out, dev, len);
    out[len] = '\0';
}

/* True when the given whole-disk sysfs name reports removable=1. */
static int
settings_disk_removable(const char *disk_name)
{
    char rb[192];
    snprintf(rb, sizeof(rb), "/sys/block/%s/removable", disk_name);
    int removable = 0;
    return settings_read_int_file(rb, &removable) == 0 && removable == 1;
}

/* Try one partition: mount it read-only and look for the payload files. */
static bool
settings_payload_on_device(const char *dev)
{
    char mnt_buf[512];
    if (shell_runtime_path(mnt_buf, sizeof(mnt_buf), "payload-check") != 0)
        return false;
    const char *mnt = mnt_buf;

    /* Mount under /run, never /mnt: on an installed system / is a read-only
     * squashfs and mkdir("/mnt/...") fails there with EROFS. */
    if (mkdir(mnt, 0755) != 0 && errno != EEXIST)
        return false;

    if (mount(dev, mnt, "ext2", MS_RDONLY, NULL) != 0 &&
        mount(dev, mnt, "ext4", MS_RDONLY, NULL) != 0)
        return false;

    char squashfs[544], efi[544];
    snprintf(squashfs, sizeof(squashfs), "%s/rootfs.squashfs", mnt);
    snprintf(efi, sizeof(efi), "%s/BOOTX64.EFI", mnt);

    bool ok = access(squashfs, R_OK) == 0 && access(efi, R_OK) == 0;
    umount(mnt);

    if (ok)
        PLAYOS_LOG_I("shell", "install payload: found on %s", dev);
    return ok;
}

/* S13.7 / S14-P1: detect the install payload on the boot medium.
 *
 * A live/installer USB carries rootfs.squashfs + BOOTX64.EFI on its playos-a
 * partition. Every *name*-based way of finding that partition is unreliable:
 *
 *   - partition and filesystem names ("playos-a", "playos-data", "ESP") are
 *     shared with the internal disk of an installed system, and
 *     /dev/disk/by-label/playos-a gets repointed between the two as udev sees
 *     them - measured on hardware, it alternates;
 *   - the sysfs `removable` flag is 0 for the stick behind a dock/hub (also
 *     measured), which silently hid the install action altogether.
 *
 * So: try every partition and accept only one whose *contents* look like the
 * payload. The internal disk's playos-a slot cannot pass - it is a squashfs
 * slot, not an ext2/ext4 filesystem with a rootfs.squashfs file in it. Removable
 * disks are tried first only to keep the common case fast. */
bool
settings_install_payload_present(struct playos_shell *s)
{
    s->installer_payload_dev[0] = '\0';

    for (int pass = 0; pass < 2; pass++) {
        DIR *d = opendir("/sys/class/block");
        if (!d)
            return false;

        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.')
                continue;

            char sysp[288];
            snprintf(sysp, sizeof(sysp), "/sys/class/block/%s/partition",
                     de->d_name);
            if (access(sysp, F_OK) != 0)
                continue;                     /* not a partition */

            char dev[96], whole[96];
            snprintf(dev, sizeof(dev), "/dev/%.*s",
                     (int)(sizeof(dev) - sizeof("/dev/")), de->d_name);
            settings_strip_partition_suffix(dev, whole, sizeof(whole));
            const char *wn = strrchr(whole, '/');
            wn = wn ? wn + 1 : whole;

            /* Pass 0: removable media (the usual stick) first. Pass 1: the rest. */
            bool removable = settings_disk_removable(wn);
            if ((pass == 0) != removable)
                continue;

            if (settings_payload_on_device(dev)) {
                /* Remember *which* partition it was: the installer must read the
                 * payload from here, and every name-based way of finding it again
                 * is ambiguous (the internal disk has a playos-a too). */
                snprintf(s->installer_payload_dev, sizeof(s->installer_payload_dev),
                         "%s", dev);
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }

    PLAYOS_LOG_W("shell", "install payload: no partition carries "
                 "rootfs.squashfs + BOOTX64.EFI");
    return false;
}

/* S14 P4: the Input tab hosts the Live Input Test, a diagnostic whose whole
 * point is watching axes move. Analog input is deliberately not "activity" for
 * the idle throttle (the Ally's stick rests with a +/-128 oscillation), so this
 * screen asks for full frame rate explicitly. */
bool
screen_settings_wants_full_rate(const struct playos_shell *s)
{
    return s->settings_hub_open &&
           (s->settings_tab == TAB_INPUT || s->settings_tab == TAB_BLUETOOTH);
}

/* ── Sprint 98: hardware policy actions (battery limit / TDP / overdrive) ── */

static void
settings_refresh_hw_caps(struct playos_shell *s)
{
    if (s->session_mode) {
        /* Sprint 135: no device sysfs / hardware policy in a desktop session. */
        s->hw_cap_battery_limit = 0;
        s->hw_cap_tdp = 0;
        s->hw_cap_panel_overdrive = 0;
        s->hw_cap_bluetooth = 0;
        return;
    }
    s->hw_cap_battery_limit =
        playos_device_has_capability("power.battery_limit") ? 1 : 0;
    s->hw_cap_tdp = playos_device_has_capability("power.tdp") ? 1 : 0;
    s->hw_cap_panel_overdrive =
        playos_device_has_capability("display.panel_overdrive") ? 1 : 0;
    s->hw_cap_bluetooth =
        playos_device_has_capability("wireless.bluetooth") ? 1 : 0;
}

static void
settings_hw_failed(struct playos_shell *s, const char *what, const char *reason)
{
    char msg[128];

    snprintf(msg, sizeof(msg), "%s failed (%s)", what,
             (reason && reason[0]) ? reason : "error");
    shell_toast_push(s, msg, 2.8);
    shell_ui_tone_play(s, SHELL_TONE_ERROR);
    PLAYOS_LOG_W("shell", "%s failed: %s", what,
                 (reason && reason[0]) ? reason : "error");
}

static void
settings_change_battery_limit(struct playos_shell *s, int left)
{
    int next = settings_cycle_battery_limit(s->hw_battery_limit, left);
    char value[8], reason[32] = {0};

    snprintf(value, sizeof(value), "%d", next);
    if (playos_trusted_set_hardware_policy(-1, "battery_limit", value,
                                           reason, sizeof(reason)) != 0) {
        settings_hw_failed(s, "Battery limit", reason);
        return;
    }
    s->hw_battery_limit = next;
    (void)settings_write_plain_file("battery-limit", value);
    shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    PLAYOS_LOG_I("shell", "battery limit -> %d%%", next);
}

static void
settings_change_tdp_preset(struct playos_shell *s, int left)
{
    const char *next = settings_cycle_tdp_preset(s->hw_tdp_preset, left);
    char reason[32] = {0};

    if (playos_trusted_set_hardware_policy(-1, "tdp_preset", next,
                                           reason, sizeof(reason)) != 0) {
        if (strcmp(reason, "thermal_denied") == 0) {
            shell_toast_push(s, "TDP preset refused while hot", 2.8);
            shell_ui_tone_play(s, SHELL_TONE_ERROR);
            PLAYOS_LOG_W("shell", "tdp preset denied: thermal");
        } else {
            settings_hw_failed(s, "TDP preset", reason);
        }
        return;
    }
    snprintf(s->hw_tdp_preset, sizeof(s->hw_tdp_preset), "%s", next);
    (void)settings_write_plain_file("tdp-preset", next);
    shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    PLAYOS_LOG_I("shell", "tdp preset -> %s", next);
}

static void
settings_change_panel_overdrive(struct playos_shell *s)
{
    int next = s->hw_panel_overdrive ? 0 : 1;
    char value[8], reason[32] = {0};

    snprintf(value, sizeof(value), "%d", next);
    if (playos_trusted_set_hardware_policy(-1, "panel_overdrive", value,
                                           reason, sizeof(reason)) != 0) {
        settings_hw_failed(s, "Panel overdrive", reason);
        return;
    }
    s->hw_panel_overdrive = next;
    (void)settings_write_plain_file("panel-overdrive", value);
    shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    PLAYOS_LOG_I("shell", "panel overdrive -> %d", next);
}

/* Sprint 99: Settings → Input Bluetooth rows/pairing (defined below). */
static void settings_bt_reset(struct playos_shell *s);
static int settings_bt_update(struct playos_shell *s);
static void settings_bt_poll(struct playos_shell *s);
static void draw_toggle_row(struct playos_shell *s, const char *label,
                            const char *state, bool on, float y,
                            int selected);

static void
settings_select_tab(struct playos_shell *s, int tab)
{
    if (tab < 0 || tab >= TAB_COUNT || tab == s->settings_tab)
        return;
    s->settings_tab = tab;
    s->settings_hub_cursor = settings_hub_from_tab(tab);
    s->settings_content_scroll = 0.0f;
    s->settings_tab_scroll = 0.0f;
    if (tab == TAB_APPEARANCE)
        s->settings_appearance_cursor = 0;
    if (tab == TAB_DISPLAY)
        s->settings_display_cursor = 0;
    if (tab == TAB_POWER)
        s->settings_perf_cursor = 0;
    if (tab == TAB_BLUETOOTH)
        settings_bt_reset(s);
    shell_ui_tone_play(s, SHELL_TONE_MOVE);
}

static void
settings_open_area(struct playos_shell *s, int tab)
{
    if (tab < 0 || tab >= TAB_COUNT)
        return;
    s->settings_tab = tab;
    s->settings_hub_cursor = settings_hub_from_tab(tab);
    s->settings_hub_open = 1;
    if (tab == TAB_APPEARANCE)
        s->settings_appearance_cursor = 0;
    if (tab == TAB_DISPLAY)
        s->settings_display_cursor = 0;
    if (tab == TAB_POWER)
        s->settings_perf_cursor = 0;
    if (tab == TAB_BLUETOOTH)
        settings_bt_reset(s);
    s->settings_content_scroll = 0.0f;
    s->settings_tab_scroll = 0.0f;
}

void
screen_settings_enter(struct playos_shell *s)
{
    int pending = s->settings_pending_tab;

    s->settings_pending_tab = -1;
    s->settings_font_open = 0;
    settings_refresh_hw_caps(s);
    if (pending >= 0 && pending < TAB_COUNT) {
        settings_open_area(s, pending);
    } else {
        s->settings_hub_open = 0;
        s->settings_hub_cursor = 0;
        s->settings_hub_scroll = 0.0f;
        s->settings_tab = TAB_DISPLAY;
        s->settings_content_scroll = 0.0f;
        s->settings_tab_scroll = 0.0f;
    }
    shell_refresh_boot_slot(s);
}

void
screen_settings_update(struct playos_shell *s)
{
    if (s->power_confirm || s->update_restart_confirm) {
        screen_system_update_modal(s);
        return;
    }

    if (!s->settings_hub_open) {
        /* S115: the hub shows the Bluetooth card summary, so poll status at
         * 1 Hz while the Settings hub is visible. */
        if (s->settings_bt_next_poll <= s->elapsed_time) {
            s->settings_bt_next_poll = s->elapsed_time + 1.0;
            settings_bt_poll(s);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            s->settings_hub_cursor = settings_hub_move_h(
                s->settings_hub_cursor, -1, SETTINGS_HUB_CARDS);
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            s->settings_hub_cursor = settings_hub_move_h(
                s->settings_hub_cursor, 1, SETTINGS_HUB_CARDS);
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (settings_hub_card_row(s->settings_hub_cursor) == 0) {
                shell_topbar_focus_enter(s);
                return;
            }
            s->settings_hub_cursor = settings_hub_move_v(
                s->settings_hub_cursor, -1, SETTINGS_HUB_CARDS);
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            int prev = s->settings_hub_cursor;

            s->settings_hub_cursor = settings_hub_move_v(
                s->settings_hub_cursor, 1, SETTINGS_HUB_CARDS);
            if (s->settings_hub_cursor != prev)
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            int idx = s->settings_hub_cursor;
            int tab = settings_area_tab(idx);

            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            if (tab >= 0) {
                settings_open_area(s, tab);
            } else if (idx == 6) {
                shell_switch_screen(s, SCREEN_NETWORK);
            } else if (idx == 7) {
                shell_switch_screen(s, SCREEN_STORAGE);
            } else if (idx == 8) {
                shell_switch_screen(s, SCREEN_SYSTEM);
            } else {
                shell_toast_push(s, "Storage & saves tools are coming soon",
                                 2.5);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            shell_switch_screen(s, SCREEN_HOME);
        }
        return;
    }

    if (s->settings_font_open) {
        int count = shell_font_count();
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
            s->settings_font_cursor =
                (s->settings_font_cursor + count - 1) % count;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
            s->settings_font_cursor =
                (s->settings_font_cursor + 1) % count;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            const struct shell_font_desc *fd =
                shell_font_at(s->settings_font_cursor);
            if (fd) {
                if (render_font_family_available(fd->id)) {
                    shell_font_apply(fd->id);
                    settings_mark_dirty(s);
                    shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                } else {
                    shell_toast_push(s, "Font files are unavailable", 2.2);
                    shell_ui_tone_play(s, SHELL_TONE_ERROR);
                }
            }
            s->settings_font_open = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->settings_font_open = 0;
            shell_ui_tone_play(s, SHELL_TONE_BACK);
        }
        return;
    }

    if ((s->settings_tab == TAB_AUDIO || s->settings_tab == TAB_INPUT) &&
        shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        shell_topbar_focus_enter(s);
        return;
    }

    if (s->settings_hub_cursor == 5)
        settings_area_summary_power(s);

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        settings_select_tab(s, (s->settings_tab + TAB_COUNT - 1) % TAB_COUNT);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        settings_select_tab(s, (s->settings_tab + 1) % TAB_COUNT);
        return;
    }

    if (s->settings_tab == TAB_DISPLAY) {
        int p = -1;
        if (playos_display_get_brightness(&p) == 0) {
            s->display_brightness = p;
            s->display_brightness_valid = true;
        } else {
            s->display_brightness = -1;
            s->display_brightness_valid = false;
        }

        int *cursor = &s->settings_display_cursor;
        int max_row = 1 + (s->hw_cap_panel_overdrive ? 1 : 0);
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (*cursor > max_row)
            *cursor = max_row;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (*cursor == 0) {
                shell_topbar_focus_enter(s);
                return;
            }
            (*cursor)--;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
            *cursor < max_row)
            (*cursor)++;

        if (*cursor == 0) {
            if (left)
                settings_adjust_brightness(s, -5);
            if (right)
                settings_adjust_brightness(s, 5);
        } else if (*cursor == 1) {
            if (left || right || south) {
                bool external = strcmp(s->hdmi_mode, "external") == 0;
                external = !external;
                snprintf(s->hdmi_mode, sizeof(s->hdmi_mode), "%s",
                         external ? "external" : "mirror");
                (void)settings_write_hdmi_mode(s->hdmi_mode);
                settings_mark_dirty(s);
            }
        } else if (*cursor == 2 && s->hw_cap_panel_overdrive) {
            if (left || right || south)
                settings_change_panel_overdrive(s);
        }
    } else if (s->settings_tab == TAB_POWER) {
        int rows = settings_perf_row_count(s->hw_cap_battery_limit,
                                           s->hw_cap_tdp);
        int *cursor = &s->settings_perf_cursor;

        if (rows < 1)
            rows = 1;
        if (*cursor < 0)
            *cursor = 0;
        if (*cursor >= rows)
            *cursor = rows - 1;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (*cursor == 0) {
                shell_topbar_focus_enter(s);
                return;
            }
            (*cursor)--;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            if (*cursor < rows - 1)
                (*cursor)++;
        }
        if (!s->power_info_valid &&
            playos_power_get_info(&s->power_info) == 0)
            s->power_info_valid = true;

        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (left || right || south) {
            int kind = settings_perf_row_kind(*cursor,
                                              s->hw_cap_battery_limit,
                                              s->hw_cap_tdp);

            if (kind == 0) {
                static const PlayOSPerfProfile order[3] = {
                    PLAYOS_PERF_BALANCED,
                    PLAYOS_PERF_PERFORMANCE,
                    PLAYOS_PERF_POWER_SAVE
                };
                int idx = 0;

                for (int i = 0; i < 3; i++)
                    if (order[i] == s->power_info.active_profile)
                        idx = i;

                idx = (idx + ((left && !right) ? 2 : 1)) % 3;
                PlayOSPerfProfile next = order[idx];

                if (playos_power_request_profile(next) == 0) {
                    s->power_info.active_profile = next;
                    s->power_info_valid = true;
                    settings_mark_dirty(s);
                    PLAYOS_LOG_I("shell", "performance profile -> %s",
                                 next == PLAYOS_PERF_PERFORMANCE ? "Performance" :
                                 next == PLAYOS_PERF_POWER_SAVE ? "Power Save" :
                                 "Balanced");
                } else {
                    PLAYOS_LOG_W("shell", "performance profile change denied");
                }
            } else if (kind == 1) {
                settings_change_battery_limit(s, left && !right);
            } else if (kind == 2) {
                settings_change_tdp_preset(s, left && !right);
            }
        }
    } else if (s->settings_tab == TAB_APPEARANCE) {
        int *cursor = &s->settings_appearance_cursor;
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (*cursor == 0) {
                shell_topbar_focus_enter(s);
                return;
            }
            (*cursor)--;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) && *cursor < 13)
            (*cursor)++;

        if (*cursor == 0 && (left || right || south)) {
            int count = shell_palette_count();
            int idx = shell_palette_index();
            idx = (idx + (left ? count - 1 : 1)) % count;
            if (shell_palette_at(idx))
                shell_theme_apply(shell_palette_at(idx)->id);
            settings_mark_dirty(s);
        } else if (*cursor == 1 && (left || right || south)) {
            int count = shell_accent_count();
            int idx = shell_accent_index();
            idx = (idx + (left ? count - 1 : 1)) % count;
            if (shell_accent_at(idx))
                shell_accent_apply(shell_accent_at(idx)->id);
            settings_mark_dirty(s);
        } else if (*cursor == 2 && (left || right || south)) {
            s->status_bar_mode = (s->status_bar_mode == SHELL_STATUS_BAR_OFF)
                               ? SHELL_STATUS_BAR_FULL : SHELL_STATUS_BAR_OFF;
            shell_status_bar_setting_save(s);
        } else if (*cursor >= 3 && *cursor <= 7 &&
                   (left || right || south)) {
            bool *flag = *cursor == 3 ? &s->status_time
                       : *cursor == 4 ? &s->status_wifi
                       : *cursor == 5 ? &s->status_battery
                       : *cursor == 6 ? &s->status_profile
                                      : &s->status_hz;
            *flag = south ? !*flag : right;
            settings_mark_dirty(s);
        } else if (*cursor == 8 && (left || right || south)) {
            s->reduce_motion = south ? !s->reduce_motion : right;
            shell_reduce_motion_setting_save(s);
        } else if (*cursor == 9 && (left || right || south)) {
            s->ui_sounds = south ? !s->ui_sounds : right;
            shell_ui_sounds_setting_save(s);
            shell_ui_sounds_set_enabled(s, s->ui_sounds);
        } else if (*cursor == 10 && (left || right || south)) {
            s->waves_stars = south ? !s->waves_stars : right;
            settings_mark_dirty(s);
        } else if (*cursor == 11 && (left || right || south)) {
            static const int opts[3] = { 100, 110, 120 };
            int idx = s->text_scale >= 120 ? 2
                    : (s->text_scale >= 110 ? 1 : 0);

            idx = (idx + (left ? 2 : 1)) % 3;
            s->text_scale = opts[idx];
            ui_metrics_set_text_scale((float)s->text_scale / 100.0f);
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
            settings_mark_dirty(s);
        } else if (*cursor == 12 && (left || right || south)) {
            if (south) {
                s->settings_font_open = 1;
                s->settings_font_cursor = shell_font_index();
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            } else {
                int count = shell_font_count();
                int idx = shell_font_index();
                for (int step = 0; step < count; step++) {
                    idx = (idx + (left ? count - 1 : 1)) % count;
                    if (shell_font_at(idx) &&
                        render_font_family_available(shell_font_at(idx)->id))
                        break;
                }
                if (shell_font_at(idx)) {
                    shell_font_apply(shell_font_at(idx)->id);
                    settings_mark_dirty(s);
                    shell_ui_tone_play(s, SHELL_TONE_MOVE);
                }
            }
        } else if (*cursor == 13 && (left || right || south)) {
            int pack = icon_registry_pack();

            if (left && !right)
                pack = SHELL_ICON_PACK_PLAYOS;
            else if (right && !left)
                pack = SHELL_ICON_PACK_LUCIDE;
            else
                pack = pack == SHELL_ICON_PACK_LUCIDE
                     ? SHELL_ICON_PACK_PLAYOS : SHELL_ICON_PACK_LUCIDE;
            icon_registry_set_pack(pack);
            settings_mark_dirty(s);
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }

    } else if (s->settings_tab == TAB_BLUETOOTH) {
        if (settings_bt_update(s))
            return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        s->settings_hub_cursor = settings_hub_from_tab(s->settings_tab);
        s->settings_hub_open = 0;
        s->settings_content_scroll = 0.0f;
        s->settings_tab_scroll = 0.0f;
    }
}

struct settings_layout {
    float u;
    float panel_x, panel_y, panel_w, panel_h;
    float x, y, w;
    float body, meta, small;
    float body_px, meta_px;
};

static void
settings_layout_get(struct playos_shell *s, struct settings_layout *l)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float safe_x = XMB_SAFE_X * l->u;
    float safe_y = XMB_SAFE_Y * l->u;
    float pad = 28.0f * l->u;

    l->panel_x = safe_x;
    l->panel_y = safe_y + 132.0f * l->u;
    l->panel_w = w - 2.0f * safe_x;
    l->panel_h = h - l->panel_y - (safe_y + 12.0f * l->u);
    l->x = l->panel_x + pad;
    l->y = l->panel_y + 30.0f * l->u;
    l->w = l->panel_w - pad * 2.0f;
    l->body = xmb_font_scale(17.0f, l->u);
    l->meta = xmb_font_scale(13.0f, l->u);
    l->small = xmb_font_scale(11.0f, l->u);
    l->body_px = (float)render_font_size(l->body);
    l->meta_px = (float)render_font_size(l->meta);
}

static void
settings_draw_header(struct playos_shell *s, float u, const char *title)
{
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float header_y = safe_y + 72.0f * u;
    float title_scale = xmb_font_scale(34.0f, u);

    render_draw_text_face(RENDER_FONT_DISPLAY, title, safe_x, header_y,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);
}

static void
settings_draw_area_panel(struct playos_shell *s)
{
    float u = (float)s->output_height / 720.0f;
    struct settings_layout l;

    l.u = u;
    settings_layout_get(s, &l);
    render_draw_rect_rounded(l.panel_x, l.panel_y, l.panel_w, l.panel_h,
                             XMB_CARD_RADIUS * u,
                             XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                             XMB_SURF_LOW_B, 0.76f);
    render_draw_rect_rounded_lines(l.panel_x, l.panel_y, l.panel_w,
                                   l.panel_h, XMB_CARD_RADIUS * u,
                                   1.0f * u, XMB_OUTLINE_VAR_R,
                                   XMB_OUTLINE_VAR_G, XMB_OUTLINE_VAR_B,
                                   0.78f);
}

static void
settings_draw_area_icon(struct playos_shell *s, int idx, float cx, float cy,
                        float size, float r, float g, float b, float a)
{
    float h = size * 0.5f;

    /* S116: Lucide pack uses the vendored SVG subset; any raster failure
     * falls through to the procedural PlayOS glyph below. */
    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE) {
        const char *ln = icon_registry_lucide_setting_name(idx);
        float lsize = size * 1.15f;

        if (ln && shell_icons_draw_lucide(ln, cx - lsize * 0.5f,
                                          cy - lsize * 0.5f, lsize,
                                          r, g, b, a))
            return;
    }

    switch (idx) {
    case 0: /* display */
        render_draw_rect_rounded_lines(cx - h, cy - h * 0.74f, size,
                                       size * 0.72f, size * 0.12f,
                                       size * 0.08f, r, g, b, a);
        render_draw_line(cx, cy - h * 0.02f, cx, cy + h * 0.42f,
                         size * 0.08f, r, g, b, a);
        render_draw_line(cx - h * 0.42f, cy + h * 0.42f,
                         cx + h * 0.42f, cy + h * 0.42f,
                         size * 0.08f, r, g, b, a);
        break;
    case 1: /* palette */
        render_draw_circle_lines(cx, cy, size * 0.42f, r, g, b, a);
        render_draw_circle(cx - size * 0.14f, cy - size * 0.10f,
                           size * 0.07f, r, g, b, a);
        render_draw_circle(cx + size * 0.10f, cy - size * 0.14f,
                           size * 0.07f, r, g, b, a);
        render_draw_circle(cx + size * 0.13f, cy + size * 0.12f,
                           size * 0.07f, r, g, b, a);
        break;
    case 2: /* audio bars */
        for (int i = 0; i < 4; i++) {
            float bh = size * (0.28f + 0.16f * (float)i);
            float bx = cx - h + (float)i * size * 0.27f;

            render_draw_rect_rounded(bx, cy + h * 0.5f - bh,
                                     size * 0.16f, bh, size * 0.06f,
                                     r, g, b, a);
        }
        break;
    case 3:
        shell_icons_draw_icon(s, SHELL_ICON_GAMES, cx - h, cy - h,
                              size, r, g, b, a);
        break;
    case 4: { /* bluetooth rune */
        float t = size * 0.08f;

        render_draw_line(cx, cy - h * 0.85f, cx, cy + h * 0.85f,
                         t, r, g, b, a);
        render_draw_line(cx, cy - h * 0.85f, cx + h * 0.45f,
                         cy - h * 0.35f, t, r, g, b, a);
        render_draw_line(cx + h * 0.45f, cy - h * 0.35f, cx, cy,
                         t, r, g, b, a);
        render_draw_line(cx, cy, cx + h * 0.45f, cy + h * 0.35f,
                         t, r, g, b, a);
        render_draw_line(cx + h * 0.45f, cy + h * 0.35f, cx,
                         cy + h * 0.85f, t, r, g, b, a);
        break;
    }
    case 5:
        shell_icons_draw_icon(s, SHELL_ICON_POWER, cx - h, cy - h,
                              size, r, g, b, a);
        break;
    case 6:
        shell_icons_draw_icon(s, SHELL_ICON_NETWORK, cx - h, cy - h,
                              size, r, g, b, a);
        break;
    case 7: /* storage drive */
        render_draw_rect_rounded_lines(cx - h, cy - h * 0.42f, size,
                                       size * 0.84f, size * 0.16f,
                                       size * 0.08f, r, g, b, a);
        render_draw_circle(cx + h * 0.52f, cy + h * 0.18f, size * 0.07f,
                           r, g, b, a);
        render_draw_line(cx - h * 0.60f, cy + h * 0.18f,
                         cx + h * 0.20f, cy + h * 0.18f,
                         size * 0.08f, r, g, b, a);
        break;
    default:
        shell_icons_draw_icon(s, SHELL_ICON_SYSTEM, cx - h, cy - h,
                              size, r, g, b, a);
        break;
    }
}

static void
settings_draw_hub_card(struct playos_shell *s, float u, float x, float y,
                       float cw, float ch, int idx, int focused)
{
    float pad = 18.0f * u;
    float radius = 16.0f * u;
    float icon_sz = 48.0f * u;
    float title_scale = xmb_font_scale(16.0f, u);
    float sub_scale = xmb_font_scale(11.5f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_px = (float)render_font_size(sub_scale);
    char summary[96];
    float title_y = y + ch - pad - title_px - sub_px - 6.0f * u;
    float chev_cx = x + cw - pad - 6.0f * u;
    float chev_cy = y + pad + icon_sz * 0.5f;

    settings_area_summary(s, idx, summary, sizeof(summary));
    if (focused) {
        xmb_draw_glow(x + cw * 0.5f, y + ch * 0.5f, ch * 0.72f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.22f);
        render_draw_rect_rounded(x, y, cw, ch, radius,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.88f);
        render_draw_rect_rounded_lines(x, y, cw, ch, radius, 2.0f * u,
                                       XMB_FOCUS_R, XMB_FOCUS_G,
                                       XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_rect_rounded(x, y, cw, ch, radius,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.72f);
        render_draw_rect_rounded_lines(x, y, cw, ch, radius, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.80f);
    }

    /* S115 polish: the category glyph is larger and centred in the upper
     * part of the card, clear of the title/summary block at the bottom. */
    settings_draw_area_icon(s, idx, x + cw * 0.5f, y + ch * 0.38f, icon_sz,
                            focused ? XMB_FOCUS_R : XMB_PRIMARY_R,
                            focused ? XMB_FOCUS_G : XMB_PRIMARY_G,
                            focused ? XMB_FOCUS_B : XMB_PRIMARY_B, 0.98f);
    render_draw_line(chev_cx - 3.0f * u, chev_cy - 7.0f * u,
                     chev_cx + 3.0f * u, chev_cy,
                     2.0f * u, focused ? XMB_FOCUS_R : XMB_OUTLINE_R,
                     focused ? XMB_FOCUS_G : XMB_OUTLINE_G,
                     focused ? XMB_FOCUS_B : XMB_OUTLINE_B, 0.90f);
    render_draw_line(chev_cx + 3.0f * u, chev_cy,
                     chev_cx - 3.0f * u, chev_cy + 7.0f * u,
                     2.0f * u, focused ? XMB_FOCUS_R : XMB_OUTLINE_R,
                     focused ? XMB_FOCUS_G : XMB_OUTLINE_G,
                     focused ? XMB_FOCUS_B : XMB_OUTLINE_B, 0.90f);

    if (focused)
        xmb_draw_text_glow_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                k_area_titles[idx], x + pad, title_y,
                                title_scale, XMB_GLOW_CYAN_R,
                                XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.20f);
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                  k_area_titles[idx], x + pad, title_y,
                                  title_scale, cw - 2.0f * pad,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, summary,
                                  x + pad, title_y + title_px + 6.0f * u,
                                  sub_scale, cw - 2.0f * pad,
                                  focused ? XMB_PRIMARY_R
                                          : XMB_ON_SURF_VAR_R,
                                  focused ? XMB_PRIMARY_G
                                          : XMB_ON_SURF_VAR_G,
                                  focused ? XMB_PRIMARY_B
                                          : XMB_ON_SURF_VAR_B, 0.95f);
}

struct settings_hub_layout {
    float u, safe_x, safe_y, content_w;
    float grid_top, grid_h, footer_top;
    float gap, preview_h, preview_gap;
    float card_w, card_h, rows, content_h;
    float preview_y, preview_actual;
    int   nrows;
};

static void
settings_hub_layout_get(struct playos_shell *s, struct settings_hub_layout *L)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    memset(L, 0, sizeof(*L));
    if (w <= 0.0f || h <= 0.0f)
        return;
    L->u = h / 720.0f;
    L->safe_x = XMB_SAFE_X * L->u;
    L->safe_y = XMB_SAFE_Y * L->u;
    L->content_w = w - 2.0f * L->safe_x;
    {
        float header_y = L->safe_y + 72.0f * L->u;
        float title_scale = xmb_font_scale(34.0f, L->u);
        float title_px = (float)render_font_size(title_scale);

        L->grid_top = header_y + title_px + 28.0f * L->u;
    }
    L->footer_top = h - L->safe_y - 12.0f * L->u;
    L->gap = 16.0f * L->u;
    L->preview_h = 62.0f * L->u;
    L->preview_gap = 14.0f * L->u;
    L->card_w = (L->content_w - L->gap * 3.0f) / 4.0f;
    L->grid_h = L->footer_top - L->preview_h - L->preview_gap - L->grid_top;
    L->card_h = (L->grid_h - L->gap) * 0.5f;
    if (L->card_h < 96.0f * L->u)
        L->card_h = 96.0f * L->u;
    L->nrows = settings_hub_rows(SETTINGS_HUB_CARDS);
    L->rows = (float)L->nrows;
    L->content_h = L->rows * L->card_h + (L->rows - 1.0f) * L->gap;
    L->preview_y = L->grid_top + L->card_h * 2.0f + L->gap
                 + L->preview_gap;
    L->preview_actual = L->footer_top - L->preview_y;
}

static void
settings_draw_hub_scroll_indicator(struct playos_shell *s,
                                   const struct settings_hub_layout *L,
                                   float scroll)
{
    float max, frac, x, cy, spacing, r;
    int active;

    if (L->nrows <= SETTINGS_HUB_VISIBLE_ROWS)
        return;
    max = settings_hub_max_scroll(L->grid_h, L->card_h, L->gap,
                                  SETTINGS_HUB_CARDS);
    frac = max > 0.0f ? scroll / max : 0.0f;
    if (frac < 0.0f)
        frac = 0.0f;
    if (frac > 1.0f)
        frac = 1.0f;
    active = (int)(frac * (float)(L->nrows - 1) + 0.5f);
    x = (float)s->output_width - L->safe_x * 0.45f;
    spacing = 14.0f * L->u;
    cy = L->grid_top + L->grid_h * 0.5f
       - (float)(L->nrows - 1) * spacing * 0.5f;
    r = 3.0f * L->u;
    for (int i = 0; i < L->nrows; i++) {
        float y = cy + (float)i * spacing;

        if (i == active)
            render_draw_circle(x, y, r + 1.0f * L->u,
                               XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
        else
            render_draw_circle(x, y, r,
                               XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                               XMB_OUTLINE_VAR_B, 0.85f);
    }
}

static void
settings_draw_hub(struct playos_shell *s, float u)
{
    struct settings_hub_layout L;
    float scroll;
    int focused = s->settings_hub_cursor;
    const char *detail;

    settings_hub_layout_get(s, &L);
    if (L.u <= 0.0f)
        return;
    if (focused < 0 || focused >= SETTINGS_HUB_CARDS)
        focused = 0;

    scroll = settings_hub_scroll_ensure(focused, s->settings_hub_scroll,
                                        L.grid_h, L.card_h, L.gap,
                                        SETTINGS_HUB_CARDS);
    s->settings_hub_scroll = scroll;

    settings_draw_header(s, u, "Settings");
    /* Pad the scissor vertically by a small amount so the top/bottom card
     * borders and focus glow are not clipped; the 24u row gap and 21u
     * preview gap keep neighbouring rows out of the padded strip. */
    {
        float pad = 10.0f * u;
        float clip_y = L.grid_top - pad;
        float clip_h = L.grid_h + 2.0f * pad;

        if (clip_y < 0.0f) {
            clip_h += clip_y;
            clip_y = 0.0f;
        }
        render_begin_scissor(0, (int)clip_y,
                             (int)(float)s->output_width, (int)clip_h);
    }
    for (int i = 0; i < SETTINGS_HUB_CARDS; i++) {
        float col = (float)settings_hub_card_col(i);
        float row = (float)settings_hub_card_row(i);
        float cx = L.safe_x + col * (L.card_w + L.gap);
        float cy = L.grid_top + row * (L.card_h + L.gap) - scroll;

        settings_draw_hub_card(s, u, cx, cy, L.card_w, L.card_h, i,
                               i == focused && !s->topbar_focus);
    }
    render_end_scissor();
    settings_draw_hub_scroll_indicator(s, &L, scroll);

    if (L.preview_actual >= 40.0f * u) {
        float pad = 18.0f * u;
        float icon_sz = 18.0f * u;
        float btn_h = 28.0f * u;
        float btn_scale = xmb_font_scale(11.5f, u);
        float btn_px = (float)render_font_size(btn_scale);
        const char *btn = "Open Area";
        float btn_tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, btn,
                                              btn_scale);
        float btn_w = btn_tw + 24.0f * u;
        float btn_x = L.safe_x + L.content_w - pad - btn_w;
        float btn_y = L.preview_y + (L.preview_actual - btn_h) * 0.5f;
        float title_sc = xmb_font_scale(15.0f, u);
        float detail_sc = xmb_font_scale(12.0f, u);
        float title_p = (float)render_font_size(title_sc);
        float detail_p = (float)render_font_size(detail_sc);
        float ix = L.safe_x + pad + icon_sz * 0.5f;
        float iy = L.preview_y + L.preview_actual * 0.5f;
        float tx = L.safe_x + pad + icon_sz + 14.0f * u;
        float title_w = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                               k_area_titles[focused],
                                               title_sc);
        float dx = tx + title_w + 18.0f * u;

        detail = k_area_details[focused];
        render_draw_rect_rounded(L.safe_x, L.preview_y, L.content_w,
                                 L.preview_actual, 16.0f * u,
                                 XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                                 XMB_SURF_LOW_B, 0.78f);
        settings_draw_area_icon(s, focused, ix, iy, icon_sz,
                                XMB_PRIMARY_R, XMB_PRIMARY_G,
                                XMB_PRIMARY_B, 0.98f);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              k_area_titles[focused], tx,
                              L.preview_y + (L.preview_actual - title_p)
                                  * 0.5f,
                              title_sc, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
        if (dx < btn_x - 20.0f * u)
            render_draw_text_face_clipped(RENDER_FONT_BODY, detail, dx,
                                          L.preview_y + (L.preview_actual
                                              - detail_p) * 0.5f,
                                          detail_sc, btn_x - 16.0f * u - dx,
                                          XMB_ON_SURF_VAR_R,
                                          XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.95f);
        render_draw_rect_rounded(btn_x, btn_y, btn_w, btn_h,
                                 btn_h * 0.5f,
                                 XMB_PRIMARY_R, XMB_PRIMARY_G,
                                 XMB_PRIMARY_B, 0.95f);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, btn,
                              btn_x + 12.0f * u,
                              btn_y + (btn_h - btn_px) * 0.5f, btn_scale,
                              XMB_BG_DEEP_R, XMB_BG_DEEP_G,
                              XMB_BG_DEEP_B, 1.0f);
    }
}

static void
draw_info(struct playos_shell *s, const char *label, const char *value,
          float x, float *y, float scale)
{
    (void)s;
    float px = (float)render_font_size(scale);
    float w = (float)s->output_width;
    render_draw_text_face(RENDER_FONT_BODY, label, x, *y, scale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (value && value[0]) {
        float vw = render_text_width_face(RENDER_FONT_BODY, value, scale);
        render_draw_text_face(RENDER_FONT_BODY, value,
                              (float)w - x - vw, *y, scale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
    }
    *y += px * 1.55f;
}

static void
draw_display_row(struct playos_shell *s, const char *label, const char *value,
                 float x, float y, float scale, bool selected)
{
    struct settings_layout l;
    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);

    if (selected)
        xmb_draw_text_glow_face(RENDER_FONT_BODY, label, x, y, scale,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
    render_draw_text_face(RENDER_FONT_BODY, label, x, y, scale,
                          selected ? XMB_FOCUS_R : XMB_ON_SURF_VAR_R,
                          selected ? XMB_FOCUS_G : XMB_ON_SURF_VAR_G,
                          selected ? XMB_FOCUS_B : XMB_ON_SURF_VAR_B,
                          1.0f);
    if (value && value[0]) {
        float vw = render_text_width_face(RENDER_FONT_BODY, value, scale);
        render_draw_text_face(RENDER_FONT_BODY, value,
                              (float)s->output_width - x - 12.0f * l.u - vw,
                              y, scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
    }
}

static void
draw_display_tab(struct playos_shell *s)
{
    struct settings_layout l;
    int cursor = s->topbar_focus ? -1 : s->settings_display_cursor;
    char val[32];
    int p = s->display_brightness_valid ? s->display_brightness : -1;
    float bar_x, bar_y, bar_w, bar_h;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    snprintf(val, sizeof(val), "%d%%", p >= 0 ? p : 0);
    draw_display_row(s, "Brightness", p >= 0 ? val : "unavailable",
                     l.x, l.y, l.body, cursor == 0);

    bar_x = l.x;
    bar_y = l.y + l.body_px * 1.55f;
    bar_w = l.w;
    bar_h = 8.0f * l.u;
    render_draw_rect_rounded(bar_x, bar_y, bar_w, bar_h, bar_h * 0.5f,
                             XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                             XMB_OUTLINE_VAR_B, 0.55f);
    if (p >= 0) {
        float fill = bar_w * (float)p / 100.0f;
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_rect_rounded(bar_x, bar_y, fill > 0.0f ? fill : bar_h,
                                 bar_h, bar_h * 0.5f, ar, ag, ab, 1.0f);
    }

    float hdmi_y = bar_y + bar_h + l.body_px * 1.2f;
    draw_display_row(s, "HDMI Output",
                     strcmp(s->hdmi_mode, "external") == 0
                         ? "External Only" : "Mirror",
                     l.x, hdmi_y, l.body, cursor == 1);
    if (s->hw_cap_panel_overdrive) {
        draw_display_row(s, "Panel overdrive",
                         s->hw_panel_overdrive ? "On" : "Off",
                         l.x, hdmi_y + l.body_px * 1.55f, l.body,
                         cursor == 2);
    }
}

static void
draw_audio_tab(struct playos_shell *s)
{
    struct settings_layout l;
    float y;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    y = l.y;
    draw_info(s, "Output", "ALSA (miniaudio)", l.x, &y, l.body);
    draw_info(s, "Mixer", "Hardware volume keys", l.x, &y, l.body);
    render_draw_text_face(RENDER_FONT_BODY,
                          "In-game audio is controlled by the game;",
                          l.x, y + l.meta_px * 0.9f, l.meta,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
    render_draw_text_face(RENDER_FONT_BODY,
                          "the shell does not mix over a running title.",
                          l.x, y + l.meta_px * 2.4f, l.meta,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
}

static void
draw_power_tab(struct playos_shell *s)
{
    struct settings_layout l;
    float y;
    char batt[64], temp[96], prof[64];
    char cpu[16], gpu[16];
    const char *profile = "Balanced";

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    y = l.y;
    if (s->power_info.active_profile == PLAYOS_PERF_POWER_SAVE)
        profile = "Power Save";
    else if (s->power_info.active_profile == PLAYOS_PERF_PERFORMANCE)
        profile = "Performance";

    snprintf(batt, sizeof(batt), "%d%%", s->power_info.battery_percent);
    if (s->power_info.cpu_temp_c >= 0)
        snprintf(cpu, sizeof(cpu), "%dC", s->power_info.cpu_temp_c);
    else
        snprintf(cpu, sizeof(cpu), "--");
    if (s->power_info.gpu_temp_c >= 0)
        snprintf(gpu, sizeof(gpu), "%dC", s->power_info.gpu_temp_c);
    else
        snprintf(gpu, sizeof(gpu), "--");
    snprintf(temp, sizeof(temp), "CPU %s  GPU %s", cpu, gpu);
    snprintf(prof, sizeof(prof), "%s", profile);

    int cursor = s->topbar_focus ? -1 : s->settings_perf_cursor;
    int row = 0;
    if (cursor >= settings_perf_row_count(s->hw_cap_battery_limit,
                                          s->hw_cap_tdp))
        cursor = -1;

    draw_info(s, "Battery",
              s->power_info.battery_percent >= 0 ? batt : "--",
              l.x, &y, l.body);
    draw_info(s, "Temperatures", temp, l.x, &y, l.body);
    draw_display_row(s, "Performance profile", prof, l.x, y, l.body,
                     cursor == row);
    y += l.body_px * 1.55f;
    row++;
    if (s->hw_cap_battery_limit) {
        char limit[16];
        snprintf(limit, sizeof(limit), "%d%%", s->hw_battery_limit);
        draw_display_row(s, "Battery limit", limit, l.x, y, l.body,
                         cursor == row);
        y += l.body_px * 1.55f;
        row++;
    }
    if (s->hw_cap_tdp) {
        draw_display_row(s, "TDP preset",
                         settings_tdp_preset_label(s->hw_tdp_preset),
                         l.x, y, l.body, cursor == row);
        y += l.body_px * 1.55f;
        row++;
    }

    if (s->power_info.thermal_state >= PLAYOS_THERMAL_HOT)
        render_draw_text_face(RENDER_FONT_BODY,
                              "Thermal limit: performance may be refused",
                              l.x, y + l.meta_px * 1.5f, l.meta,
                              SHELL_COLOR_WARN_R, SHELL_COLOR_WARN_G,
                              SHELL_COLOR_WARN_B, 0.95f);
}

/* ── Sprint 99: Bluetooth rows, pairing view and helpers ───────────── */

#define PLAYOS_BT_DISCOVERY_SECONDS 25

static const char *
bt_reason_text(const char *reason)
{
    if (!reason || !reason[0])
        return "error";
    if (strcmp(reason, "passkey_unsupported") == 0)
        return "passkey/PIN not supported";
    if (strcmp(reason, "rfkill_blocked") == 0)
        return "Bluetooth is blocked";
    if (strcmp(reason, "not_ready") == 0)
        return "Bluetooth is not ready";
    if (strcmp(reason, "not_found") == 0)
        return "device not found";
    if (strcmp(reason, "busy") == 0)
        return "Bluetooth is busy";
    if (strcmp(reason, "auth_failed") == 0)
        return "authentication failed";
    if (strcmp(reason, "no_bridge") == 0)
        return "Bluetooth service offline";
    if (strcmp(reason, "unsupported") == 0)
        return "not supported";
    return reason;
}

static void
bt_label_fit(const char *name, const char *addr, char *out, size_t out_sz)
{
    const char *src = (name && name[0]) ? name : addr;
    size_t max = 34;

    if (!out || out_sz == 0)
        return;
    snprintf(out, out_sz, "%.*s", (int)max, src ? src : "");
}

static void
settings_bt_reset(struct playos_shell *s)
{
    s->settings_bt_cursor = 0;
    s->settings_bt_pair_open = 0;
    s->settings_bt_pair_cursor = 0;
    s->settings_bt_scroll = 0.0f;
    s->settings_bt_confirm_addr[0] = '\0';
    s->settings_bt_confirm_until = 0.0;
    s->settings_bt_next_poll = 0.0;
    s->settings_bt_status_valid = 0;
    memset(&s->settings_bt, 0, sizeof(s->settings_bt));
    s->settings_bt_pair_notified[0] = '\0';
    s->settings_bt_last_notified[0] = '\0';
}

static void
settings_bt_notify_pair(struct playos_shell *s, const struct bt_status *st)
{
    char key[160], msg[160];

    if (st->pairing || !st->pair_result[0])
        return;
    if (strcmp(st->pair_result, "paired") == 0) {
        snprintf(key, sizeof(key), "%s|paired", st->pair_address);
        if (strcmp(key, s->settings_bt_pair_notified) == 0)
            return;
        snprintf(s->settings_bt_pair_notified,
                 sizeof(s->settings_bt_pair_notified), "%s", key);
        shell_toast_push(s, "Device paired", 2.5);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else {
        snprintf(key, sizeof(key), "%s|%s|%s", st->pair_address,
                 st->pair_result, st->pair_reason);
        if (strcmp(key, s->settings_bt_pair_notified) == 0)
            return;
        snprintf(s->settings_bt_pair_notified,
                 sizeof(s->settings_bt_pair_notified), "%s", key);
        snprintf(msg, sizeof(msg), "Pairing failed (%s)",
                 bt_reason_text(st->pair_reason));
        shell_toast_push(s, msg, 3.0);
        shell_ui_tone_play(s, SHELL_TONE_ERROR);
    }
}

static void
settings_bt_notify_last(struct playos_shell *s, const struct bt_status *st)
{
    char key[160], msg[160];

    if (!st->last_result[0])
        return;
    snprintf(key, sizeof(key), "%s|%s|%s", st->last_address, st->last_result,
             st->last_reason);
    if (strcmp(key, s->settings_bt_last_notified) == 0)
        return;
    snprintf(s->settings_bt_last_notified, sizeof(s->settings_bt_last_notified),
             "%s", key);
    if (strcmp(st->last_result, "ok") == 0) {
        snprintf(msg, sizeof(msg), "Device connected");
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else {
        snprintf(msg, sizeof(msg), "Connection failed (%s)",
                 bt_reason_text(st->last_reason));
        shell_ui_tone_play(s, SHELL_TONE_ERROR);
    }
    shell_toast_push(s, msg, 2.8);
}

static void
settings_bt_poll(struct playos_shell *s)
{
#ifdef PLAYOS_TRUSTED_IPC
    static char buf[4096];
    struct bt_status st;

    if (playos_trusted_bt_status(-1, buf, sizeof(buf)) == 0 &&
        bt_model_parse_status(buf, &st) == 0) {
        s->settings_bt = st;
        s->settings_bt_status_valid = 1;
        settings_bt_notify_pair(s, &st);
        settings_bt_notify_last(s, &st);
    } else {
        s->settings_bt_status_valid = 0;
    }
#else
    s->settings_bt_status_valid = 0;
#endif
}

static void
settings_bt_scroll_to(struct playos_shell *s, int cursor, int nrows)
{
    struct settings_layout l;
    float row_h, vh, top, bottom, scroll, max;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    row_h = l.body_px * 1.55f;
    {
        float bottom_px = l.panel_y + l.panel_h - 16.0f * l.u;
        vh = bottom_px - l.y;
        if (vh < 1.0f)
            vh = 1.0f;
    }
    if (nrows <= 0) {
        s->settings_bt_scroll = 0.0f;
        return;
    }
    if (cursor < 0)
        cursor = 0;
    if (cursor >= nrows)
        cursor = nrows - 1;
    top = (float)cursor * row_h;
    bottom = top + row_h;
    scroll = s->settings_bt_scroll;
    if (top < scroll)
        scroll = top;
    if (bottom > scroll + vh)
        scroll = bottom - vh;
    if (scroll < 0.0f)
        scroll = 0.0f;
    max = (float)nrows * row_h - vh;
    if (max < 0.0f)
        max = 0.0f;
    if (scroll > max)
        scroll = max;
    s->settings_bt_scroll = scroll;
}

static void
settings_bt_toast_error(struct playos_shell *s, const char *what,
                        const char *reason)
{
    char msg[112];

    snprintf(msg, sizeof(msg), "%s failed (%s)", what,
             bt_reason_text(reason));
    shell_toast_push(s, msg, 3.0);
    shell_ui_tone_play(s, SHELL_TONE_ERROR);
}

static void
settings_bt_toggle_power(struct playos_shell *s, int target)
{
    char reason[32] = {0};
#ifdef PLAYOS_TRUSTED_IPC
    int rc = playos_trusted_bt_set_powered(-1, target, reason,
                                           sizeof(reason));
#else
    int rc = -1;
    snprintf(reason, sizeof(reason), "%s", "unsupported");
#endif
    if (rc == 0) {
        s->settings_bt.powered = target;
        s->settings_bt_next_poll = 0.0;
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        PLAYOS_LOG_I("shell", "bluetooth power -> %s",
                     target ? "on" : "off");
    } else {
        settings_bt_toast_error(s, "Bluetooth", reason);
    }
}

static void
settings_bt_open_pair(struct playos_shell *s)
{
    char reason[32] = {0};
#ifdef PLAYOS_TRUSTED_IPC
    int rc = playos_trusted_bt_start_discovery(-1,
                                               PLAYOS_BT_DISCOVERY_SECONDS,
                                               reason, sizeof(reason));
#else
    int rc = -1;
    snprintf(reason, sizeof(reason), "%s", "unsupported");
#endif
    if (rc == 0) {
        s->settings_bt_pair_open = 1;
        s->settings_bt_pair_cursor = 0;
        s->settings_bt_scroll = 0.0f;
        s->settings_bt_next_poll = 0.0;
        s->settings_bt_pair_notified[0] = '\0';
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else {
        settings_bt_toast_error(s, "Bluetooth search", reason);
    }
}

static void
settings_bt_close_pair(struct playos_shell *s)
{
    char reason[32] = {0};

#ifdef PLAYOS_TRUSTED_IPC
    (void)playos_trusted_bt_stop_discovery(-1, reason, sizeof(reason));
#endif
    s->settings_bt_pair_open = 0;
    s->settings_bt_pair_cursor = 0;
    s->settings_bt_scroll = 0.0f;
    s->settings_bt_next_poll = 0.0;
    shell_ui_tone_play(s, SHELL_TONE_BACK);
}

static void
settings_bt_pair_selected(struct playos_shell *s,
                          const struct bt_device_info *d)
{
    char reason[32] = {0};
    char msg[112];
#ifdef PLAYOS_TRUSTED_IPC
    int rc = playos_trusted_bt_pair(-1, d->address, reason, sizeof(reason));
#else
    int rc = -1;
    snprintf(reason, sizeof(reason), "%s", "unsupported");
#endif
    if (rc == 0) {
        snprintf(msg, sizeof(msg), "Pairing with %.20s...",
                 d->name[0] ? d->name : d->address);
        shell_toast_push(s, msg, 2.2);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->settings_bt_next_poll = 0.0;
    } else {
        settings_bt_toast_error(s, "Pairing", reason);
    }
}

static void
settings_bt_connect_toggle(struct playos_shell *s,
                           const struct bt_device_info *d)
{
    char reason[32] = {0};
#ifdef PLAYOS_TRUSTED_IPC
    int rc = d->connected
        ? playos_trusted_bt_disconnect(-1, d->address, reason, sizeof(reason))
        : playos_trusted_bt_connect(-1, d->address, reason, sizeof(reason));
#else
    int rc = -1;
    snprintf(reason, sizeof(reason), "%s", "unsupported");
#endif
    if (rc == 0) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->settings_bt_next_poll = 0.0;
    } else {
        settings_bt_toast_error(s, "Connection", reason);
    }
}

static void
settings_bt_forget(struct playos_shell *s, const struct bt_device_info *d)
{
    char reason[32] = {0};

    if (strcmp(s->settings_bt_confirm_addr, d->address) != 0 ||
        s->elapsed_time > s->settings_bt_confirm_until) {
        snprintf(s->settings_bt_confirm_addr,
                 sizeof(s->settings_bt_confirm_addr), "%s", d->address);
        s->settings_bt_confirm_until = s->elapsed_time + 3.0;
        shell_toast_push(s, "Press X again to forget device", 2.2);
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
        return;
    }
    s->settings_bt_confirm_addr[0] = '\0';
#ifdef PLAYOS_TRUSTED_IPC
    {
        int rc = playos_trusted_bt_forget(-1, d->address, reason,
                                          sizeof(reason));
        if (rc == 0) {
            shell_toast_push(s, "Device forgotten", 2.2);
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            s->settings_bt_next_poll = 0.0;
        } else {
            settings_bt_toast_error(s, "Forget", reason);
        }
    }
#else
    snprintf(reason, sizeof(reason), "%s", "unsupported");
    settings_bt_toast_error(s, "Forget", reason);
#endif
}

static int
settings_bt_update(struct playos_shell *s)
{
    struct bt_input_rows rows;
    int total, kind, pair_n;

    if (s->settings_bt_next_poll <= s->elapsed_time) {
        s->settings_bt_next_poll = s->elapsed_time + 1.0;
        settings_bt_poll(s);
    }

    if (s->settings_bt_pair_open) {
        int *cursor = &s->settings_bt_pair_cursor;

        pair_n = bt_model_pair_row_count(&s->settings_bt);
        if (pair_n <= 0) {
            *cursor = 0;
        } else {
            if (*cursor < 0)
                *cursor = 0;
            if (*cursor >= pair_n)
                *cursor = pair_n - 1;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (*cursor > 0)
                (*cursor)--;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            if (*cursor < pair_n - 1)
                (*cursor)++;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) &&
            pair_n > 0) {
            int di = bt_model_pair_row_device(&s->settings_bt, *cursor);

            if (di >= 0)
                settings_bt_pair_selected(s, &s->settings_bt.dev[di]);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            settings_bt_close_pair(s);
            return 1;
        }
        settings_bt_scroll_to(s, *cursor, pair_n);
        return 1;
    }

    bt_model_input_rows(&s->settings_bt, s->hw_cap_bluetooth, &rows);
    total = bt_model_input_row_count(&rows);
    if (total <= 0)
        s->settings_bt_cursor = 0;
    else if (s->settings_bt_cursor >= total)
        s->settings_bt_cursor = total - 1;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (total <= 0 || s->settings_bt_cursor == 0) {
            shell_topbar_focus_enter(s);
            return 1;
        }
        s->settings_bt_cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (s->settings_bt_cursor < total - 1) {
            s->settings_bt_cursor++;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    }
    settings_bt_scroll_to(s, s->settings_bt_cursor, total);

    if (total > 0) {
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);
        bool west = shell_input_button_pressed(s, PLAYOS_BUTTON_WEST);

        kind = bt_model_input_row_kind(&rows, s->settings_bt_cursor);
        if (kind == BT_ROW_TOGGLE && (left || right || south)) {
            int target = south ? !s->settings_bt.powered
                               : (right ? 1 : 0);
            if (target != s->settings_bt.powered)
                settings_bt_toggle_power(s, target);
        } else if (kind == BT_ROW_PAIR && (left || right || south)) {
            settings_bt_open_pair(s);
        } else if (kind == BT_ROW_DEVICE) {
            int di = bt_model_input_row_device(&rows,
                                               s->settings_bt_cursor);

            if (di >= 0) {
                const struct bt_device_info *d = &s->settings_bt.dev[di];

                if (west)
                    settings_bt_forget(s, d);
                else if (left || right || south)
                    settings_bt_connect_toggle(s, d);
            }
        }
    }
    return 0;
}

static void
draw_bluetooth_tab(struct playos_shell *s)
{
    struct settings_layout l;
    struct bt_input_rows rows;
    float y, u, row_h;
    char buf[128];

    l.u = (float)s->output_height / 720.0f;
    u = l.u;
    settings_layout_get(s, &l);
    row_h = l.body_px * 1.55f;
    bt_model_input_rows(&s->settings_bt, s->hw_cap_bluetooth, &rows);

    render_begin_scissor(0, (int)(l.panel_y + 8.0f * u),
                         (int)(float)s->output_width,
                         (int)(l.panel_h - 16.0f * u));
    y = l.y - s->settings_bt_scroll;

    if (s->settings_bt_pair_open) {
        int pair_n = bt_model_pair_row_count(&s->settings_bt);
        int cur = s->settings_bt_pair_cursor;

        if (s->settings_bt.pairing) {
            snprintf(buf, sizeof(buf), "Pairing %.17s...",
                     s->settings_bt.pair_address);
        } else if (s->settings_bt.discovering) {
            snprintf(buf, sizeof(buf), "Searching for devices...");
        } else {
            snprintf(buf, sizeof(buf), "Search finished");
        }
        render_draw_text_face(RENDER_FONT_BODY, buf, l.x, y, l.body,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              1.0f);
        y += row_h;
        if (pair_n <= 0) {
            render_draw_text_face(RENDER_FONT_BODY,
                                  "Put your device in pairing mode",
                                  l.x, y, l.meta,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
            y += row_h;
        }
        for (int r = 0; r < pair_n; r++) {
            int di = bt_model_pair_row_device(&s->settings_bt, r);
            const struct bt_device_info *d;
            const char *state;

            if (di < 0)
                continue;
            d = &s->settings_bt.dev[di];
            state = d->paired ? "Paired" : "Pair";
            bt_label_fit(d->name, d->address, buf, sizeof(buf));
            draw_toggle_row(s, buf, state, d->paired, y, r == cur);
            y += row_h;
        }
    } else if (rows.show) {
        int cur = s->settings_bt_cursor;
        const char *state = s->settings_bt.rfkill_blocked
            ? "Blocked" : (s->settings_bt.powered ? "On" : "Off");

        draw_toggle_row(s, "Bluetooth", state,
                        s->settings_bt.powered &&
                        !s->settings_bt.rfkill_blocked, y, cur == 0);
        y += row_h;
        if (rows.show_pair) {
            draw_toggle_row(s, "Pair device", "Search", 1, y, cur == 1);
            y += row_h;
        }
        for (int r = 0; r < rows.ndev; r++) {
            const struct bt_device_info *d = &s->settings_bt.dev[rows.dev_idx[r]];
            int row = 1 + rows.show_pair + r;
            const char *st = d->connected ? "Connected" : "Disconnected";

            if (strcmp(s->settings_bt_confirm_addr, d->address) == 0 &&
                s->elapsed_time <= s->settings_bt_confirm_until)
                st = "Press X again";
            bt_label_fit(d->name, d->address, buf, sizeof(buf));
            draw_toggle_row(s, buf, st, d->connected, y, cur == row);
            y += row_h;
        }
        y += 8.0f * u;
    } else {
        const char *msg = "Bluetooth is starting...";

        if (!s->hw_cap_bluetooth)
            msg = "Bluetooth is not available on this device";
        else if (s->settings_bt_status_valid &&
                 (!s->settings_bt.supported || !s->settings_bt.present))
            msg = "No Bluetooth adapter found";
        render_draw_text_face(RENDER_FONT_BODY, msg, l.x, y, l.body,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        y += row_h;
    }
    render_end_scissor();
}

/* S115: Controller & Input is the read-only live diagnostic again; Bluetooth
 * moved to its own Settings tab. */
static void
draw_input_tab(struct playos_shell *s)
{
    struct settings_layout l;
    float y;
    char buf[128];

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    y = l.y;
    snprintf(buf, sizeof(buf), "0x%08x", (unsigned)s->controller.buttons);
    draw_info(s, "Buttons", buf, l.x, &y, l.body);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_LEFT_X],
             s->controller.axes[PLAYOS_AXIS_LEFT_Y]);
    draw_info(s, "Left stick", buf, l.x, &y, l.body);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_RIGHT_X],
             s->controller.axes[PLAYOS_AXIS_RIGHT_Y]);
    draw_info(s, "Right stick", buf, l.x, &y, l.body);
    render_draw_text_face(RENDER_FONT_BODY,
                          "Live input diagnostic; animations keep full rate.",
                          l.x, y + l.meta_px * 0.9f, l.meta,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
    y += l.body_px * 0.9f + l.meta_px * 2.4f;
    render_draw_text_face(RENDER_FONT_BODY,
                          "Bluetooth devices are managed in Settings -> Bluetooth.",
                          l.x, y, l.meta,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
}

static void
draw_theme_card(struct playos_shell *s, float x, float y, float cw, float ch,
                const char *label, float br, float bg, float bb,
                float ar, float ag, float ab, int active)
{
    struct settings_layout l;
    float scale, px, lw, radius;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    scale = l.meta;
    px = l.meta_px;
    lw = render_text_width_face(RENDER_FONT_BODY, label, scale);
    radius = 14.0f * l.u;

    render_draw_rect_rounded(x, y, cw, ch, radius, br, bg, bb, 0.98f);
    render_draw_rect_rounded(x + 10.0f * l.u, y + 10.0f * l.u,
                             cw - 20.0f * l.u, 8.0f * l.u,
                             4.0f * l.u, ar, ag, ab,
                             active ? 1.0f : 0.45f);
    render_draw_rect_rounded_lines(x, y, cw, ch, radius,
                                   active ? 1.8f * l.u : 1.0f * l.u,
                                   active ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                   active ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                   active ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                   active ? 0.95f : 0.70f);
    render_draw_text_face(RENDER_FONT_BODY, label,
                          x + (cw - lw) * 0.5f, y + ch - px * 1.55f,
                          scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);
}

static void
draw_accent_swatch(struct playos_shell *s, float cx, float cy,
                   const char *label, float r, float g, float b,
                   int active)
{
    struct settings_layout l;
    float radius, lw;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    radius = 15.0f * l.u;
    lw = render_text_width_face(RENDER_FONT_BODY, label, l.small);

    render_draw_circle(cx, cy, radius, r, g, b, 1.0f);
    if (active)
        render_draw_circle_lines(cx, cy, radius + 4.0f * l.u,
                                 XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, label,
                          cx - lw * 0.5f,
                          cy + radius + 8.0f * l.u, l.small,
                          active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                          active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                          active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                          0.95f);
}

static void
draw_toggle_row(struct playos_shell *s, const char *label, const char *state,
                bool on, float y, int selected)
{
    struct settings_layout l;
    float sw, ar, ag, ab;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    sw = render_text_width_face(RENDER_FONT_BODY, state, l.body);
    shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
    if (selected)
        xmb_draw_text_glow_face(RENDER_FONT_BODY, label, l.x, y, l.body,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
    render_draw_text_face(RENDER_FONT_BODY, label, l.x, y, l.body,
                          selected ? XMB_FOCUS_R : XMB_ON_SURF_R,
                          selected ? XMB_FOCUS_G : XMB_ON_SURF_G,
                          selected ? XMB_FOCUS_B : XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, state,
                          (float)s->output_width - l.x - 12.0f * l.u - sw,
                          y, l.body,
                          on ? ar : XMB_ON_SURF_VAR_R,
                          on ? ag : XMB_ON_SURF_VAR_G,
                          on ? ab : XMB_ON_SURF_VAR_B, 1.0f);
}

static void
draw_check_row(struct playos_shell *s, const char *label, bool on, float y,
               int selected)
{
    struct settings_layout l;
    float box, bx, tx, sw, ar, ag, ab;
    const char *state = on ? "On" : "Off";

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    box = l.body_px * 0.78f;
    bx = l.x;
    tx = l.x + box + 12.0f * l.u;
    sw = render_text_width_face(RENDER_FONT_BODY, state, l.body);
    shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);

    if (selected)
        xmb_draw_text_glow_face(RENDER_FONT_BODY, label, tx, y, l.body,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
    render_draw_text_face(RENDER_FONT_BODY, label, tx, y, l.body,
                          selected ? XMB_FOCUS_R : XMB_ON_SURF_R,
                          selected ? XMB_FOCUS_G : XMB_ON_SURF_G,
                          selected ? XMB_FOCUS_B : XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, state,
                          (float)s->output_width - l.x - 12.0f * l.u - sw,
                          y, l.body,
                          on ? ar : XMB_ON_SURF_VAR_R,
                          on ? ag : XMB_ON_SURF_VAR_G,
                          on ? ab : XMB_ON_SURF_VAR_B, 1.0f);
    if (on) {
        render_draw_rect_rounded(bx, y + (l.body_px - box) * 0.5f,
                                 box, box, 4.0f * l.u, ar, ag, ab, 0.90f);
        render_draw_line(bx + box * 0.24f, y + l.body_px * 0.54f,
                         bx + box * 0.43f, y + l.body_px * 0.72f,
                         2.2f * l.u, XMB_BG_DEEP_R, XMB_BG_DEEP_G,
                         XMB_BG_DEEP_B, 1.0f);
        render_draw_line(bx + box * 0.43f, y + l.body_px * 0.72f,
                         bx + box * 0.78f, y + l.body_px * 0.32f,
                         2.2f * l.u, XMB_BG_DEEP_R, XMB_BG_DEEP_G,
                         XMB_BG_DEEP_B, 1.0f);
    } else {
        render_draw_rect_rounded_lines(bx, y + (l.body_px - box) * 0.5f,
                                       box, box, 4.0f * l.u, 1.4f * l.u,
                                       selected ? XMB_FOCUS_R : XMB_OUTLINE_R,
                                       selected ? XMB_FOCUS_G : XMB_OUTLINE_G,
                                       selected ? XMB_FOCUS_B : XMB_OUTLINE_B,
                                       selected ? 0.95f : 0.75f);
    }
}

static void
draw_dropdown_row(struct playos_shell *s, const char *label,
                  const char *value, float y, int selected, int open)
{
    struct settings_layout l;
    float sw, ar, ag, ab, chev_x, chev_y;

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    sw = render_text_width_face(RENDER_FONT_BODY, value, l.body);
    shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
    if (selected)
        xmb_draw_text_glow_face(RENDER_FONT_BODY, label, l.x, y, l.body,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
    render_draw_text_face(RENDER_FONT_BODY, label, l.x, y, l.body,
                          selected ? XMB_FOCUS_R : XMB_ON_SURF_R,
                          selected ? XMB_FOCUS_G : XMB_ON_SURF_G,
                          selected ? XMB_FOCUS_B : XMB_ON_SURF_B, 1.0f);
    chev_x = (float)s->output_width - l.x - 12.0f * l.u;
    chev_y = y + l.body_px * 0.50f;
    render_draw_text_face(RENDER_FONT_BODY, value,
                          chev_x - 16.0f * l.u - sw, y, l.body,
                          open || selected ? ar : XMB_ON_SURF_VAR_R,
                          open || selected ? ag : XMB_ON_SURF_VAR_G,
                          open || selected ? ab : XMB_ON_SURF_VAR_B, 1.0f);
    render_draw_line(chev_x - 9.0f * l.u, chev_y - 2.0f * l.u,
                     chev_x - 5.0f * l.u, chev_y + 2.5f * l.u,
                     1.8f * l.u, open || selected ? ar : XMB_ON_SURF_VAR_R,
                     open || selected ? ag : XMB_ON_SURF_VAR_G,
                     open || selected ? ab : XMB_ON_SURF_VAR_B, 0.95f);
    render_draw_line(chev_x - 5.0f * l.u, chev_y + 2.5f * l.u,
                     chev_x - 1.0f * l.u, chev_y - 2.0f * l.u,
                     1.8f * l.u, open || selected ? ar : XMB_ON_SURF_VAR_R,
                     open || selected ? ag : XMB_ON_SURF_VAR_G,
                     open || selected ? ab : XMB_ON_SURF_VAR_B, 0.95f);
}

static void
draw_appearance_tab(struct playos_shell *s)
{
    struct settings_layout l;
    float cw, ch, gap, accent_y, toggle_y, step;
    int cursor = s->topbar_focus ? -1 : s->settings_appearance_cursor;
    int palette_count = shell_palette_count();
    int accent_count = shell_accent_count();

    l.u = (float)s->output_height / 720.0f;
    settings_layout_get(s, &l);
    cw = l.w * 0.17f;
    ch = 84.0f * l.u;
    gap = l.w * 0.025f;
    accent_y = l.y + 28.0f * l.u + ch + 20.0f * l.u;
    toggle_y = accent_y + 74.0f * l.u;

    if (cursor == 0) {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_circle(l.x + 5.0f * l.u, l.y + l.meta_px * 0.5f,
                           3.0f * l.u, ar, ag, ab, 1.0f);
        xmb_draw_text_glow_face(RENDER_FONT_BODY, "Palette",
                                l.x + 15.0f * l.u, l.y, l.meta,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
        render_draw_text_face(RENDER_FONT_BODY, "Palette",
                              l.x + 15.0f * l.u, l.y, l.meta,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_text_face(RENDER_FONT_BODY, "Palette", l.x, l.y,
                              l.meta, XMB_ON_SURF_VAR_R,
                              XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    }
    for (int i = 0; i < palette_count; i++) {
        const struct shell_palette_desc *d = shell_palette_at(i);
        if (!d)
            continue;
        draw_theme_card(s, l.x + (float)i * (cw + gap),
                        l.y + 30.0f * l.u, cw, ch, d->label,
                        d->colors.bg_r, d->colors.bg_g, d->colors.bg_b,
                        d->colors.accent_r, d->colors.accent_g,
                        d->colors.accent_b,
                        strcmp(shell_theme_id(), d->id) == 0);
    }

    if (cursor == 1) {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_circle(l.x + 5.0f * l.u,
                           accent_y + l.meta_px * 0.5f, 3.0f * l.u,
                           ar, ag, ab, 1.0f);
        xmb_draw_text_glow_face(RENDER_FONT_BODY, "Accent",
                                l.x + 15.0f * l.u, accent_y, l.meta,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.24f);
        render_draw_text_face(RENDER_FONT_BODY, "Accent",
                              l.x + 15.0f * l.u, accent_y, l.meta,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_text_face(RENDER_FONT_BODY, "Accent", l.x, accent_y,
                              l.meta, XMB_ON_SURF_VAR_R,
                              XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    }
    for (int i = 0; i < accent_count; i++) {
        const struct shell_accent_desc *a = shell_accent_at(i);
        float r, g, b;
        if (!a)
            continue;
        if (a->is_auto)
            shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &r, &g, &b);
        else {
            r = a->r;
            g = a->g;
            b = a->b;
        }
        draw_accent_swatch(s, l.x + 20.0f * l.u +
                           (float)i * (l.w * 0.14f),
                           accent_y + 40.0f * l.u,
                           a->label, r, g, b,
                           strcmp(shell_accent_id(), a->id) == 0);
    }

    {
        bool bar_on = s->status_bar_mode != SHELL_STATUS_BAR_OFF;
        step = l.body_px * 1.08f;

        draw_toggle_row(s, "Status bar", bar_on ? "On" : "Off",
                        bar_on, toggle_y, cursor == 2);
        draw_check_row(s, "Time", s->status_time,
                       toggle_y + step * 1.0f, cursor == 3);
        draw_check_row(s, "Wi-Fi", s->status_wifi,
                       toggle_y + step * 2.0f, cursor == 4);
        draw_check_row(s, "Battery", s->status_battery,
                       toggle_y + step * 3.0f, cursor == 5);
        draw_check_row(s, "Profile", s->status_profile,
                       toggle_y + step * 4.0f, cursor == 6);
        draw_check_row(s, "Hz", s->status_hz,
                       toggle_y + step * 5.0f, cursor == 7);
        draw_toggle_row(s, "Reduce motion", s->reduce_motion ? "On" : "Off",
                        s->reduce_motion, toggle_y + step * 6.0f,
                        cursor == 8);
        draw_toggle_row(s, "UI sounds", s->ui_sounds ? "On" : "Off",
                        s->ui_sounds, toggle_y + step * 7.0f,
                        cursor == 9);
        draw_toggle_row(s, "Waves & stars", s->waves_stars ? "On" : "Off",
                        s->waves_stars, toggle_y + step * 8.0f,
                        cursor == 10);
        {
            const char *ts_label = s->text_scale >= 120 ? "Large"
                                 : (s->text_scale >= 110 ? "Standard"
                                                         : "Compact");

            draw_toggle_row(s, "Text size", ts_label, true,
                            toggle_y + step * 9.0f, cursor == 11);
        }
        {
            const struct shell_font_desc *fd =
                shell_font_at(shell_font_index());
            draw_dropdown_row(s, "Font", fd ? fd->label : "PlayOS Default",
                              toggle_y + step * 10.0f, cursor == 12,
                              s->settings_font_open);
        }
        {
            const char *pack_label =
                icon_registry_pack() == SHELL_ICON_PACK_LUCIDE
                ? "Lucide" : "PlayOS";
            draw_toggle_row(s, "Icon pack", pack_label, true,
                            toggle_y + step * 11.0f, cursor == 13);
        }
    }

    /* Font dropdown overlay (opens upward from the Font row). */
    if (s->settings_font_open) {
        int count = shell_font_count();
        float item_h = 40.0f * l.u;
        float pw = 240.0f * l.u;
        float px = l.x + l.w - pw;
        float py = toggle_y + step * 10.0f - item_h * (float)count
                   - 4.0f * l.u;
        if (py < l.panel_y + 8.0f * l.u)
            py = l.panel_y + 8.0f * l.u;
        ui_glass_panel(px, py, pw, item_h * (float)count, 12.0f * l.u,
                       true, 1.0f);
        for (int i = 0; i < count; i++) {
            const struct shell_font_desc *fd = shell_font_at(i);
            float iy = py + (float)i * item_h;
            int hi = (i == s->settings_font_cursor);
            int cur = (strcmp(fd->id, shell_font_id()) == 0);
            float scale = l.body;
            float ipx = (float)render_font_size(scale);
            if (hi)
                render_draw_rect_rounded(px + 6.0f * l.u,
                                         iy + 4.0f * l.u,
                                         pw - 12.0f * l.u,
                                         item_h - 8.0f * l.u,
                                         8.0f * l.u,
                                         XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                         XMB_SURF_HIGH_B, 0.60f);
            if (hi)
                render_draw_rect_rounded_lines(px + 6.0f * l.u,
                                               iy + 4.0f * l.u,
                                               pw - 12.0f * l.u,
                                               item_h - 8.0f * l.u,
                                               8.0f * l.u, 1.5f * l.u,
                                               XMB_FOCUS_R, XMB_FOCUS_G,
                                               XMB_FOCUS_B, 0.70f);
            {
                int avail = render_font_family_available(fd->id);
                render_draw_text_face(RENDER_FONT_BODY, fd->label,
                                      px + 18.0f * l.u,
                                      iy + (item_h - ipx) * 0.5f, scale,
                                      hi ? XMB_FOCUS_R : XMB_ON_SURF_R,
                                      hi ? XMB_FOCUS_G : XMB_ON_SURF_G,
                                      hi ? XMB_FOCUS_B : XMB_ON_SURF_B,
                                      avail ? (hi ? 1.0f : 0.92f) : 0.40f);
            }
            if (cur) {
                float cx = px + pw - 24.0f * l.u;
                float cy = iy + item_h * 0.5f;
                render_draw_circle(cx, cy, 3.0f * l.u,
                                   XMB_PRIMARY_R, XMB_PRIMARY_G,
                                   XMB_PRIMARY_B, 1.0f);
            }
        }
    }
}

bool
screen_settings_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_settings_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u = h / 720.0f;
    struct xmb_hint_item hints[5];
    int n = 0;

    if (w <= 0.0f || h <= 0.0f)
        return;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    if (!s->settings_hub_open) {
        settings_draw_hub(s, u);
        hints[n++] = (struct xmb_hint_item){ "D-PAD", "Select", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "A", "Open", 0, 1 };
        hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 0 };
        xmb_draw_hint_row(s, u, hints, n);
        if (s->power_confirm || s->update_restart_confirm)
            screen_system_draw_modal(s);
        return;
    }

    settings_draw_header(s, u,
                         k_area_titles[settings_hub_from_tab(s->settings_tab)]);
    settings_draw_area_panel(s);

    switch (s->settings_tab) {
    case TAB_DISPLAY:    draw_display_tab(s); break;
    case TAB_AUDIO:      draw_audio_tab(s); break;
    case TAB_POWER:      draw_power_tab(s); break;
    case TAB_INPUT:      draw_input_tab(s); break;
    case TAB_BLUETOOTH:  draw_bluetooth_tab(s); break;
    case TAB_APPEARANCE: draw_appearance_tab(s); break;
    default: break;
    }

    hints[n++] = (struct xmb_hint_item){ "L1/R1", "Area", 1, 0 };
    switch (s->settings_tab) {
    case TAB_DISPLAY:
        hints[n++] = (struct xmb_hint_item){ "D-PAD", "Select", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "L/R", "Adjust", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 1 };
        break;
    case TAB_POWER:
        hints[n++] = (struct xmb_hint_item){ "L/R", "Change", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 1 };
        break;
    case TAB_APPEARANCE:
        hints[n++] = (struct xmb_hint_item){ "D-PAD", "Select", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "L/R", "Change", 1, 0 };
        hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 1 };
        break;
    case TAB_BLUETOOTH:
        if (s->settings_bt_pair_open) {
            hints[n++] = (struct xmb_hint_item){ "D-PAD", "Select", 1, 0 };
            hints[n++] = (struct xmb_hint_item){ "A", "Pair", 0, 1 };
            hints[n++] = (struct xmb_hint_item){ "B", "Cancel", 0, 0 };
        } else {
            hints[n++] = (struct xmb_hint_item){ "D-PAD", "Select", 1, 0 };
            hints[n++] = (struct xmb_hint_item){ "A", "Change", 0, 1 };
            hints[n++] = (struct xmb_hint_item){ "X", "Forget", 0, 0 };
            hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 0 };
        }
        break;
    default:
        hints[n++] = (struct xmb_hint_item){ "B", "Back", 0, 1 };
        break;
    }
    xmb_draw_hint_row(s, u, hints, n);

    if (s->power_confirm || s->update_restart_confirm)
        screen_system_draw_modal(s);
}

/**
 * screen_settings.c — Settings panel for the Media Bar (Sprint 29)
 *
 * Five tabs: Display, Audio, Power, Input, Appearance. The tab strip is gone:
 * the Media Bar Settings column selects the tab before entering this panel.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "settings.h"

#include "playos/playos_audio.h"
#include "playos/playos_display.h"
#include "playos/playos_power.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>
#include <ctype.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAB_DISPLAY    SHELL_TAB_DISPLAY
#define TAB_AUDIO      SHELL_TAB_AUDIO
#define TAB_POWER      SHELL_TAB_POWER
#define TAB_INPUT      SHELL_TAB_INPUT
#define TAB_APPEARANCE SHELL_TAB_APPEARANCE
#define TAB_COUNT      SHELL_TAB_COUNT

static const char *tab_names[TAB_COUNT] = {
    "Display", "Audio", "Power", "Input", "Appearance"
};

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

    DIR *dir = opendir("/data/updates");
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
                 "/data/updates/%s", name);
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
    const char *mnt = "/run/playos-payload-check";

    /* Mount under /run, never /mnt: on an installed system / is a read-only
     * squashfs and mkdir("/mnt/...") fails there with EROFS. */
    if (mkdir(mnt, 0755) != 0 && errno != EEXIST)
        return false;

    if (mount(dev, mnt, "ext2", MS_RDONLY, NULL) != 0 &&
        mount(dev, mnt, "ext4", MS_RDONLY, NULL) != 0)
        return false;

    char squashfs[160], efi[160];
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
            snprintf(dev, sizeof(dev), "/dev/%s", de->d_name);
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
    return s->settings_tab == TAB_INPUT;
}

void
screen_settings_enter(struct playos_shell *s)
{
    int pending = s->settings_pending_tab;

    s->settings_pending_tab = -1;
    if (pending < 0 || pending >= TAB_COUNT)
        pending = TAB_DISPLAY;
    s->settings_tab = pending;
    if (s->settings_tab == TAB_APPEARANCE)
        s->settings_appearance_cursor = 0;
    if (s->settings_tab == TAB_DISPLAY)
        s->settings_display_cursor = 0;
    s->settings_content_scroll = 0.0f;
    s->settings_tab_scroll = 0.0f;
    shell_refresh_boot_slot(s);
}

void
screen_settings_update(struct playos_shell *s)
{
    if (s->power_confirm || s->update_restart_confirm) {
        screen_system_update_modal(s);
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
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && *cursor > 0)
            (*cursor)--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) && *cursor < 1)
            (*cursor)++;

        if (*cursor == 0) {
            if (left)
                settings_adjust_brightness(s, -5);
            if (right)
                settings_adjust_brightness(s, 5);
        } else if (left || right || south) {
            bool external = strcmp(s->hdmi_mode, "external") == 0;
            external = !external;
            snprintf(s->hdmi_mode, sizeof(s->hdmi_mode), "%s",
                     external ? "external" : "mirror");
            (void)settings_write_hdmi_mode(s->hdmi_mode);
            settings_mark_dirty(s);
        }
    } else if (s->settings_tab == TAB_POWER) {
        if (!s->power_info_valid &&
            playos_power_get_info(&s->power_info) == 0)
            s->power_info_valid = true;

        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (left || right || south) {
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
        }
    } else if (s->settings_tab == TAB_APPEARANCE) {
        static const char *const palettes[5] = {
            "blue", "dark", "high-contrast", "oled", "midnight"
        };
        static const char *const accents[5] = {
            "auto", "blue", "teal", "amber", "violet"
        };
        int *cursor = &s->settings_appearance_cursor;
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && *cursor > 0)
            (*cursor)--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) && *cursor < 4)
            (*cursor)++;

        if (*cursor == 0 && (left || right || south)) {
            int idx = 0;
            for (int i = 0; i < 5; i++)
                if (strcmp(media_bar_theme_id(), palettes[i]) == 0)
                    idx = i;
            idx = (idx + (left ? 4 : 1)) % 5;
            media_bar_theme_apply(palettes[idx]);
            settings_mark_dirty(s);
        } else if (*cursor == 1 && (left || right || south)) {
            int idx = 0;
            for (int i = 0; i < 5; i++)
                if (strcmp(media_bar_accent_id(), accents[i]) == 0)
                    idx = i;
            idx = (idx + (left ? 4 : 1)) % 5;
            media_bar_accent_apply(accents[idx]);
            settings_mark_dirty(s);
        } else if (*cursor == 2 && (left || right || south)) {
            int mode = s->status_bar_mode;
            if (left)
                mode = (mode + SHELL_STATUS_BAR_COUNT - 1)
                       % SHELL_STATUS_BAR_COUNT;
            else
                mode = (mode + 1) % SHELL_STATUS_BAR_COUNT;
            s->status_bar_mode = mode;
            shell_status_bar_setting_save(s);
        } else if (*cursor >= 3 && (left || right || south)) {
            bool *flag = (*cursor == 3) ? &s->reduce_motion
                                        : &s->ui_sounds;
            *flag = south ? !*flag : right;

            if (*cursor == 3) {
                shell_reduce_motion_setting_save(s);
            } else {
                shell_ui_sounds_setting_save(s);
                shell_ui_sounds_set_enabled(s, s->ui_sounds);
            }
        }

    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        s->current_screen = SCREEN_HOME;
        screen_home_enter(s);
    }
}

static void
draw_heading(struct playos_shell *s, const char *sub)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    char line[128];
    float ar, ag, ab;
    media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &ar, &ag, &ab);
    snprintf(line, sizeof(line), "Settings - %s", sub);
    render_draw_text_bold(line, (float)w * 0.10f, (float)h * 0.12f,
                          base * 0.85f, t->text_r, t->text_g, t->text_b,
                          1.0f);
    render_draw_rect((float)w * 0.10f, (float)h * 0.16f,
                     (float)w * 0.80f, base * 0.12f,
                     ar, ag, ab, 0.7f);
}

static void
draw_info(struct playos_shell *s, const char *label, const char *value,
          float x, float *y, float scale)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    render_draw_text(label, x, *y, scale, t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (value && value[0]) {
        float vw = render_text_width(value, scale);
        render_draw_text(value, (float)w - x - vw, *y, scale,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    }
    *y += scale * 11.0f;
}

static void
draw_display_row(struct playos_shell *s, const char *label, const char *value,
                 float x, float y, float scale, bool selected)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;

    if (selected)
        render_draw_text(">", x - scale * 12.0f, y, scale,
                         t->accent_r, t->accent_g, t->accent_b, 1.0f);

    render_draw_text(label, x, y, scale,
                     selected ? t->accent_r : t->dim_r,
                     selected ? t->accent_g : t->dim_g,
                     selected ? t->accent_b : t->dim_b, 1.0f);

    if (value && value[0]) {
        float vw = render_text_width(value, scale);
        render_draw_text(value, (float)w - x - vw, y, scale,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    }
}

static void
draw_display_tab(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;
    float scale = base * 0.58f;
    int cursor = s->settings_display_cursor;
    char val[32];
    int p = s->display_brightness_valid ? s->display_brightness : -1;

    snprintf(val, sizeof(val), "%d%%", p >= 0 ? p : 0);
    draw_display_row(s, "Brightness", p >= 0 ? val : "unavailable",
                     x, y, scale, cursor == 0);

    float bar_x = x;
    float bar_y = y + scale * 11.0f + base * 0.8f;
    float bar_w = (float)w * 0.62f;
    float bar_h = base * 1.2f;
    render_draw_rect(bar_x, bar_y, bar_w, bar_h,
                     t->dim_r * 0.4f, t->dim_g * 0.4f, t->dim_b * 0.4f, 0.9f);
    if (p >= 0)
        render_draw_rect(bar_x, bar_y, bar_w * (float)p / 100.0f, bar_h,
                         t->accent_r, t->accent_g, t->accent_b, 1.0f);

    const char *mode = strcmp(s->hdmi_mode, "external") == 0
        ? "External Only" : "Mirror";
    draw_display_row(s, "HDMI Output", mode, x,
                     bar_y + bar_h + base * 2.4f, scale, cursor == 1);

    render_draw_text("Up/Down: Select   Left/Right: Adjust   B: Back",
                     x, (float)h * 0.86f, base * 0.48f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_audio_tab(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;

    draw_info(s, "Output", "ALSA (miniaudio)", x, &y, base * 0.58f);
    draw_info(s, "Mixer", "Hardware volume keys", x, &y, base * 0.58f);
    render_draw_text("In-game audio is controlled by the game;",
                     x, y + base * 3.0f, base * 0.46f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("the shell does not mix over a running title.",
                     x, y + base * 7.0f, base * 0.46f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("B: Back", x, (float)h * 0.86f, base * 0.48f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_power_tab(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;
    char batt[64], temp[96], prof[64];
    char cpu[16], gpu[16];
    const char *profile = "Balanced";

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

    draw_info(s, "Battery", s->power_info.battery_percent >= 0 ? batt : "--",
              x, &y, base * 0.58f);
    draw_info(s, "Temperatures", temp, x, &y, base * 0.58f);
    draw_display_row(s, "Performance", prof, x, y, base * 0.58f, true);
    y += base * 0.58f * 7.0f;

    render_draw_text("Left/Right or A: change performance",
                     x, y, base * 0.46f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (s->power_info.thermal_state >= PLAYOS_THERMAL_HOT)
        render_draw_text("Thermal limit: performance may be refused",
                         x, y + base * 3.2f, base * 0.46f,
                         t->accent_r, t->accent_g, t->accent_b, 0.9f);
    render_draw_text("B: Back", x, (float)h * 0.86f, base * 0.48f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_input_tab(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;
    char buf[128];

    snprintf(buf, sizeof(buf), "0x%08x", (unsigned)s->controller.buttons);
    draw_info(s, "Buttons", buf, x, &y, base * 0.54f);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_LEFT_X],
             s->controller.axes[PLAYOS_AXIS_LEFT_Y]);
    draw_info(s, "Left stick", buf, x, &y, base * 0.54f);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_RIGHT_X],
             s->controller.axes[PLAYOS_AXIS_RIGHT_Y]);
    draw_info(s, "Right stick", buf, x, &y, base * 0.54f);
    render_draw_text("Live input diagnostic; animations keep full rate.",
                     x, y + base * 3.0f, base * 0.46f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("B: Back", x, (float)h * 0.86f, base * 0.48f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_theme_card(struct playos_shell *s, float x, float y, float cw, float ch,
                const char *label, float br, float bg, float bb,
                float ar, float ag, float ab, int active)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float lw = render_text_width(label, base * 0.42f);

    render_draw_rect(x, y, cw, ch, br, bg, bb, 0.98f);
    render_draw_rect(x, y, cw, base * 0.35f, ar, ag, ab,
                     active ? 1.0f : 0.35f);
    render_draw_text(label, x + (cw - lw) * 0.5f,
                     y + ch - base * 2.4f, base * 0.42f,
                     t->text_r, t->text_g, t->text_b, 1.0f);

    if (active) {
        render_draw_rect(x - base * 0.35f, y - base * 0.35f,
                         cw + base * 0.7f, ch + base * 0.7f,
                         1.0f, 1.0f, 1.0f, 0.10f);
        render_draw_rect(x - base * 0.35f, y - base * 0.35f,
                         cw + base * 0.7f, base * 0.16f,
                         1.0f, 1.0f, 1.0f, 0.85f);
    }
}

static void
draw_accent_swatch(struct playos_shell *s, float cx, float cy,
                   const char *label, float r, float g, float b,
                   int active)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float radius = base * 1.15f;
    float lw = render_text_width(label, base * 0.36f);

    render_draw_circle(cx, cy, radius, r, g, b, 1.0f);
    if (active)
        render_draw_circle_lines(cx, cy, radius + base * 0.22f,
                                 1.0f, 1.0f, 1.0f, 0.95f);
    render_draw_text(label, cx - lw * 0.5f, cy + radius + base * 0.55f,
                     base * 0.36f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_toggle_row(struct playos_shell *s, const char *label, const char *state,
                bool on, float y, int selected)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float edge = (float)w * 0.10f;
    float row_w = (float)w * 0.80f;
    float sw = render_text_width(state, base * 0.54f);

    if (selected) {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - base * 0.6f, y - base * 0.7f,
                         row_w + base, base * 5.0f, ar, ag, ab, 0.14f);
        render_draw_rect(edge - base * 0.6f, y - base * 0.7f,
                         base * 0.18f, base * 5.0f, ar, ag, ab, 1.0f);
    }

    render_draw_text(label, edge, y, base * 0.54f,
                     t->text_r, t->text_g, t->text_b, 1.0f);
    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &ar, &ag, &ab);
        render_draw_text(state, edge + row_w - sw, y, base * 0.54f,
                         on ? ar : t->dim_r,
                         on ? ag : t->dim_g,
                         on ? ab : t->dim_b, 1.0f);
    }
}

static void
draw_appearance_tab(struct playos_shell *s)
{
    static const struct {
        const char *id, *label;
        float br, bg, bb, ar, ag, ab;
    } palettes[5] = {
        { "blue",          "Blue",     0.03f, 0.05f, 0.10f, 0.30f, 0.60f, 1.00f },
        { "dark",          "Dark",     0.025f,0.025f,0.035f,0.91f, 0.70f, 0.35f },
        { "high-contrast", "Contrast", 0.00f, 0.00f, 0.00f, 1.00f, 0.85f, 0.20f },
        { "oled",          "OLED",     0.00f, 0.00f, 0.00f, 0.30f, 0.60f, 1.00f },
        { "midnight",      "Midnight", 0.02f, 0.04f, 0.31f, 0.35f, 0.75f, 0.95f },
    };
    static const struct {
        const char *id, *label;
        float r, g, b;
    } accents[5] = {
        { "auto",   "Auto",   0, 0, 0 },
        { "blue",   "Blue",   0.24f, 0.62f, 0.95f },
        { "teal",   "Teal",   0.20f, 0.75f, 0.65f },
        { "amber",  "Amber",  0.95f, 0.68f, 0.25f },
        { "violet", "Violet", 0.65f, 0.45f, 0.95f },
    };
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float edge = (float)w * 0.10f;
    float cw = (float)w * 0.15f;
    float ch = (float)h * 0.14f;
    int cursor = s->settings_appearance_cursor;

    /* Palette row */
    render_draw_text("Palette", edge, (float)h * 0.245f, base * 0.50f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (cursor == 0) {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - base * 0.6f, (float)h * 0.235f,
                         base * 0.18f, base * 1.1f, ar, ag, ab, 1.0f);
    }

    for (int i = 0; i < 5; i++) {
        float x = (float)w * 0.10f + (float)i * (float)w * 0.16f;
        draw_theme_card(s, x, (float)h * 0.29f, cw, ch,
                        palettes[i].label, palettes[i].br, palettes[i].bg,
                        palettes[i].bb, palettes[i].ar, palettes[i].ag,
                        palettes[i].ab,
                        strcmp(media_bar_theme_id(), palettes[i].id) == 0);
    }

    /* Accent row */
    render_draw_text("Accent", edge, (float)h * 0.455f, base * 0.50f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (cursor == 1) {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - base * 0.6f, (float)h * 0.445f,
                         base * 0.18f, base * 1.1f, ar, ag, ab, 1.0f);
    }

    for (int i = 0; i < 5; i++) {
        float cx = (float)w * 0.13f + (float)i * (float)w * 0.15f;
        float cy = (float)h * 0.505f;
        float r = accents[i].r, g = accents[i].g, b = accents[i].b;
        if (strcmp(accents[i].id, "auto") == 0)
            media_bar_accent_rgb(MEDIA_BAR_SETTINGS, &r, &g, &b);
        draw_accent_swatch(s, cx, cy, accents[i].label, r, g, b,
                           strcmp(media_bar_accent_id(), accents[i].id) == 0);
    }

    draw_toggle_row(s, "Status bar",
                    shell_status_bar_mode_label(s->status_bar_mode),
                    s->status_bar_mode != SHELL_STATUS_BAR_OFF,
                    (float)h * 0.60f, cursor == 2);
    draw_toggle_row(s, "Reduce motion", s->reduce_motion ? "On" : "Off",
                    s->reduce_motion, (float)h * 0.66f, cursor == 3);
    draw_toggle_row(s, "UI sounds", s->ui_sounds ? "On" : "Off",
                    s->ui_sounds, (float)h * 0.72f, cursor == 4);

    render_draw_text("D-Pad Up/Down: select   Left/Right or A: change",
                     (float)w * 0.12f, (float)h * 0.80f, base * 0.48f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("B: Back", (float)w * 0.12f, (float)h * 0.87f,
                     base * 0.48f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

void
screen_settings_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    if (s->output_width <= 0 || s->output_height <= 0)
        return;
    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);
    draw_heading(s, tab_names[s->settings_tab]);

    switch (s->settings_tab) {
    case TAB_DISPLAY:    draw_display_tab(s); break;
    case TAB_AUDIO:      draw_audio_tab(s); break;
    case TAB_POWER:      draw_power_tab(s); break;
    case TAB_INPUT:      draw_input_tab(s); break;
    case TAB_APPEARANCE: draw_appearance_tab(s); break;
    default: break;
    }

    if (s->power_confirm || s->update_restart_confirm)
        screen_system_draw_modal(s);
}

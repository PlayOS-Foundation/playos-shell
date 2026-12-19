/**
 * screen_settings.c — Settings panel (Sprint 29)
 *
 * Five tabs: Display, Audio, Power, Input, Appearance. The tab strip is gone:
 * Home's Settings pill opens this panel with the pending tab selected.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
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
    return s->settings_tab == TAB_INPUT;
}

static void
settings_select_tab(struct playos_shell *s, int tab)
{
    if (tab < 0 || tab >= TAB_COUNT || tab == s->settings_tab)
        return;
    s->settings_tab = tab;
    s->settings_content_scroll = 0.0f;
    s->settings_tab_scroll = 0.0f;
    if (tab == TAB_APPEARANCE)
        s->settings_appearance_cursor = 0;
    if (tab == TAB_DISPLAY)
        s->settings_display_cursor = 0;
    shell_ui_tone_play(s, SHELL_TONE_MOVE);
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
        int *cursor = &s->settings_appearance_cursor;
        bool left = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT);
        bool right = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT);
        bool south = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && *cursor > 0)
            (*cursor)--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) && *cursor < 4)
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
        shell_switch_screen(s, SCREEN_HOME);
    }
}

static void
draw_heading(struct playos_shell *s, const char *sub)
{
    (void)sub;
    ui_header_draw(s, "Settings", tab_names[s->settings_tab]);
}

static void
draw_info(struct playos_shell *s, const char *label, const char *value,
          float x, float *y, float scale)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    float px = (float)render_font_size(scale);

    render_draw_text(label, x, *y, scale, t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (value && value[0]) {
        float vw = render_text_width(value, scale);
        render_draw_text(value, (float)w - x - vw, *y, scale,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    }
    *y += px * 1.55f;
}

static void
draw_display_row(struct playos_shell *s, const char *label, const char *value,
                 float x, float y, float scale, bool selected)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    float px = (float)render_font_size(scale);

    if (selected)
        render_draw_text(">", x - px * 1.0f, y, scale,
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
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float body = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float body_px = (float)render_font_size(body);
    float meta_px = (float)render_font_size(meta);
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;
    int cursor = s->settings_display_cursor;
    char val[32];
    int p = s->display_brightness_valid ? s->display_brightness : -1;

    snprintf(val, sizeof(val), "%d%%", p >= 0 ? p : 0);
    draw_display_row(s, "Brightness", p >= 0 ? val : "unavailable",
                     x, y, body, cursor == 0);

    float bar_x = x;
    float bar_y = y + body_px * 1.55f;
    float bar_w = (float)w * 0.62f;
    float bar_h = meta_px * 0.55f;
    if (bar_h < 6.0f)
        bar_h = 6.0f;
    render_draw_rect(bar_x, bar_y, bar_w, bar_h,
                     t->dim_r * 0.4f, t->dim_g * 0.4f, t->dim_b * 0.4f, 0.9f);
    if (p >= 0)
        render_draw_rect(bar_x, bar_y, bar_w * (float)p / 100.0f, bar_h,
                         t->accent_r, t->accent_g, t->accent_b, 1.0f);

    const char *mode = strcmp(s->hdmi_mode, "external") == 0
        ? "External Only" : "Mirror";
    draw_display_row(s, "HDMI Output", mode, x,
                     bar_y + bar_h + body_px * 1.4f, body, cursor == 1);
}

static void
draw_audio_tab(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float body = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float meta_px = (float)render_font_size(meta);
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;

    draw_info(s, "Output", "ALSA (miniaudio)", x, &y, body);
    draw_info(s, "Mixer", "Hardware volume keys", x, &y, body);
    render_draw_text("In-game audio is controlled by the game;",
                     x, y + meta_px * 0.9f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("the shell does not mix over a running title.",
                     x, y + meta_px * 2.4f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_power_tab(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float body = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float body_px = (float)render_font_size(body);
    float meta_px = (float)render_font_size(meta);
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
              x, &y, body);
    draw_info(s, "Temperatures", temp, x, &y, body);
    draw_display_row(s, "Performance", prof, x, y, body, true);
    y += body_px * 1.55f;

    render_draw_text("Left/Right or A: change performance",
                     x, y, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (s->power_info.thermal_state >= PLAYOS_THERMAL_HOT)
        render_draw_text("Thermal limit: performance may be refused",
                         x, y + meta_px * 1.5f, meta,
                         t->accent_r, t->accent_g, t->accent_b, 0.9f);
}

static void
draw_input_tab(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float body = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float meta_px = (float)render_font_size(meta);
    float x = (float)w * 0.12f;
    float y = (float)h * 0.28f;
    char buf[128];

    snprintf(buf, sizeof(buf), "0x%08x", (unsigned)s->controller.buttons);
    draw_info(s, "Buttons", buf, x, &y, body);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_LEFT_X],
             s->controller.axes[PLAYOS_AXIS_LEFT_Y]);
    draw_info(s, "Left stick", buf, x, &y, body);
    snprintf(buf, sizeof(buf), "%+.2f  %+.2f",
             s->controller.axes[PLAYOS_AXIS_RIGHT_X],
             s->controller.axes[PLAYOS_AXIS_RIGHT_Y]);
    draw_info(s, "Right stick", buf, x, &y, body);
    render_draw_text("Live input diagnostic; animations keep full rate.",
                     x, y + meta_px * 0.9f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_theme_card(struct playos_shell *s, float x, float y, float cw, float ch,
                const char *label, float br, float bg, float bb,
                float ar, float ag, float ab, int active)
{
    const struct shell_theme *t = shell_theme_get();
    float scale = ui_font_scale((float)s->output_height, UI_FONT_META_FRAC);
    float px = (float)render_font_size(scale);
    float lw = render_text_width(label, scale);
    float pad = px * 0.25f;

    render_draw_rect(x, y, cw, ch, br, bg, bb, 0.98f);
    render_draw_rect(x, y, cw, px * 0.30f, ar, ag, ab,
                     active ? 1.0f : 0.35f);
    render_draw_text(label, x + (cw - lw) * 0.5f,
                     y + ch - px * 1.5f, scale,
                     t->text_r, t->text_g, t->text_b, 1.0f);

    if (active) {
        render_draw_rect(x - pad, y - pad, cw + pad * 2.0f, ch + pad * 2.0f,
                         t->focus_r, t->focus_g, t->focus_b, 0.10f);
        render_draw_rect(x - pad, y - pad, cw + pad * 2.0f, px * 0.12f,
                         t->focus_r, t->focus_g, t->focus_b, 0.85f);
    }
}

static void
draw_accent_swatch(struct playos_shell *s, float cx, float cy,
                   const char *label, float r, float g, float b,
                   int active)
{
    const struct shell_theme *t = shell_theme_get();
    float scale = ui_font_scale((float)s->output_height, UI_FONT_META_FRAC);
    float px = (float)render_font_size(scale);
    float radius = px * 0.50f;
    float lw = render_text_width(label, scale);

    render_draw_circle(cx, cy, radius, r, g, b, 1.0f);
    if (active)
        render_draw_circle_lines(cx, cy, radius + px * 0.12f,
                                 t->focus_r, t->focus_g, t->focus_b, 0.95f);
    render_draw_text(label, cx - lw * 0.5f, cy + radius + px * 0.35f,
                     scale, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
draw_toggle_row(struct playos_shell *s, const char *label, const char *state,
                bool on, float y, int selected)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    float scale = ui_font_scale((float)s->output_height, UI_FONT_BODY_FRAC);
    float px = (float)render_font_size(scale);
    float edge = (float)w * 0.10f;
    float row_w = (float)w * 0.80f;
    float sw = render_text_width(state, scale);

    if (selected) {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - px * 0.5f, y - px * 0.25f,
                         row_w + px, px * 1.5f, ar, ag, ab, 0.14f);
        render_draw_rect(edge - px * 0.5f, y - px * 0.25f,
                         px * 0.12f, px * 1.5f, ar, ag, ab, 1.0f);
    }

    render_draw_text(label, edge, y, scale,
                     t->text_r, t->text_g, t->text_b, 1.0f);
    {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_text(state, edge + row_w - sw, y, scale,
                         on ? ar : t->dim_r,
                         on ? ag : t->dim_g,
                         on ? ab : t->dim_b, 1.0f);
    }
}

static void
draw_appearance_tab(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float px = (float)render_font_size(meta);
    float edge = (float)w * 0.10f;
    float cw = (float)w * 0.15f;
    float ch = (float)h * 0.14f;
    int cursor = s->settings_appearance_cursor;
    int palette_count = shell_palette_count();
    int accent_count = shell_accent_count();

    /* Palette row */
    render_draw_text("Palette", edge, (float)h * 0.245f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (cursor == 0) {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - px * 0.5f, (float)h * 0.235f,
                         px * 0.12f, px * 0.9f, ar, ag, ab, 1.0f);
    }

    for (int i = 0; i < palette_count; i++) {
        const struct shell_palette_desc *d = shell_palette_at(i);
        float x = (float)w * 0.10f + (float)i * (float)w * 0.16f;
        if (!d)
            continue;
        draw_theme_card(s, x, (float)h * 0.29f, cw, ch,
                        d->label,
                        d->colors.bg_r, d->colors.bg_g, d->colors.bg_b,
                        d->colors.accent_r, d->colors.accent_g,
                        d->colors.accent_b,
                        strcmp(shell_theme_id(), d->id) == 0);
    }

    /* Accent row */
    render_draw_text("Accent", edge, (float)h * 0.455f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    if (cursor == 1) {
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SETTINGS, &ar, &ag, &ab);
        render_draw_rect(edge - px * 0.5f, (float)h * 0.445f,
                         px * 0.12f, px * 0.9f, ar, ag, ab, 1.0f);
    }

    for (int i = 0; i < accent_count; i++) {
        const struct shell_accent_desc *a = shell_accent_at(i);
        float cx = (float)w * 0.13f + (float)i * (float)w * 0.15f;
        float cy = (float)h * 0.505f;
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
        draw_accent_swatch(s, cx, cy, a->label, r, g, b,
                           strcmp(shell_accent_id(), a->id) == 0);
    }

    draw_toggle_row(s, "Status bar",
                    shell_status_bar_mode_label(s->status_bar_mode),
                    s->status_bar_mode != SHELL_STATUS_BAR_OFF,
                    (float)h * 0.60f, cursor == 2);
    draw_toggle_row(s, "Reduce motion", s->reduce_motion ? "On" : "Off",
                    s->reduce_motion, (float)h * 0.66f, cursor == 3);
    draw_toggle_row(s, "UI sounds", s->ui_sounds ? "On" : "Off",
                    s->ui_sounds, (float)h * 0.72f, cursor == 4);
}

void
screen_settings_draw(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    struct ui_hint hints[5];
    int n = 0;

    if (s->output_width <= 0 || s->output_height <= 0)
        return;
    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);
    draw_heading(s, tab_names[s->settings_tab]);

    ui_glass_panel(w * 0.07f, h * 0.21f, w * 0.86f, h * 0.69f,
                   h * UI_CARD_RADIUS_FRAC, false, 0.72f);

    switch (s->settings_tab) {
    case TAB_DISPLAY:    draw_display_tab(s); break;
    case TAB_AUDIO:      draw_audio_tab(s); break;
    case TAB_POWER:      draw_power_tab(s); break;
    case TAB_INPUT:      draw_input_tab(s); break;
    case TAB_APPEARANCE: draw_appearance_tab(s); break;
    default: break;
    }

    hints[n++] = (struct ui_hint){ "L1/R1", "Tab" };
    switch (s->settings_tab) {
    case TAB_DISPLAY:
        hints[n++] = (struct ui_hint){ "D-PAD", "Select" };
        hints[n++] = (struct ui_hint){ "L/R", "Adjust" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case TAB_POWER:
        hints[n++] = (struct ui_hint){ "L/R", "Change" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case TAB_APPEARANCE:
        hints[n++] = (struct ui_hint){ "D-PAD", "Select" };
        hints[n++] = (struct ui_hint){ "L/R", "Change" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    default:
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    }
    ui_hint_bar_draw(s, hints, n);

    if (s->power_confirm || s->update_restart_confirm)
        screen_system_draw_modal(s);
}

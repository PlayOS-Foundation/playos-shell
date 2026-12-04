/**
 * screen_settings.c — Settings screen for PlayOS Shell
 *
 * Tabbed settings: Display, Audio, Power, System, Network, Input.
 * Displays system info from the Platform API.
 *
 * The tab strip is horizontally scrollable (the active tab is always kept
 * in view) and the content region is vertically scrollable so tabs can grow
 * extra info/input lines without overflowing the screen.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "playos/playos_audio.h"
#include "playos/playos_display.h"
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

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

/* ── Tab definitions ───────────────────────────────────────────────────── */

#define TAB_DISPLAY SHELL_TAB_DISPLAY
#define TAB_AUDIO   SHELL_TAB_AUDIO
#define TAB_POWER   SHELL_TAB_POWER
#define TAB_SYSTEM  SHELL_TAB_SYSTEM
#define TAB_NETWORK SHELL_TAB_NETWORK
#define TAB_INPUT   SHELL_TAB_INPUT
#define TAB_COUNT   SHELL_TAB_COUNT

static const char *tab_names[TAB_COUNT] = {
    "Display",
    "Audio",
    "Power",
    "System",
    "Network",
    "Input",
};

static float
clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ── Content-region metrics (shared by update + draw) ─────────────────── */

static float
settings_header_scale(const struct playos_shell *s)
{
    return (float)s->output_height / 240.0f * s->dpi_scale;
}

static float
settings_label_scale(const struct playos_shell *s)
{
    return settings_header_scale(s) * 0.5f;
}

/* Vertical advance of a single info line (label/value pair). */
static float
settings_line_step(const struct playos_shell *s)
{
    return settings_label_scale(s) * 16.0f;
}

/* Vertical advance of a selectable action row (e.g. Power Off / Restart). */
static float
settings_row_step(const struct playos_shell *s)
{
    return settings_label_scale(s) * 8.0f;
}

static float
settings_content_top(const struct playos_shell *s)
{
    /* Small gap below the tab bar (tab bar bottom sits at 18.0 +
     * 0.6*7.0 = 22.2 header scales), so 24.0 leaves a tight, even
     * separation instead of the previous oversized gap. */
    return settings_header_scale(s) * 24.0f;
}

static float
settings_content_bottom(const struct playos_shell *s)
{
    /* Leave room for the navigation hint near the bottom edge. */
    return (float)s->output_height - settings_header_scale(s) * 22.0f;
}

static float
settings_viewport_height(const struct playos_shell *s)
{
    float h = settings_content_bottom(s) - settings_content_top(s);
    return h > 0.0f ? h : 0.0f;
}

/* Total pixel height of a tab's content, used to clamp vertical scroll. */
static float
settings_content_height(const struct playos_shell *s, int tab)
{
    float info_h = settings_line_step(s);
    float row_h  = settings_row_step(s);

    switch (tab) {
    case TAB_DISPLAY:
        /* Resolution / DPI / GPU + the interactive brightness row. */
        return 4.0f * info_h;
    case TAB_AUDIO:
    case TAB_POWER:
        return 3.0f * info_h;
    case TAB_SYSTEM: {
        /* 5 info lines + gap + screenshot toggle row + 2 power rows +
         * gap + 3 software-update rows (+ install row when present,
         * + progress row while applying). */
        float h = 5.0f * info_h + 8.0f * row_h;
        if (s->install_payload_present)
            h += 2.0f * row_h;   /* gap + Install PlayOS row */
        if (s->update_in_progress)
            h += 3.0f * row_h;   /* gap + gauge line + step line */
        return h;
    }
    case TAB_NETWORK:
        return 4.0f * info_h;
    case TAB_INPUT:
        /* Title + raw evdev row + pill rows + volume row + two trigger rows
         * + enlarged side-by-side stick row + mask row. */
        return 16.0f * info_h;
    default:
        return 0.0f;
    }
}

/* Clamp the content scroll offset to [0, max] for the active tab. */
static void
settings_clamp_content_scroll(struct playos_shell *s)
{
    float max_scroll = settings_content_height(s, s->settings_tab)
                     - settings_viewport_height(s);
    if (max_scroll < 0.0f)
        max_scroll = 0.0f;
    s->settings_content_scroll =
        clampf(s->settings_content_scroll, 0.0f, max_scroll);
}

/* S13.7: keep the System-tab cursor row visible while navigating. The install
 * row is the last item; without this it sits below the viewport forever. */
static void
settings_system_scroll_to_cursor(struct playos_shell *s)
{
    /* Row offsets in row-height units for System-tab cursors:
     * 0=Screenshot, 1/2=Power, 3/4/5=Updates, 6=Install. */
    static const float row_units[7] = {
        48.0f, 56.0f, 64.0f, 72.0f, 80.0f, 88.0f, 96.0f
    };
    if (s->settings_power_cursor < 0 ||
        s->settings_power_cursor >=
            (int)(sizeof(row_units) / sizeof(row_units[0])))
        return;

    float label_scale = settings_label_scale(s);
    float view_h = settings_viewport_height(s);
    float cursor_y = row_units[s->settings_power_cursor] * label_scale;
    float target = cursor_y - view_h * 0.25f;
    s->settings_content_scroll = target < 0.0f ? 0.0f : target;
    settings_clamp_content_scroll(s);
}

/* Adjust display brightness by delta percent, writing through the platform-api
 * backlight helper. Returns the new cached value, or -1 when unsupported. */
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
    s->settings_tab = (pending >= 0 && pending < TAB_COUNT)
                          ? pending : TAB_DISPLAY;
    s->settings_tab_scroll = 0.0f;
    s->settings_content_scroll = 0.0f;
    s->settings_power_cursor = 0;
    s->power_confirm = false;
    s->update_restart_confirm = false;

    /* Kick off the Wi-Fi scan as Settings opens, so the Network tab already
     * has a list by the time the user pages to it. */
    screen_network_enter(s);
    s->install_payload_present = settings_install_payload_present(s);
    if (s->install_payload_present)
        shell_set_toast(s, "Install PlayOS available (System tab, scroll down)");
    shell_refresh_boot_slot(s);
}

/* ── Update ────────────────────────────────────────────────────────────── */

void
screen_settings_update(struct playos_shell *s)
{
    /* ── Restart-to-apply confirmation modal ───────────────────────────── */
    if (s->update_restart_confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
#ifdef PLAYOS_TRUSTED_IPC
            PLAYOS_LOG_I("shell", "settings: restart to apply confirmed");
            playos_trusted_reboot(-1);
#else
            PLAYOS_LOG_W("shell", "settings: restart to apply requested "
                         "(trusted IPC not available)");
            s->update_restart_confirm = false;
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->update_restart_confirm = false;
        }
        return;
    }

    /* ── Power confirmation modal ─────────────────────────────────────── */
    if (s->power_confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            /* A: confirm the selected power action. */
#ifdef PLAYOS_TRUSTED_IPC
            if (s->settings_power_cursor == 2) {
                PLAYOS_LOG_I("shell", "settings: reboot confirmed");
                playos_trusted_reboot(-1);
            } else {
                PLAYOS_LOG_I("shell", "settings: power-off confirmed");
                /* Orderly power-off never returns; this blocks until the
                 * kernel powers the machine down. */
                playos_trusted_shutdown(-1);
            }
#else
            PLAYOS_LOG_W("shell", "settings: power action requested "
                         "(trusted IPC not available)");
            s->power_confirm = false;
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            /* B: cancel. */
            s->power_confirm = false;
        }
        return;
    }

    int prev_tab = s->settings_tab;

    /* Shoulder L1/R1: switch tab (wraps around the strip). */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        if (s->settings_tab > 0)
            s->settings_tab--;
        else
            s->settings_tab = TAB_COUNT - 1;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        if (s->settings_tab < TAB_COUNT - 1)
            s->settings_tab++;
        else
            s->settings_tab = 0;
    }

    /* Reset vertical scroll whenever the tab changes. */
    if (s->settings_tab != prev_tab)
        s->settings_content_scroll = 0.0f;

    /* Wi-Fi tab: the panel takes the d-pad and the face buttons, but only
     * swallows them while its passphrase keyboard is up — otherwise B keeps
     * meaning "back" and L1/R1 keep switching tabs. */
    if (s->settings_tab == TAB_NETWORK) {
        screen_network_update(s);
        if (screen_network_keyboard_open())
            return;
    }

    /* D-pad U/D: vertical navigation / scrolling. */
    if (s->settings_tab == TAB_SYSTEM) {
        /* System tab: 0 = Screenshot toggle, 1 = Power Off, 2 = Restart,
         * 3 = Check for Update, 4 = Apply Update, 5 = Restart to Apply,
         * 6 = Install PlayOS (only when a payload is present). */
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (s->settings_power_cursor > 0) {
                s->settings_power_cursor--;
                settings_system_scroll_to_cursor(s);
            }
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            int system_max = s->install_payload_present ? 6 : 5;
            if (s->settings_power_cursor < system_max) {
                s->settings_power_cursor++;
                settings_system_scroll_to_cursor(s);
            }
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            switch (s->settings_power_cursor) {
            case 0:
                s->screenshot_enabled = !s->screenshot_enabled;
                shell_screenshot_setting_save(s);
                PLAYOS_LOG_I("shell", "settings: screenshot capture %s",
                             s->screenshot_enabled ? "enabled" : "disabled");
                break;
            case 1:
            case 2:
                s->power_confirm = true;
                return;
            case 3: {
                /* Check: scan /data/updates for exactly one *.playosb. */
                if (settings_scan_update_bundle(s)) {
                    const char *base = strrchr(s->update_bundle_path, '/');
                    base = base ? base + 1 : s->update_bundle_path;
                    char msg[256];
                    snprintf(msg, sizeof(msg), "Update found: %.220s", base);
                    shell_set_toast(s, msg);
                } else {
                    shell_set_toast(s, "No update found (place .playosb "
                                        "in /data/updates)");
                }
                break;
            }
            case 4:
                if (!s->update_bundle_found) {
                    shell_set_toast(s, "No bundle selected");
                    break;
                }
                s->update_in_progress = true;
                s->update_ready = false;
                s->update_percent = 0;
                snprintf(s->update_step, sizeof(s->update_step),
                         "Applying update...");
                shell_set_toast(s, "Applying update...");
#ifdef PLAYOS_TRUSTED_IPC
                if (playos_trusted_apply_update(s->update_bundle_path) != 0) {
                    s->update_in_progress = false;
                    shell_set_toast(s, "Update failed");
                }
#else
                PLAYOS_LOG_W("shell", "settings: apply update requested "
                             "(trusted IPC not available)");
                s->update_in_progress = false;
                shell_set_toast(s, "Update failed");
#endif
                break;
            case 5:
                if (s->update_ready) {
                    s->update_restart_confirm = true;
                    return;
                }
                shell_set_toast(s, "No update ready to apply");
                break;
            case 6:
                if (s->install_payload_present) {
                    /* S14-T10: open the app-style installer front-end (disk
                     * picker + hold-to-confirm) instead of a bare modal. */
                    s->current_screen = SCREEN_INSTALLER;
                    screen_installer_enter(s);
                    return;
                }
                shell_set_toast(s, "No install payload found");
                break;
            }
        }
    } else if (s->settings_tab == TAB_DISPLAY) {
        /* Display tab: refresh the cached brightness (platform-api applies
         * a 1-second cache internally) and let d-pad up/down adjust it. */
        int p = -1;
        if (playos_display_get_brightness(&p) == 0) {
            s->display_brightness = p;
            s->display_brightness_valid = true;
        } else {
            s->display_brightness = -1;
            s->display_brightness_valid = false;
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
            settings_adjust_brightness(s, 5);
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
            settings_adjust_brightness(s, -5);
    } else if (s->settings_tab != TAB_NETWORK) {
        /* Read-only tabs: scroll the info block so it can grow later.
         *
         * The Network tab is deliberately excluded: its panel keeps its own
         * selection cursor and scroll window, so moving the whole content block
         * on the same d-pad press scrolled the list out from under the cursor
         * (it looked like the list would not scroll at all). */
        float step = settings_line_step(s);
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
            s->settings_content_scroll -= step;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
            s->settings_content_scroll += step;
        settings_clamp_content_scroll(s);
    }

    /* B: back to home */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        s->current_screen = SCREEN_HOME;
        screen_home_enter(s);
        return;
    }
}

/* ── Draw helpers ──────────────────────────────────────────────────────── */

static void
draw_tab_bar(struct playos_shell *s, float y, float scale)
{
    int w = s->output_width;
    float tab_padding = scale * 4.0f;

    /* Total width of all tabs. */
    float total_w = 0.0f;
    float tab_widths[TAB_COUNT];
    for (int i = 0; i < TAB_COUNT; i++) {
        tab_widths[i] = render_text_width(tab_names[i], scale) + tab_padding * 2.0f;
        total_w += tab_widths[i];
    }

    /* The strip spans the same column as the content below it and splits it
     * into equal segments, so it reads as a toolbar rather than a floating
     * pill inset from everything else. */
    float strip_x = (float)w * 0.15f;
    float view_w  = (float)w - strip_x * 2.0f;
    if (view_w < scale * 40.0f) {          /* tiny output: fall back */
        strip_x = scale * 6.0f;
        view_w  = (float)w - strip_x * 2.0f;
    }

    float draw_x;
    bool clipped = false;

    if (total_w <= view_w) {
        /* Everything fits: equal segments across the column, no scroll. */
        s->settings_tab_scroll = 0.0f;
        float seg_w = view_w / (float)TAB_COUNT;
        for (int i = 0; i < TAB_COUNT; i++)
            tab_widths[i] = seg_w;
        draw_x = strip_x;

        /* Track behind the segments, so unselected tabs read as one control. */
        render_draw_rect(strip_x, y - scale * 0.5f, view_w, scale * 7.0f,
                         0.10f, 0.16f, 0.30f, 0.55f);
    } else {
        /* Overflow: keep the active tab centered, clamped to the ends. */
        float active_x = 0.0f;
        for (int i = 0; i < s->settings_tab; i++)
            active_x += tab_widths[i];

        float target = active_x
                     - (view_w - tab_widths[s->settings_tab]) * 0.5f;
        target = clampf(target, 0.0f, total_w - view_w);

        /* Ease toward the target for a smooth cross-bar feel. */
        s->settings_tab_scroll += (target - s->settings_tab_scroll) * 0.25f;

        draw_x = strip_x - s->settings_tab_scroll;
        clipped = true;

        render_draw_rect(strip_x, y - scale * 0.5f, view_w, scale * 7.0f,
                         0.10f, 0.16f, 0.30f, 0.55f);
    }

    if (clipped)
        render_begin_scissor((int)strip_x, (int)(y - scale * 1.0f),
                             (int)view_w, (int)(scale * 10.0f));

    for (int i = 0; i < TAB_COUNT; i++) {
        int is_active = (i == s->settings_tab);

        /* Skip tabs fully outside the clipped viewport. */
        if (draw_x + tab_widths[i] < strip_x - 1.0f ||
            draw_x > strip_x + view_w + 1.0f) {
            draw_x += tab_widths[i];
            continue;
        }

        /* Tab background */
        if (is_active) {
            render_draw_rect(draw_x, y - scale * 0.5f,
                             tab_widths[i], scale * 7.0f,
                             0.84f, 0.42f, 0.0f, 0.9f);
        } else {
            render_draw_rect(draw_x, y - scale * 0.5f,
                             tab_widths[i], scale * 7.0f,
                             0.12f, 0.20f, 0.35f, 0.6f);
        }

        /* Tab label — centered in the segment (pad/2 for natural widths),
         * vertically centered inside the 7*scale-tall background. */
        float label_w = render_text_width(tab_names[i], scale);
        float label_x = draw_x + (tab_widths[i] - label_w) * 0.5f;
        float label_y = y - scale * 0.5f;
        render_draw_text(tab_names[i], label_x, label_y, scale,
                         is_active ? 1.0f : 0.7f,
                         is_active ? 1.0f : 0.7f,
                         is_active ? 1.0f : 0.7f,
                         1.0f);

        draw_x += tab_widths[i];
    }

    if (clipped)
        render_end_scissor();
}

static void
draw_info_line(struct playos_shell *s, const char *label, const char *value,
               float x, float *y, float label_scale, float value_scale)
{
    int w = s->output_width;

    /* Label (left-aligned) */
    render_draw_text(label, x, *y, label_scale, 0.6f, 0.6f, 0.7f, 1.0f);
    (void) render_text_width(label, label_scale);

    /* Value (right side) */
    if (value && value[0]) {
        float value_w = render_text_width(value, value_scale);
        render_draw_text(value, (float)w - x - value_w, *y,
                         value_scale, 0.9f, 0.9f, 0.9f, 1.0f);
    }

    /* One rhythm with the action rows below (they advance by 8*scale);
     * 16*scale made the info block twice as airy as everything else. */
    *y += label_scale * 10.0f;
}

/* ── Input test widget ────────────────────────────────────────────────── */

static float
input_pill_width(const char *label, float scale)
{
    return render_text_width(label, scale) + scale * 6.0f;
}

static void
draw_input_pill(float x, float y, const char *label, bool held, float scale)
{
    const float w = input_pill_width(label, scale);
    const float h = scale * 7.0f;
    const float pad = scale * 3.0f;

    if (held) {
        render_draw_rect(x, y - scale * 0.5f, w, h,
                         0.84f, 0.42f, 0.0f, 0.9f);
        render_draw_text(label, x + pad, y - scale * 0.5f, scale,
                         1.0f, 1.0f, 1.0f, 1.0f);
    } else {
        render_draw_rect(x, y - scale * 0.5f, w, h,
                         0.12f, 0.20f, 0.35f, 0.6f);
        render_draw_text(label, x + pad, y - scale * 0.5f, scale,
                         0.6f, 0.6f, 0.7f, 1.0f);
    }
}

/* Analog trigger gauge: a pedal-style horizontal bar with a fill that
 * grows from left to right as the trigger is squeezed. */
static void
draw_trigger_gauge(float x, float y, float w, float h, float value)
{
    render_draw_rect(x, y, w, h, 0.12f, 0.20f, 0.35f, 0.6f);

    float fill_w = w * clampf(value, 0.0f, 1.0f);
    if (fill_w > 0.0f) {
        render_draw_rect(x, y, fill_w, h, 0.84f, 0.42f, 0.0f, 0.9f);
    }
}

/* Brightness row: label on the left, horizontal gauge in the middle, and an
 * NN% value on the right — the same left/gauge/right layout as the trigger
 * widgets in the Input tab. */
static void
draw_brightness_row(struct playos_shell *s, const char *label, int percent,
                    float x, float *y, float label_scale, float value_scale)
{
    int w = s->output_width;
    char buf[32];

    render_draw_text(label, x, *y, label_scale, 0.6f, 0.6f, 0.7f, 1.0f);

    float label_w = render_text_width(label, label_scale);
    float gauge_x = x + label_w + label_scale * 2.0f;
    float value_x = (float)w - x;
    float gauge_w = value_x - gauge_x - label_scale * 14.0f;
    if (gauge_w < label_scale * 10.0f)
        gauge_w = label_scale * 10.0f;

    draw_trigger_gauge(gauge_x, *y, gauge_w, label_scale * 5.0f,
                       (float)percent / 100.0f);

    snprintf(buf, sizeof(buf), "%d%%", percent);
    float value_w = render_text_width(buf, value_scale);
    render_draw_text(buf, value_x - value_w, *y, value_scale,
                     0.9f, 0.9f, 0.9f, 1.0f);

    *y += label_scale * 16.0f;
}

/* On/off toggle switch: a rounded track with a knob that slides left/right.
 * Used for the screenshot-capture setting so the state reads at a glance
 * without needing a separate "ON"/"OFF" text label. */
static void
draw_toggle_switch(float cx, float cy, float scale, bool on)
{
    float track_w = scale * 12.0f;
    float track_h = scale * 6.0f;
    float knob_r  = track_h * 0.5f;
    float track_x = cx - track_w * 0.5f;
    float track_y = cy - track_h * 0.5f;

    render_draw_rect(track_x, track_y, track_w, track_h,
                     on ? 0.84f : 0.25f,
                     on ? 0.42f : 0.30f,
                     on ? 0.00f : 0.40f,
                     0.95f);

    float knob_x = on ? (track_x + track_w - knob_r) : (track_x + knob_r);
    render_draw_circle(knob_x, cy, knob_r * 0.85f,
                       on ? 1.0f : 0.7f,
                       on ? 1.0f : 0.7f,
                       on ? 1.0f : 0.7f,
                       1.0f);
}

/* Selectable System-tab row: "Screenshot on COMMAND" label plus the toggle.
 * Pressing A on this row flips screenshot_enabled rather than opening the
 * power confirmation modal. The toggle gates COMMAND taps; ARMOURY CRATE is
 * the in-game menu button and takes no screenshots. */
static void
draw_screenshot_toggle_row(struct playos_shell *s, float x, float *y,
                           float scale, bool selected)
{
    int w = s->output_width;
    float row_w = (float)w - x * 2.0f;
    float row_h = scale * 7.0f;

    if (selected)
        render_draw_rect(x, *y - scale * 0.5f, row_w, row_h,
                         0.84f, 0.42f, 0.0f, 0.9f);

    render_draw_text("Screenshot on COMMAND", x, *y - scale * 0.5f, scale,
                     selected ? 1.0f : 0.6f,
                     selected ? 1.0f : 0.6f,
                     selected ? 1.0f : 0.6f,
                     1.0f);

    float switch_cx = (float)w - x - scale * 6.0f;
    float switch_cy = *y + row_h * 0.5f - scale * 0.5f;
    draw_toggle_switch(switch_cx, switch_cy, scale, s->screenshot_enabled);

    *y += scale * 8.0f;
}

/* Software-update progress row: "Update" label, a horizontal gauge showing
 * update_percent, and the human-readable update_step on a second line. */
static void
draw_update_progress_row(struct playos_shell *s, float x, float *y,
                         float scale)
{
    int w = s->output_width;

    char pct[32];
    snprintf(pct, sizeof(pct), "%d%%", s->update_percent);

    render_draw_text("Update", x, *y, scale, 0.6f, 0.6f, 0.7f, 1.0f);

    float label_w = render_text_width("Update", scale);
    float gauge_x = x + label_w + scale * 2.0f;
    float value_x = (float)w - x;
    float gauge_w = value_x - gauge_x - scale * 14.0f;
    if (gauge_w < scale * 10.0f)
        gauge_w = scale * 10.0f;

    draw_trigger_gauge(gauge_x, *y, gauge_w, scale * 5.0f,
                       (float)s->update_percent / 100.0f);

    float value_w = render_text_width(pct, scale);
    render_draw_text(pct, value_x - value_w, *y, scale,
                     0.9f, 0.9f, 0.9f, 1.0f);

    *y += scale * 8.0f;

    if (s->update_step[0]) {
        render_draw_text(s->update_step, x, *y, scale,
                         0.6f, 0.6f, 0.7f, 1.0f);
        *y += scale * 8.0f;
    }
}

/* Analog stick indicator: a ring with a moving dot. The dot follows the
 * stick's normalized X/Y position; screen Y grows down while PlayOS reports
 * up as negative, so the signs align directly. The label is centered just
 * above the ring. */
static void
draw_stick_indicator(const char *label, float cx, float cy,
                     float radius, float x, float y, float scale)
{
    render_draw_circle_lines(cx, cy, radius, 0.50f, 0.50f, 0.55f, 0.9f);
    render_draw_circle_lines(cx, cy, radius * 0.5f,
                             0.50f, 0.50f, 0.55f, 0.35f);

    float travel = radius * 0.8f;
    float dot_x = cx + clampf(x, -1.0f, 1.0f) * travel;
    float dot_y = cy + clampf(y, -1.0f, 1.0f) * travel;
    render_draw_circle(dot_x, dot_y, radius * 0.28f,
                       0.84f, 0.42f, 0.0f, 0.95f);

    if (label) {
        float label_w = render_text_width(label, scale);
        render_draw_text(label, cx - label_w * 0.5f,
                         cy - radius - scale * 2.0f, scale,
                         0.9f, 0.9f, 0.9f, 1.0f);
    }
}

/* Live view of every button the shell can see, including the reserved
 * SYSTEM/QUICK_MENU buttons and hardware volume keys. This is a diagnostic
 * widget only; game processes still never receive the reserved buttons. */
static void
draw_input_test_widget(struct playos_shell *s, float x, float *y, float scale)
{
    static const struct {
        const char *label;
        playos_button_mask_t mask;
    } pills[] = {
        { "A",        PLAYOS_BUTTON_SOUTH },
        { "B",        PLAYOS_BUTTON_EAST },
        { "X",        PLAYOS_BUTTON_WEST },
        { "Y",        PLAYOS_BUTTON_NORTH },
        { "UP",       PLAYOS_BUTTON_DPAD_UP },
        { "DOWN",     PLAYOS_BUTTON_DPAD_DOWN },
        { "LEFT",     PLAYOS_BUTTON_DPAD_LEFT },
        { "RIGHT",    PLAYOS_BUTTON_DPAD_RIGHT },
        { "L1",       PLAYOS_BUTTON_L1 },
        { "R1",       PLAYOS_BUTTON_R1 },
        { "L3",       PLAYOS_BUTTON_L3 },
        { "R3",       PLAYOS_BUTTON_R3 },
        { "START",    PLAYOS_BUTTON_START },
        { "SELECT",   PLAYOS_BUTTON_SELECT },
        { "HOME",     PLAYOS_BUTTON_SYSTEM },
        { "COMMAND",  PLAYOS_BUTTON_QUICK_MENU },
        { "PWR",      PLAYOS_BUTTON_POWER },
    };

    const float row_h = scale * 16.0f;
    const float gap = scale * 2.0f;
    const size_t pill_count = sizeof(pills) / sizeof(pills[0]);

    *y += row_h;

    /* Raw evdev code of the most recent event from any monitored node
     * (gamepad, home, vendor, volume). Shows code/value even for keys that
     * are not part of the logical PlayOS button mask. */
    if (s->raw_evdev_valid) {
        char raw[112];
        snprintf(raw, sizeof(raw),
                 "raw %-7s type=%u code=0x%03X value=%d",
                 s->raw_evdev_dev[0] ? s->raw_evdev_dev : "-",
                 (unsigned)s->raw_evdev_type,
                 (unsigned)s->raw_evdev_code,
                 s->raw_evdev_value);
        render_draw_text(raw, x, *y, scale, 0.6f, 0.6f, 0.7f, 1.0f);
    } else {
        render_draw_text("raw (no events yet)", x, *y, scale,
                         0.6f, 0.6f, 0.7f, 1.0f);
    }
    *y += row_h;

    /* hid-asus emits the Home (SYSTEM) and Command Center (QUICK_MENU)
     * reserved buttons as momentary pulses: the release follows within a
     * frame or two, so the raw level state lights the pill for only a split
     * second. The ACPI power button behaves the same way. Latch the visual
     * for a short window so a press is clearly visible while testing. */
    static double system_latch_until = 0.0;
    static double quick_latch_until = 0.0;
    static double power_latch_until = 0.0;
    static double rear_macro_latch_until = 0.0;

    float cursor_x = x;
    for (size_t i = 0; i < pill_count; i++) {
        bool held = shell_input_button_held(s, pills[i].mask) != 0;

        if (pills[i].mask == PLAYOS_BUTTON_SYSTEM) {
            if (s->buttons_pressed & PLAYOS_BUTTON_SYSTEM)
                system_latch_until = s->elapsed_time + 0.6;
            held = held || (s->elapsed_time < system_latch_until);
        } else if (pills[i].mask == PLAYOS_BUTTON_QUICK_MENU) {
            if (s->buttons_pressed & PLAYOS_BUTTON_QUICK_MENU)
                quick_latch_until = s->elapsed_time + 0.6;
            held = held || (s->elapsed_time < quick_latch_until);
        } else if (pills[i].mask == PLAYOS_BUTTON_POWER) {
            if (s->buttons_pressed & PLAYOS_BUTTON_POWER)
                power_latch_until = s->elapsed_time + 0.6;
            held = held || (s->elapsed_time < power_latch_until);
        }

        float pill_w = input_pill_width(pills[i].label, scale);

        /* Flow-wrap to the content viewport when a pill would overflow. */
        if (cursor_x > x &&
            cursor_x + pill_w > (float)s->output_width - x) {
            *y += row_h;
            cursor_x = x;
        }

        draw_input_pill(cursor_x, *y, pills[i].label, held, scale);
        cursor_x += pill_w + gap;
    }

    /* Hardware volume keys arrive on their own Asus Keyboard node, so they
     * are tracked separately from the PlayOS controller button mask. */
    *y += row_h;
    float vol_cursor_x = x;
    draw_input_pill(vol_cursor_x, *y, "VOL+", s->volume_up_held, scale);
    vol_cursor_x += input_pill_width("VOL+", scale) + gap;
    draw_input_pill(vol_cursor_x, *y, "VOL-", s->volume_down_held, scale);
    vol_cursor_x += input_pill_width("VOL-", scale) + gap;

    /* M1/M2 arrive as KEY_CUT pulses with the release following within a
     * frame or two, so latch the visual the same way as SYSTEM/QUICK_MENU. */
    if (s->rear_macro_pressed)
        rear_macro_latch_until = s->elapsed_time + 0.6;
    bool rear_macro_held = s->rear_macro_held ||
                           (s->elapsed_time < rear_macro_latch_until);
    draw_input_pill(vol_cursor_x, *y, "M1/M2", rear_macro_held, scale);

    /* Analog triggers (LT/RT, ABS_Z/ABS_RZ) get full-width pedal gauges.
     * Analog sticks (LS/RS, ABS_X/Y/RX/RY) get their own dedicated row with
     * two large side-by-side indicators below the triggers. */
    float content_w = (float)s->output_width - 2.0f * x;
    if (content_w < scale * 20.0f)
        content_w = scale * 20.0f;

    float trigger_label_x = x;
    float trigger_gauge_x = x + scale * 10.0f;
    float trigger_value_x = (float)s->output_width - x;
    float trigger_gauge_w = trigger_value_x - trigger_gauge_x - scale * 14.0f;
    if (trigger_gauge_w < scale * 10.0f)
        trigger_gauge_w = scale * 10.0f;
    float trigger_gauge_h = scale * 5.0f;

    char tbuf[32];

    *y += row_h;
    float lt = s->controller.axes[PLAYOS_AXIS_LEFT_TRIGGER];
    render_draw_text("LT", trigger_label_x, *y, scale,
                     0.9f, 0.9f, 0.9f, 1.0f);
    draw_trigger_gauge(trigger_gauge_x, *y, trigger_gauge_w, trigger_gauge_h,
                       lt);
    snprintf(tbuf, sizeof(tbuf), "%3.0f%%", lt * 100.0f);
    render_draw_text(tbuf, trigger_value_x - render_text_width(tbuf, scale),
                     *y, scale, 0.9f, 0.9f, 0.9f, 1.0f);
    *y += row_h;

    float rt = s->controller.axes[PLAYOS_AXIS_RIGHT_TRIGGER];
    render_draw_text("RT", trigger_label_x, *y, scale,
                     0.9f, 0.9f, 0.9f, 1.0f);
    draw_trigger_gauge(trigger_gauge_x, *y, trigger_gauge_w, trigger_gauge_h,
                       rt);
    snprintf(tbuf, sizeof(tbuf), "%3.0f%%", rt * 100.0f);
    render_draw_text(tbuf, trigger_value_x - render_text_width(tbuf, scale),
                     *y, scale, 0.9f, 0.9f, 0.9f, 1.0f);
    *y += row_h;

    /* Two large stick indicators, side by side. */
    float stick_radius = scale * 10.0f;
    float stick_row_h = stick_radius * 2.0f + scale * 10.0f;
    float stick_cy = *y + stick_row_h * 0.5f;
    float ls_cx = x + content_w * 0.25f;
    float rs_cx = x + content_w * 0.75f;

    draw_stick_indicator("LS", ls_cx, stick_cy, stick_radius,
                         s->controller.axes[PLAYOS_AXIS_LEFT_X],
                         s->controller.axes[PLAYOS_AXIS_LEFT_Y],
                         scale);
    draw_stick_indicator("RS", rs_cx, stick_cy, stick_radius,
                         s->controller.axes[PLAYOS_AXIS_RIGHT_X],
                         s->controller.axes[PLAYOS_AXIS_RIGHT_Y],
                         scale);
    *y += stick_row_h;

    char buf[48];
    snprintf(buf, sizeof(buf), "0x%08X", (unsigned)s->controller.buttons);
    render_draw_text("mask", x, *y, scale, 0.6f, 0.6f, 0.7f, 1.0f);
    float value_w = render_text_width(buf, scale);
    render_draw_text(buf, (float)s->output_width - x - value_w, *y,
                     scale, 0.9f, 0.9f, 0.9f, 1.0f);
    *y += row_h;
}

/* Right-aligned chevron for rows that open something (a confirmation, the
 * disk picker, an update check). Fills the otherwise empty right-hand side of
 * the full-width selection bar. */
static void
draw_row_chevron(float right_x, float y, float scale, bool selected)
{
    const char *chev = ">";
    float cw = render_text_width(chev, scale);
    render_draw_text(chev, right_x - cw - scale * 2.0f, y, scale,
                     selected ? 1.0f : 0.45f,
                     selected ? 1.0f : 0.45f,
                     selected ? 1.0f : 0.5f,
                     1.0f);
}

/* ── Draw ──────────────────────────────────────────────────────────────── */

void
screen_settings_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;

    /* ── Background ── */
    render_begin_frame(0.06f, 0.12f, 0.22f, 1.0f);

    /* ── Header ── */
    float header_scale = settings_header_scale(s);
    const char *header = "Settings";
    float header_w = render_text_width(header, header_scale);
    render_draw_text(header, ((float)w - header_w) * 0.5f,
                     20.0f, header_scale, 1.0f, 1.0f, 1.0f, 1.0f);

    /* ── Tab bar ── */
    float tab_scale = header_scale * 0.6f;
    draw_tab_bar(s, header_scale * 18.0f, tab_scale);

    /* ── Tab content ── */
    float content_x = (float)w * 0.15f;
    float label_scale = settings_label_scale(s);
    float value_scale = label_scale;

    /* Vertical scroll: content is clipped to a viewport so tabs can grow
     * extra info/input lines without overflowing the screen. */
    settings_clamp_content_scroll(s);
    float content_top = settings_content_top(s);
    float content_bottom = settings_content_bottom(s);
    render_begin_scissor(0, (int)content_top, w,
                         (int)(content_bottom - content_top));

    float content_y = content_top - s->settings_content_scroll;

    switch (s->settings_tab) {
    case TAB_DISPLAY: /* Display */
        {
            char buf[64];
            snprintf(buf, sizeof(buf), "%dx%d", s->output_width,
                     s->output_height);
            draw_info_line(s, "Resolution", buf,
                           content_x, &content_y, label_scale, value_scale);

            snprintf(buf, sizeof(buf), "%.1f", s->dpi_scale);
            draw_info_line(s, "DPI Scale", buf,
                           content_x, &content_y, label_scale, value_scale);

            const char *gpu = playos_system_gpu_description();
            draw_info_line(s, "GPU", gpu,
                           content_x, &content_y, label_scale, value_scale);

            if (s->display_brightness_valid && s->display_brightness >= 0) {
                draw_brightness_row(s, "Brightness", s->display_brightness,
                                    content_x, &content_y, label_scale,
                                    value_scale);
            } else {
                draw_info_line(s, "Brightness", "Unavailable",
                               content_x, &content_y, label_scale, value_scale);
            }
        }
        break;

    case TAB_AUDIO: /* Audio */
        {
            draw_info_line(s, "Output", "Built-in Speakers",
                           content_x, &content_y, label_scale, value_scale);

            PlayOSAudioInfo audio;
            if (playos_audio_get_info(&audio) == 0) {
                char vol[32];
                if (audio.muted) {
                    snprintf(vol, sizeof(vol), "%.0f%% (muted)",
                             audio.master_volume * 100.0f);
                } else {
                    snprintf(vol, sizeof(vol), "%.0f%%",
                             audio.master_volume * 100.0f);
                }
                draw_info_line(s, "Volume", vol,
                               content_x, &content_y, label_scale, value_scale);
            } else {
                draw_info_line(s, "Volume", "-",
                               content_x, &content_y, label_scale, value_scale);
            }

            draw_info_line(s, "Audio Driver", "ALSA",
                           content_x, &content_y, label_scale, value_scale);
        }
        break;

    case TAB_POWER: /* Power */
        {
            char buf[64];
            uint64_t total_mem = playos_system_total_memory_bytes();
            snprintf(buf, sizeof(buf), "%llu MB",
                     (unsigned long long)(total_mem / (1024 * 1024)));
            draw_info_line(s, "Total Memory", buf,
                           content_x, &content_y, label_scale, value_scale);

            uint64_t avail_mem = playos_system_available_memory_bytes();
            snprintf(buf, sizeof(buf), "%llu MB",
                     (unsigned long long)(avail_mem / (1024 * 1024)));
            draw_info_line(s, "Available Memory", buf,
                           content_x, &content_y, label_scale, value_scale);

            const char *profile = "Balanced";
            if (s->power_info_valid) {
                if (s->power_info.active_profile == PLAYOS_PERF_POWER_SAVE)
                    profile = "Power Save";
                else if (s->power_info.active_profile == PLAYOS_PERF_PERFORMANCE)
                    profile = "Performance";
            }
            draw_info_line(s, "Performance Mode", profile,
                           content_x, &content_y, label_scale, value_scale);
        }
        break;

    case TAB_SYSTEM: /* System */
        {
            const char *device = playos_system_device_model();
            draw_info_line(s, "Device", device,
                           content_x, &content_y, label_scale, value_scale);

            const char *os_ver = playos_system_os_version();
            draw_info_line(s, "OS Version", os_ver,
                           content_x, &content_y, label_scale, value_scale);

            char slot[64];
            if (s->boot_slot[0] == 'a' || s->boot_slot[0] == 'b')
                snprintf(slot, sizeof(slot), "%s (%s)",
                         s->boot_slot, s->boot_slot_health);
            else
                snprintf(slot, sizeof(slot), "unknown");
            draw_info_line(s, "Slot", slot,
                           content_x, &content_y, label_scale, value_scale);

            const char *cpu = playos_system_cpu_description();
            draw_info_line(s, "CPU", cpu,
                           content_x, &content_y, label_scale, value_scale);

            const char *locale = playos_system_locale();
            draw_info_line(s, "Locale", locale,
                           content_x, &content_y, label_scale, value_scale);

            /* ── Screenshot toggle + power actions ── */
            content_y += label_scale * 8.0f;
            draw_screenshot_toggle_row(s, content_x, &content_y,
                                       label_scale,
                                       s->settings_power_cursor == 0);

            static const char *power_labels[2] = { "Power Off", "Restart" };
            float row_w = (float)w - content_x * 2.0f;
            for (int i = 0; i < 2; i++) {
                bool sel = (i + 1 == s->settings_power_cursor);
                if (sel) {
                    render_draw_rect(content_x,
                                     content_y - label_scale * 0.5f,
                                     row_w, label_scale * 7.0f,
                                     0.84f, 0.42f, 0.0f, 0.9f);
                }
                render_draw_text(power_labels[i], content_x,
                                 content_y - label_scale * 0.5f,
                                 label_scale,
                                 sel ? 1.0f : 0.7f,
                                 sel ? 1.0f : 0.7f,
                                 sel ? 1.0f : 0.7f,
                                 1.0f);
                draw_row_chevron((float)w - content_x,
                                 content_y - label_scale * 0.5f,
                                 label_scale, sel);
                content_y += label_scale * 8.0f;
            }

            /* ── Software update rows ── */
            content_y += label_scale * 8.0f;
            static const char *update_labels[3] = {
                "Check for Update", "Apply Update", "Restart to Apply"
            };
            for (int i = 0; i < 3; i++) {
                int cursor = 3 + i;
                bool sel = (cursor == s->settings_power_cursor);
                bool disabled = (cursor == 5 && !s->update_ready);
                float dim = disabled ? 0.5f : 0.7f;

                if (sel) {
                    render_draw_rect(content_x,
                                     content_y - label_scale * 0.5f,
                                     row_w, label_scale * 7.0f,
                                     0.84f, 0.42f, 0.0f, 0.9f);
                }

                float r = sel ? 1.0f : dim;
                render_draw_text(update_labels[i], content_x,
                                 content_y - label_scale * 0.5f,
                                 label_scale, r, r, r, 1.0f);

                /* "Restart to Apply" shows the pending target version once an
                 * update is ready; the other rows get a chevron instead. */
                bool shows_version =
                    cursor == 5 && s->update_ready && s->boot_slot_version[0] &&
                    strcmp(s->boot_slot_version, "unknown") != 0;
                if (shows_version) {
                    char vbuf[80];
                    snprintf(vbuf, sizeof(vbuf), "v%s", s->boot_slot_version);
                    float vw = render_text_width(vbuf, label_scale * 0.8f);
                    render_draw_text(vbuf, (float)w - content_x - vw,
                                     content_y - label_scale * 0.5f,
                                     label_scale * 0.8f,
                                     0.9f, 0.9f, 0.9f, 1.0f);
                } else {
                    draw_row_chevron((float)w - content_x,
                                     content_y - label_scale * 0.5f,
                                     label_scale, sel);
                }

                content_y += label_scale * 8.0f;
            }

            /* ── Install PlayOS to internal disk (S13.7) ── */
            if (s->install_payload_present) {
                content_y += label_scale * 8.0f;
                bool sel = (s->settings_power_cursor == 6);
                if (sel) {
                    render_draw_rect(content_x,
                                     content_y - label_scale * 0.5f,
                                     row_w, label_scale * 7.0f,
                                     0.84f, 0.42f, 0.0f, 0.9f);
                }
                const char *label = "Install PlayOS to internal disk";
                float r = sel ? 1.0f : 0.7f;
                render_draw_text(label, content_x,
                                 content_y - label_scale * 0.5f,
                                 label_scale, r, r, r, 1.0f);
                draw_row_chevron((float)w - content_x,
                                 content_y - label_scale * 0.5f,
                                 label_scale, sel);
                content_y += label_scale * 8.0f;
            }

            if (s->update_in_progress) {
                content_y += label_scale * 8.0f;
                draw_update_progress_row(s, content_x, &content_y,
                                         label_scale);
            }
        }
        break;

    case TAB_NETWORK: /* Network - live Wi-Fi panel (Sprint 16, T6) */
        screen_network_draw(s, content_x, &content_y, label_scale, value_scale);
        break;

    case TAB_INPUT: /* Input */
        draw_input_test_widget(s, content_x, &content_y, label_scale);
        break;
    }

    render_end_scissor();

    /* ── Navigation hint ── */
    float hint_scale = header_scale * 0.45f;
    const char *hints;
    if (s->settings_tab == TAB_SYSTEM)
        hints = "[D-Pad] Navigate    [A] Select    [B] Back";
    else if (s->settings_tab == TAB_DISPLAY)
        hints = "[L1/R1] Switch Tab    [D-Pad] Brightness    [B] Back";
    else
        hints = "[L1/R1] Switch Tab    [D-Pad] Scroll    [B] Back";
    float hints_w = render_text_width(hints, hint_scale);
    render_draw_text(hints, ((float)w - hints_w) * 0.5f,
                     (float)h - hint_scale * 45.0f,
                     hint_scale, 0.5f, 0.5f, 0.6f, 1.0f);

    /* ── Power confirmation modal ── */
    if (s->power_confirm) {
        render_draw_rect(0.0f, 0.0f, (float)w, (float)h,
                         0.0f, 0.0f, 0.0f, 0.7f);

        float modal_scale = header_scale * 0.75f;
        const char *action = (s->settings_power_cursor == 2)
                                 ? "Restart PlayOS?"
                                 : "Power off PlayOS?";
        float action_w = render_text_width(action, modal_scale);
        render_draw_text(action, ((float)w - action_w) * 0.5f,
                         (float)h * 0.40f, modal_scale,
                         1.0f, 1.0f, 1.0f, 1.0f);

        const char *confirm_hint = "A: Confirm    B: Cancel";
        float confirm_w = render_text_width(confirm_hint, modal_scale * 0.72f);
        render_draw_text(confirm_hint, ((float)w - confirm_w) * 0.5f,
                         (float)h * 0.52f, modal_scale * 0.72f,
                         0.8f, 0.8f, 0.9f, 1.0f);
    }

    /* ── Restart-to-apply confirmation modal ── */
    if (s->update_restart_confirm) {
        render_draw_rect(0.0f, 0.0f, (float)w, (float)h,
                         0.0f, 0.0f, 0.0f, 0.7f);

        float modal_scale = header_scale * 0.75f;
        const char *title = "Restart to apply update?";
        float title_w = render_text_width(title, modal_scale);
        render_draw_text(title, ((float)w - title_w) * 0.5f,
                         (float)h * 0.40f, modal_scale,
                         1.0f, 1.0f, 1.0f, 1.0f);

        const char *confirm_hint = "A: Confirm    B: Cancel";
        float confirm_w = render_text_width(confirm_hint, modal_scale * 0.72f);
        render_draw_text(confirm_hint, ((float)w - confirm_w) * 0.5f,
                         (float)h * 0.52f, modal_scale * 0.72f,
                         0.8f, 0.8f, 0.9f, 1.0f);
    }
}

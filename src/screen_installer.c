/*
 * screen_installer.c — PlayOS installer front-end (S14-T10)
 *
 * The runtime installer used to be a separate, "foreign"-looking UI that
 * appeared only after init had already torn the session down. This screen makes
 * installing an app: it is reached from System → Install PlayOS, it is drawn with the shell's
 * own fonts/layout, and it does the two things the user must decide —
 * which disk, and the destructive confirmation — inside the shell.
 *
 * On confirm the shell sends the chosen disk through StartInstaller and init
 * performs the proven handoff (stop shell/overlay/compositor, keep the dev SSH
 * key, unmount /data + /EFI, restart the compositor, continue installing). The
 * installer child receives PLAYOS_INSTALL_TARGET and goes straight to the
 * destructive phase, so the user is never asked to pick a disk twice.
 */
#define _DEFAULT_SOURCE 1
#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "playos-runtime/trusted_control.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <ctype.h>

/* A destructive action needs a deliberate gesture, not a tap. */
#define INSTALLER_HOLD_SECONDS 3.0

/* ── Disk discovery ─────────────────────────────────────────────────────
 * The shell only needs enough to present the choice; the installer re-checks
 * the device and refuses anything it does not recognise. We read /sys/block
 * directly (as the installer's own enumerator does) and skip virtual devices
 * plus the medium we booted from, so the user cannot erase the running system
 * by accident. */

static int
installer_is_virtual(const char *name)
{
    static const char *const prefixes[] = {
        "loop", "ram", "zram", "dm-", "md", "sr", "fd", "nbd", "rbd",
    };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t n = strlen(prefixes[i]);
        if (strncmp(name, prefixes[i], n) == 0)
            return 1;
    }
    return 0;
}

static void
installer_read_text(const char *path, char *out, size_t outsz)
{
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    if (fgets(out, (int)outsz, f)) {
        size_t n = strlen(out);
        while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == ' '))
            out[--n] = '\0';
    }
    fclose(f);
}

/* "nvme0n1p2" -> "nvme0n1", "sda3" -> "sda": strip the partition suffix and the
 * 'p' separator nvme/mmcblk use. */
static void
installer_base_name(const char *dev, char *out, size_t outsz)
{
    const char *base = strrchr(dev, '/');
    base = base ? base + 1 : dev;

    size_t len = strlen(base);
    size_t digits = 0;
    while (digits < len && isdigit((unsigned char)base[len - 1 - digits]))
        digits++;
    if (digits > 0) {
        size_t cut = len - digits;
        if (cut > 0 && base[cut - 1] == 'p')
            cut--;
        len = cut;
    }
    if (len == 0)
        len = strlen(base);
    if (len >= outsz)
        len = outsz - 1;

    snprintf(out, outsz, "%.*s", (int)len, base);
}

/* The medium we are running from: the disk carrying the live session's /data
 * and root filesystem.
 *
 * /EFI is deliberately NOT consulted. On a live USB the ESP of the previously
 * installed system is mounted there (init keeps it mounted to read/write
 * boot.json), so treating it as "the boot disk" hid the real install target:
 * on the Ally it excluded the internal NVMe and the picker reported "no
 * suitable internal disk" even though the USB was the boot medium. */
static void
installer_boot_disk(char *out, size_t outsz)
{
    static const char *const wanted[] = { "/data", "/" };

    out[0] = '\0';

    for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]) && !out[0]; i++) {
        FILE *f = fopen("/proc/mounts", "r");
        if (!f)
            return;

        char line[512];
        while (fgets(line, sizeof(line), f)) {
            char dev[128], mnt[256];
            if (sscanf(line, "%127s %255s", dev, mnt) != 2)
                continue;
            if (strcmp(mnt, wanted[i]) != 0)
                continue;
            /* A live session's root is "rootfs" (squashfs, no /dev node) —
             * only a real block device identifies the medium. */
            if (strncmp(dev, "/dev/", 5) != 0)
                continue;
            installer_base_name(dev, out, outsz);
            break;
        }
        fclose(f);
    }
}

static void
installer_scan_disks(struct playos_shell *s)
{
    s->installer_count = 0;
    s->installer_cursor = 0;

    char boot_disk[64];
    installer_boot_disk(boot_disk, sizeof(boot_disk));

    DIR *d = opendir("/sys/block");
    if (!d) {
        PLAYOS_LOG_W("shell", "installer: /sys/block unavailable");
        return;
    }

    struct dirent *e;
    while ((e = readdir(d)) != NULL &&
           s->installer_count < SHELL_INSTALLER_MAX_DISKS) {
        const char *name = e->d_name;
        char dev_name[64];

        if (name[0] == '.' || installer_is_virtual(name))
            continue;
        /* d_name can be up to NAME_MAX; /sys/block entries never are, but the
         * compiler cannot know that, so bound it explicitly (memcpy, not
         * snprintf, so no truncation warning). */
        size_t name_len = strlen(name);
        if (name_len >= sizeof(dev_name)) {
            PLAYOS_LOG_W("shell", "installer: ignoring odd block name");
            continue;
        }
        memcpy(dev_name, name, name_len + 1);

        if (boot_disk[0] && strcmp(dev_name, boot_disk) == 0) {
            PLAYOS_LOG_I("shell", "installer: skipping boot disk %s", dev_name);
            continue;
        }

        char path[192];

        char removable[8];
        snprintf(path, sizeof(path), "/sys/block/%s/removable", dev_name);
        installer_read_text(path, removable, sizeof(removable));
        if (removable[0] == '1') {
            PLAYOS_LOG_I("shell", "installer: skipping removable %s", dev_name);
            continue;
        }

        char sectors[32];
        snprintf(path, sizeof(path), "/sys/block/%s/size", dev_name);
        installer_read_text(path, sectors, sizeof(sectors));
        unsigned long long bytes =
            strtoull(sectors, NULL, 10) * 512ULL;

        char model[64];
        snprintf(path, sizeof(path), "/sys/block/%s/device/model", dev_name);
        installer_read_text(path, model, sizeof(model));
        if (model[0] == '\0')
            snprintf(model, sizeof(model), "disk");

        int idx = s->installer_count++;
        snprintf(s->installer_path[idx], sizeof(s->installer_path[idx]),
                 "/dev/%s", dev_name);
        snprintf(s->installer_label[idx], sizeof(s->installer_label[idx]),
                 "%s - %llu GB", model, bytes / (1000ULL * 1000ULL * 1000ULL));

        PLAYOS_LOG_I("shell", "installer: candidate %s (%s)",
                     s->installer_path[idx], s->installer_label[idx]);
    }

    closedir(d);
}

/* ── Screen hooks ─────────────────────────────────────────────────────── */

/* The hold-to-confirm action for the installer screen:
 * validate the target, start the screen-less worker, and move into the
 * progress stage (or the error card). */
void
installer_confirm_start(struct playos_shell *s)
{
    const char *target = s->installer_path[s->installer_cursor];

    PLAYOS_LOG_I("shell", "installer: starting install to %s", target);
    s->installer_confirm = false;
    s->installer_hold_start = 0.0;
#ifdef PLAYOS_TRUSTED_IPC
    /* S14.5-T4: validate the target, then start the screen-less worker. */
    char prep_err[192] = {0};

    if (playos_trusted_prepare_install(-1, target, prep_err,
                                       sizeof(prep_err)) != 0) {
        snprintf(s->install_error, sizeof(s->install_error), "%s",
                 prep_err[0] ? prep_err : "Target cannot be installed");
        s->install_stage = SHELL_INSTALL_ERROR;
        s->install_stage_since = s->elapsed_time;
    } else if (playos_trusted_start_installer_target(-1, target,
                                                     s->installer_payload_dev) != 0) {
        snprintf(s->install_error, sizeof(s->install_error),
                 "Could not start the install");
        s->install_stage = SHELL_INSTALL_ERROR;
        s->install_stage_since = s->elapsed_time;
    } else {
        s->install_stage_since = s->elapsed_time;
        s->install_stage = SHELL_INSTALL_PROGRESS;
        s->install_step = 0;
        s->install_count = 8;
        s->install_percent = 0;
        snprintf(s->install_step_name, sizeof(s->install_step_name),
                 "Starting install...");
    }
#else
    shell_set_toast(s, "Installer unavailable (no trusted IPC)");
    shell_switch_screen(s, SCREEN_SETTINGS);
#endif
}

void
screen_installer_enter(struct playos_shell *s)
{
    s->installer_confirm = false;
    s->install_stage = SHELL_INSTALL_IDLE;
    s->installer_hold_start = 0.0;
    installer_scan_disks(s);
    PLAYOS_LOG_I("shell", "installer front-end: %d candidate disk(s)",
                 s->installer_count);
}

void
screen_installer_update(struct playos_shell *s)
{
    /* S14.5-T4: once the worker is running this screen shows its stages; the
     * picker is unreachable until the install ends. */
    if (s->install_stage == SHELL_INSTALL_PROGRESS)
        return;                                  /* nothing to press mid-install */
    /* Both end states ignore input for a moment: the user is often still holding
     * A from the confirm, and a button that was already down when the card
     * appeared must not dismiss it before it has been read. */
    if (s->install_stage == SHELL_INSTALL_COMPLETE ||
        s->install_stage == SHELL_INSTALL_ERROR) {
        if (s->elapsed_time - s->install_stage_since < INSTALL_CARD_HOLD_OFF)
            return;

        if (s->install_stage == SHELL_INSTALL_COMPLETE &&
            shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            PLAYOS_LOG_I("shell", "installer: reboot requested from the card");
            (void)playos_trusted_reboot(-1);
            shell_set_toast(s, "Rebooting...");
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->install_stage = SHELL_INSTALL_IDLE;
            PLAYOS_LOG_I("shell", "installer: back to the picker");
            screen_installer_enter(s);
        }
        return;
    }
    if (s->installer_count <= 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            shell_switch_screen(s, SCREEN_SETTINGS);
        }
        return;
    }

    if (s->installer_confirm) {
        /* Hold A for three seconds: a tap must never erase a disk. */
        if (shell_input_button_held(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->installer_hold_start == 0.0)
                s->installer_hold_start = s->elapsed_time;
            if (s->elapsed_time - s->installer_hold_start >=
                INSTALLER_HOLD_SECONDS) {
                const char *target = s->installer_path[s->installer_cursor];
                PLAYOS_LOG_I("shell", "installer: starting install to %s",
                             target);
                s->installer_confirm = false;
                s->installer_hold_start = 0.0;
#ifdef PLAYOS_TRUSTED_IPC
                /* S14.5-T4: validate the target, then start the screen-less
                 * worker. From here the shell owns the whole flow - progress,
                 * completion and errors are drawn by this screen - so there is
                 * no second fullscreen app and no visual seam. */
                char prep_err[192] = {0};
                if (playos_trusted_prepare_install(-1, target, prep_err,
                                                   sizeof(prep_err)) != 0) {
                    snprintf(s->install_error, sizeof(s->install_error), "%s",
                             prep_err[0] ? prep_err : "Target cannot be installed");
                    s->install_stage = SHELL_INSTALL_ERROR;
                } else if (playos_trusted_start_installer_target(-1, target,
                                     s->installer_payload_dev) != 0) {
                    /* Synchronous: init answers whether the worker really started,
                     * so a failure here becomes an error card instead of a
                     * progress screen that can never advance. */
                    snprintf(s->install_error, sizeof(s->install_error),
                             "Could not start the install");
                    s->install_stage = SHELL_INSTALL_ERROR;
                } else {
                    s->install_stage_since = s->elapsed_time;
                    s->install_stage = SHELL_INSTALL_PROGRESS;
                    s->install_step = 0;
                    s->install_count = 8;
                    s->install_percent = 0;
                    snprintf(s->install_step_name, sizeof(s->install_step_name),
                             "Starting install...");
                }
                /* S14.5-T4/T5: stay on this screen. The shell draws the progress,
                 * the success card and the error card itself now, and switching
                 * to Settings here is exactly what made a full, successful
                 * install invisible on hardware: the shell logged all eight steps
                 * and "install complete - showing the success card" while the
                 * user watched the Settings screen. The old handoff had to step
                 * aside for a separate installer app; there is no such app on this
                 * path. */
                return;
#else
                shell_set_toast(s, "Installer unavailable (no trusted IPC)");
                shell_switch_screen(s, SCREEN_SETTINGS);
                return;
#endif
            }
        } else {
            s->installer_hold_start = 0.0;
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->installer_confirm = false;
            s->installer_hold_start = 0.0;
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
        s->installer_cursor = (s->installer_cursor - 1 + s->installer_count) %
                              s->installer_count;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
        s->installer_cursor = (s->installer_cursor + 1) % s->installer_count;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
        s->installer_confirm = true;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_SETTINGS);
    }
}

/* S14.5-T4: progress, completion and error, in the shell's own style. */
static void
installer_draw_stage(struct playos_shell *s, float w, float h)
{
    const struct shell_theme *t = shell_theme_get();
    float ar, ag, ab;
    const char *title;
    float title_scale = ui_font_scale(h, UI_FONT_DISPLAY_FRAC);
    float body_scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float body_px = (float)render_font_size(body_scale);
    float meta_px = (float)render_font_size(meta_scale);

    shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &ar, &ag, &ab);

    if (s->install_stage == SHELL_INSTALL_COMPLETE)
        title = "Installation complete";
    else if (s->install_stage == SHELL_INSTALL_ERROR)
        title = "Installation failed";
    else
        title = "Installing PlayOS";

    render_draw_text_bold(title,
                          (w - render_text_width_bold(title, title_scale)) * 0.5f,
                          layout_top_inset(h, s->status_bar_mode)
                              + h * UI_CONTENT_PAD_FRAC,
                          title_scale, t->text_r, t->text_g,
                          t->text_b, 1.0f);

    float bar_w = w * 0.6f;
    float bar_h = body_px * 1.10f;
    float bar_x = (w - bar_w) * 0.5f;
    float bar_y = h * 0.62f;
    float progress = (s->install_stage == SHELL_INSTALL_COMPLETE)
                     ? 1.0f : (float)s->install_percent / 100.0f;
    if (bar_h < 12.0f)
        bar_h = 12.0f;
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;

    render_draw_rect(bar_x, bar_y, bar_w, bar_h,
                     t->dim_r, t->dim_g, t->dim_b, 0.35f);
    render_draw_rect(bar_x, bar_y, bar_w * progress, bar_h,
                     ar, ag, ab, 1.0f);

    if (s->install_stage == SHELL_INSTALL_ERROR) {
        render_draw_text(s->install_error,
                         (w - render_text_width(s->install_error, body_scale)) * 0.5f,
                         h * 0.45f, body_scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);
        {
            struct ui_hint hints[1] = { { "A/B", "Back to the disk picker" } };
            ui_hint_bar_draw(s, hints, 1);
        }
        return;
    }

    if (s->install_stage == SHELL_INSTALL_COMPLETE) {
        const char *ok = "Installation successful";
        float ok_scale = ui_font_scale(h, UI_FONT_HEADER_FRAC);
        render_draw_text(ok, (w - render_text_width(ok, ok_scale)) * 0.5f,
                         h * 0.40f, ok_scale,
                         SHELL_COLOR_SUCCESS_R, SHELL_COLOR_SUCCESS_G,
                         SHELL_COLOR_SUCCESS_B, 1.0f);

        /* The reboot boots whatever the firmware prefers, and the stick is
         * usually still attached and first: say so, or the install looks like it
         * did nothing. */
        const char *msg = "Remove the USB stick, then reboot to start it.";
        render_draw_text(msg, (w - render_text_width(msg, body_scale)) * 0.5f,
                         h * 0.48f, body_scale,
                         t->text_r, t->text_g, t->text_b, 0.90f);

        {
            struct ui_hint hints[2] = {
                { "A", "Reboot now" }, { "B", "Stay in the live session" }
            };
            ui_hint_bar_draw(s, hints, 2);
        }
        return;
    }

    /* Progress: which step, its name, and how far along. */
    {
        char line[128];
        int elapsed = 0;
        if (s->install_stage_since > 0.0)
            elapsed = (int)(s->elapsed_time - s->install_stage_since);
        if (elapsed < 0)
            elapsed = 0;
        snprintf(line, sizeof(line), "Step %d of %d   %d%%   %02d:%02d",
                 s->install_step + 1,
                 s->install_count > 0 ? s->install_count : 8,
                 s->install_percent < 0 ? 0 : s->install_percent,
                 elapsed / 60, elapsed % 60);
        render_draw_text(line, (w - render_text_width(line, meta_scale)) * 0.5f,
                         bar_y - meta_px * 2.2f, meta_scale,
                         t->dim_r, t->dim_g, t->dim_b, 1.0f);
        render_draw_text(s->install_step_name,
                         (w - render_text_width(s->install_step_name,
                                                body_scale)) * 0.5f,
                         bar_y + bar_h + meta_px * 1.2f, body_scale,
                         t->text_r, t->text_g, t->text_b, 1.0f);
        {
            struct ui_hint hints[1] = {
                { "INFO", "Do not remove the USB stick" }
            };
            ui_hint_bar_draw(s, hints, 1);
        }
    }
}

void
screen_installer_draw(struct playos_shell *s)
{
    /* Every screen owns a full-frame clear: the shell's renderer keeps the
     * previous frame's pixels, so without this the Settings screen stayed
     * visible underneath and the two overlapped (seen on hardware). */
    const struct shell_theme *t = shell_theme_get();
    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_static_draw(s);

    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float title_scale = ui_font_scale(h, UI_FONT_DISPLAY_FRAC);
    float header_scale = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float body_scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float body_px = (float)render_font_size(body_scale);
    float meta_px = (float)render_font_size(meta_scale);

    /* S14.5-T4: the worker's stages take over the screen entirely. */
    if (s->install_stage != SHELL_INSTALL_IDLE) {
        installer_draw_stage(s, w, h);
        return;
    }

    float safe_top = layout_top_inset(h, s->status_bar_mode)
                     + h * UI_CONTENT_PAD_FRAC;
    float title_w = render_text_width("Install PlayOS", title_scale);
    render_draw_text("Install PlayOS", (w - title_w) * 0.5f, safe_top,
                     title_scale, t->text_r, t->text_g, t->text_b, 1.0f);

    if (s->installer_count <= 0) {
        const char *msg = "No suitable internal disk found.";
        float mw = render_text_width(msg, body_scale);
        render_draw_text(msg, (w - mw) * 0.5f, h * 0.45f, body_scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);
        {
            struct ui_hint hints[1] = { { "B", "Back" } };
            ui_hint_bar_draw(s, hints, 1);
        }
        return;
    }

    if (s->installer_confirm) {
        const char *path = s->installer_path[s->installer_cursor];
        char line[256];
        float ls = header_scale;
        float x;
        ui_glass_panel(w * 0.08f, h * 0.20f, w * 0.84f, h * 0.58f,
                       h * UI_CARD_RADIUS_FRAC, true, 1.0f);

        snprintf(line, sizeof(line), "Install to %s?", path);
        x = (w - render_text_width(line, ls)) * 0.5f;
        render_draw_text(line, x, h * 0.30f, ls,
                         t->text_r, t->text_g, t->text_b, 1.0f);

        {
            const char *warn1 =
                "This erases the internal disk, including games, saves,";
            const char *warn2 = "screenshots and settings.";
            float wy = h * 0.30f + (float)render_font_size(ls) * 1.5f;
            x = (w - render_text_width(warn1, meta_scale)) * 0.5f;
            render_draw_text(warn1, x, wy, meta_scale,
                             SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                             SHELL_COLOR_DANGER_B, 1.0f);
            x = (w - render_text_width(warn2, meta_scale)) * 0.5f;
            render_draw_text(warn2, x, wy + meta_px * 1.5f, meta_scale,
                             SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                             SHELL_COLOR_DANGER_B, 1.0f);
        }

        /* Hold progress bar. */
        float bar_w = w * 0.45f;
        float bar_h = body_px * 0.95f;
        float bar_x = (w - bar_w) * 0.5f;
        float bar_y = h * 0.52f;
        float progress = 0.0f;
        if (bar_h < 10.0f)
            bar_h = 10.0f;
        if (s->installer_hold_start > 0.0) {
            progress = (float)((s->elapsed_time - s->installer_hold_start) /
                               INSTALLER_HOLD_SECONDS);
            if (progress > 1.0f)
                progress = 1.0f;
        }
        {
            float xr, xg, xb;
            shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &xr, &xg, &xb);
            render_draw_rect(bar_x, bar_y, bar_w, bar_h,
                             t->dim_r, t->dim_g, t->dim_b, 0.35f);
            render_draw_rect(bar_x, bar_y, bar_w * progress, bar_h,
                             xr, xg, xb, 1.0f);
        }

        {
            const char *prompt = "Hold A to erase and install";
            x = (w - render_text_width(prompt, meta_scale)) * 0.5f;
            render_draw_text(prompt, x, bar_y + bar_h + meta_px * 1.2f,
                             meta_scale,
                             t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }
        {
            struct ui_hint hints[1] = { { "B", "Cancel" } };
            ui_hint_bar_draw(s, hints, 1);
        }
        return;
    }

    /* Target list. */
    {
        const char *sub = "Choose the internal disk PlayOS will be installed to.";
        float x = (w - render_text_width(sub, meta_scale)) * 0.5f;
        render_draw_text(sub, x, h * 0.14f, meta_scale,
                         t->dim_r, t->dim_g, t->dim_b, 1.0f);
    }
    {
        const char *warn = "Existing data on the chosen disk will be destroyed.";
        float x = (w - render_text_width(warn, meta_scale)) * 0.5f;
        render_draw_text(warn, x, h * 0.18f, meta_scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);
    }

    {
        float item_step = body_px * 1.65f;
        float menu_top = h * 0.34f;
        for (int i = 0; i < s->installer_count; i++) {
            int sel = (i == s->installer_cursor);
            float ar, ag, ab;
            char row[200];
            snprintf(row, sizeof(row), "%s  %s", s->installer_path[i],
                     s->installer_label[i]);
            float tw = render_text_width(row, body_scale);
            shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &ar, &ag, &ab);
            render_draw_text(row, (w - tw) * 0.5f, menu_top + i * item_step,
                             body_scale,
                             sel ? ar : t->dim_r,
                             sel ? ag : t->dim_g,
                             sel ? ab : t->dim_b,
                             1.0f);
            if (sel) {
                float marker_w = render_text_width(">", body_scale);
                render_draw_text(">", (w - tw) * 0.5f - marker_w * 1.6f,
                                 menu_top + i * item_step, body_scale,
                                 ar, ag, ab, 1.0f);
            }
        }
    }

    {
        struct ui_hint hints[3] = {
            { "D-PAD", "Select" }, { "A", "Continue" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 3);
    }
}

/*
 * screen_recovery.c — PlayOS recovery menu (S14-T6)
 *
 * Shown when the shell is launched with PLAYOS_RECOVERY=1 (set by init when
 * recovery is entered: cmdline playos.recovery, data partition missing, or
 * repeated compositor failure). Provides: reboot, shutdown, factory reset,
 * rollback to the other A/B slot, and log viewing.
 */
#define _DEFAULT_SOURCE 1
#include "shell_paths.h"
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
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define RECOVERY_ITEMS 5
#define RECOVERY_MAX_LOGS 24
#define RECOVERY_CONTENT_LINES 16
#define RECOVERY_CONTENT_LINE_LEN 200

static const char *const recovery_items[RECOVERY_ITEMS] = {
    "Reboot",
    "Shutdown",
    "Factory Reset",
    "Rollback",
    "View Logs",
};

/* ── Log helpers ─────────────────────────────────────────────────────── */

void
recovery_log_load(struct playos_shell *s)
{
    s->recovery_log_count = 0;
    s->recovery_log_cursor = 0;
    s->recovery_log_content = 0;

    char logdir[512];
    if (shell_data_path(logdir, sizeof(logdir), "log") != 0)
        return;
    DIR *d = opendir(logdir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && s->recovery_log_count < RECOVERY_MAX_LOGS) {
        if (e->d_name[0] == '.')
            continue;

        int i = s->recovery_log_count;
        snprintf(s->recovery_log_files[i],
                 sizeof(s->recovery_log_files[0]), "%.*s",
                 (int)(sizeof(s->recovery_log_files[0]) - 1), e->d_name);

        char path[640];
        snprintf(path, sizeof(path), "%s/%.*s", logdir,
                 (int)(sizeof(path) - strlen(logdir) - 2), e->d_name);
        struct stat st;
        if (stat(path, &st) == 0) {
            s->recovery_log_sizes[i] = (long)st.st_size;
            s->recovery_log_mtimes[i] = (long)st.st_mtime;
        } else {
            s->recovery_log_sizes[i] = -1;
            s->recovery_log_mtimes[i] = 0;
        }
        s->recovery_log_count++;
    }
    closedir(d);
}

/* Read the tail of s->recovery_log_path into out (last 8KB, last 16 lines,
 * NUL-terminated) so the recovery log view can show it.
 * Returns 0 on success, -1 when the file cannot be opened. */
int
recovery_log_tail(struct playos_shell *s, char *out, size_t out_sz)
{
    FILE *f;

    if (!s || !out || out_sz < 2)
        return -1;

    f = fopen(s->recovery_log_path, "r");
    if (!f) {
        snprintf(out, out_sz, "Cannot open log");
        return -1;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long start = size > 8192 ? size - 8192 : 0;
    fseek(f, start, SEEK_SET);

    char buf[9000];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);

    buf[n] = '\0';
    fclose(f);

    /* Keep the last RECOVERY_CONTENT_LINES lines. */
    char lines[RECOVERY_CONTENT_LINES][RECOVERY_CONTENT_LINE_LEN];
    int idx = 0, line_count = 0;
    char *save = NULL;

    for (char *tok = strtok_r(buf, "\n", &save); tok;
         tok = strtok_r(NULL, "\n", &save)) {
        size_t len = strlen(tok);

        if (len >= RECOVERY_CONTENT_LINE_LEN)
            len = RECOVERY_CONTENT_LINE_LEN - 1;
        memcpy(lines[idx], tok, len);
        lines[idx][len] = '\0';
        idx = (idx + 1) % RECOVERY_CONTENT_LINES;
        if (line_count < RECOVERY_CONTENT_LINES)
            line_count++;
    }

    out[0] = '\0';
    size_t used = 0;
    int start_idx = line_count < RECOVERY_CONTENT_LINES ? 0 : idx;

    for (int i = 0; i < line_count; i++) {
        int pos = (start_idx + i) % RECOVERY_CONTENT_LINES;
        size_t len = strlen(lines[pos]);

        if (used + len + 2 >= out_sz)
            break;
        memcpy(out + used, lines[pos], len);
        used += len;
        out[used++] = '\n';
        out[used] = '\0';
    }

    return 0;
}

static void
recovery_draw_log_list(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float x = w * 0.12f;
    float y = h * 0.24f;
    float scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float px = (float)render_font_size(scale);
    float step = px * 1.65f;

    {
        char logdir[512];
        if (shell_data_path(logdir, sizeof(logdir), "log") != 0)
            snprintf(logdir, sizeof(logdir), "/data/log");
        ui_header_draw(s, "System logs", logdir);
    }
    {
        struct ui_hint hints[2] = {
            { "A", "View" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 2);
    }

    if (s->recovery_log_count == 0) {
        render_draw_text("No logs available", x, y, scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);
        return;
    }

    for (int i = 0; i < s->recovery_log_count && i < 16; i++) {
        int sel = (i == s->recovery_log_cursor);
        float ar, ag, ab;
        shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &ar, &ag, &ab);
        render_draw_text(s->recovery_log_files[i], x, y, scale,
                         sel ? ar : t->dim_r,
                         sel ? ag : t->dim_g,
                         sel ? ab : t->dim_b,
                         1.0f);

        if (s->recovery_log_sizes[i] >= 0) {
            char sz[24];
            long bytes = s->recovery_log_sizes[i];
            if (bytes < 1024)
                snprintf(sz, sizeof(sz), "%ld B", bytes);
            else if (bytes < 1024 * 1024)
                snprintf(sz, sizeof(sz), "%ld KB", bytes / 1024);
            else
                snprintf(sz, sizeof(sz), "%ld.%ld MB",
                         bytes / (1024 * 1024),
                         (bytes / (1024 * 102)) % 10);
            render_draw_text(sz, w * 0.52f, y, scale,
                             t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }

        if (s->recovery_log_mtimes[i] > 0) {
            char when[32];
            time_t tm_val = (time_t)s->recovery_log_mtimes[i];
            struct tm tm;
            if (localtime_r(&tm_val, &tm))
                snprintf(when, sizeof(when), "%02d-%02d %02d:%02d",
                         tm.tm_mon + 1, tm.tm_mday,
                         tm.tm_hour, tm.tm_min);
            else
                snprintf(when, sizeof(when), "--");
            render_draw_text(when, w * 0.68f, y, scale,
                             t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }
        y += step;
    }
}

static void
recovery_draw_log_content(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float x = w * 0.04f;
    float y = (float)s->output_height * 0.22f;
    float scale = ui_font_scale((float)s->output_height, UI_FONT_META_FRAC);
    float step = (float)render_font_size(scale) * 1.35f;

    ui_header_draw(s, s->recovery_log_path, "Log tail (last 8 KB)");
    {
        struct ui_hint hints[1] = { { "B", "Back to list" } };
        ui_hint_bar_draw(s, hints, 1);
    }

    FILE *f = fopen(s->recovery_log_path, "r");
    if (!f) {
        render_draw_text("Cannot open log", x, y, scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);
        return;
    }

    /* Read the tail (last 8KB) so big logs stay responsive. */
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long start = size > 8192 ? size - 8192 : 0;
    fseek(f, start, SEEK_SET);
    char buf[9000];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = '\0';
    fclose(f);

    /* Keep the last RECOVERY_CONTENT_LINES lines. */
    char lines[RECOVERY_CONTENT_LINES][RECOVERY_CONTENT_LINE_LEN];
    int idx = 0, line_count = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, "\n", &save); tok;
         tok = strtok_r(NULL, "\n", &save)) {
        size_t len = strlen(tok);
        if (len >= RECOVERY_CONTENT_LINE_LEN)
            len = RECOVERY_CONTENT_LINE_LEN - 1;
        memcpy(lines[idx], tok, len);
        lines[idx][len] = '\0';
        idx = (idx + 1) % RECOVERY_CONTENT_LINES;
        if (line_count < RECOVERY_CONTENT_LINES)
            line_count++;
    }

    int start_idx = line_count < RECOVERY_CONTENT_LINES ? 0 : idx;
    for (int i = 0; i < line_count; i++) {
        int pos = (start_idx + i) % RECOVERY_CONTENT_LINES;
        render_draw_text(lines[pos], x, y, scale,
                         t->text_r, t->text_g, t->text_b, 0.90f);
        y += step;
    }
}

static void
recovery_draw_logs(struct playos_shell *s)
{
    if (s->recovery_log_content)
        recovery_draw_log_content(s);
    else
        recovery_draw_log_list(s);
}

/* ── Rollback ────────────────────────────────────────────────────────── */

void
recovery_rollback(struct playos_shell *s)
{
    /* A/B slot metadata is owned by playos-init (boot_slot.c), which applies
     * the real rollback semantics: the current slot is marked bad, the target
     * slot becomes pending, and its boot count is reset. The shell previously
     * rewrote /EFI/playos/boot.json itself; that edit wrote one byte too many
     * and clobbered the value's trailing comma, which corrupted the file so
     * init could not parse it — making the rollback a silent no-op. */
    if (playos_trusted_rollback_slot(-1) != 0) {
        shell_set_toast(s, "Rollback failed");
        return;
    }

    /* init reboots the system on success; this toast just covers the gap. */
    shell_set_toast(s, "Rolling back - rebooting");
    usleep(500000);
}

/* ── Screen entry / update ───────────────────────────────────────────── */

void
screen_recovery_enter(struct playos_shell *s)
{
    s->recovery_mode = 1;
    s->recovery_cursor = 0;
    s->recovery_confirm = 0;
    s->recovery_log_view = 0;
    s->recovery_log_content = 0;
    s->recovery_log_count = 0;
    s->recovery_log_cursor = 0;
    s->recovery_hold_start = 0.0;
    s->recovery_hold_item = 0;
    s->recovery_scroll_next = 0.0;
    s->recovery_scroll_dir = 0;
}

void
screen_recovery_update(struct playos_shell *s)
{
    if (s->recovery_log_view) {
        if (s->recovery_log_content) {
            if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
                s->recovery_log_content = 0;
            return;
        }

        {
            bool up_p = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP);
            bool dn_p = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN);
            bool up_h = shell_input_button_held(s, PLAYOS_BUTTON_DPAD_UP);
            bool dn_h = shell_input_button_held(s, PLAYOS_BUTTON_DPAD_DOWN);

            if (up_p) {
                if (s->recovery_log_cursor > 0)
                    s->recovery_log_cursor--;
                s->recovery_scroll_dir = -1;
                s->recovery_scroll_next = s->elapsed_time + 0.35;
            } else if (dn_p) {
                if (s->recovery_log_cursor < s->recovery_log_count - 1)
                    s->recovery_log_cursor++;
                s->recovery_scroll_dir = 1;
                s->recovery_scroll_next = s->elapsed_time + 0.35;
            } else if (s->recovery_scroll_dir != 0 &&
                       s->elapsed_time >= s->recovery_scroll_next) {
                if (s->recovery_scroll_dir < 0 && up_h) {
                    if (s->recovery_log_cursor > 0)
                        s->recovery_log_cursor--;
                    s->recovery_scroll_next = s->elapsed_time + 0.12;
                } else if (s->recovery_scroll_dir > 0 && dn_h) {
                    if (s->recovery_log_cursor < s->recovery_log_count - 1)
                        s->recovery_log_cursor++;
                    s->recovery_scroll_next = s->elapsed_time + 0.12;
                } else {
                    s->recovery_scroll_dir = 0;
                }
            } else if (!up_h && !dn_h) {
                s->recovery_scroll_dir = 0;
            }
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) &&
            s->recovery_log_count > 0) {
            snprintf(s->recovery_log_path, sizeof(s->recovery_log_path),
                     "%s/log/%s", shell_data_dir(),
                     s->recovery_log_files[s->recovery_log_cursor]);
            s->recovery_log_content = 1;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
            s->recovery_log_view = 0;
        return;
    }

    if (s->recovery_confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->recovery_confirm = 0;
            s->recovery_hold_start = 0.0;
            return;
        }

        if (shell_input_button_held(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->recovery_hold_start == 0.0)
                s->recovery_hold_start = s->elapsed_time;
            if (s->elapsed_time - s->recovery_hold_start >= 1.5) {
                int action = s->recovery_hold_item;
                s->recovery_confirm = 0;
                s->recovery_hold_start = 0.0;
                if (action == 0) {
                    PLAYOS_LOG_I("recovery", "factory reset requested");
                    playos_trusted_factory_reset(-1, 1, 1, 1, 1, 1);
                } else {
                    PLAYOS_LOG_I("recovery", "rollback requested");
                    recovery_rollback(s);
                }
            }
        } else {
            s->recovery_hold_start = 0.0;   /* release cancels */
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
        s->recovery_cursor > 0)
        s->recovery_cursor--;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
        s->recovery_cursor < RECOVERY_ITEMS - 1)
        s->recovery_cursor++;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        switch (s->recovery_cursor) {
        case 0: /* Reboot */
            playos_trusted_reboot(-1);
            break;
        case 1: /* Shutdown */
            playos_trusted_shutdown(-1);
            break;
        case 2: /* Factory Reset */
            s->recovery_confirm = 1;
            s->recovery_hold_item = 0;
            s->recovery_hold_start = 0.0;
            break;
        case 3: /* Rollback */
            s->recovery_confirm = 1;
            s->recovery_hold_item = 1;
            s->recovery_hold_start = 0.0;
            break;
        case 4: /* View Logs */
            recovery_log_load(s);
            s->recovery_log_view = 1;
            break;
        }
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

void
screen_recovery_draw(struct playos_shell *s)
{
    /* A screen always clears the frame first (same class of bug as the
     * installer screen): the renderer keeps the previous frame's pixels. */
    const struct shell_theme *t = shell_theme_get();
    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_static_draw(s);

    if (s->recovery_log_view) {
        recovery_draw_logs(s);
        return;
    }

    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float title_scale = ui_font_scale(h, UI_FONT_DISPLAY_FRAC);
    float body_scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float title_px = (float)render_font_size(title_scale);
    float body_px = (float)render_font_size(body_scale);

    if (s->recovery_confirm) {
        const char *title = (s->recovery_hold_item == 1)
            ? "Rollback to the other slot?" : "Factory reset?";
        const char *warn = (s->recovery_hold_item == 1)
            ? "Reboots into the other system slot."
            : "Erases games, saves, screenshots and settings.";
        float cw = render_text_width_bold(title, title_scale);
        float pw = w * 0.60f, ph = h * 0.42f;
        float px = (w - pw) * 0.5f, py = (h - ph) * 0.5f;

        ui_glass_modal_backdrop(w, h);
        ui_glass_panel(px, py, pw, ph, h * UI_CARD_RADIUS_FRAC * 1.8f,
                       true, 1.0f);
        render_draw_text_bold(title, (w - cw) * 0.5f, py + ph * 0.16f,
                              title_scale, t->text_r, t->text_g, t->text_b,
                              1.0f);
        render_draw_text(warn,
                         (w - render_text_width(warn, meta_scale)) * 0.5f,
                         py + ph * 0.16f + title_px * 1.35f, meta_scale,
                         SHELL_COLOR_DANGER_R, SHELL_COLOR_DANGER_G,
                         SHELL_COLOR_DANGER_B, 1.0f);

        {
            float bar_w = pw * 0.66f;
            float bar_h = body_px * 0.80f;
            float bx = (w - bar_w) * 0.5f;
            float by = py + ph * 0.52f;
            float progress = 0.0f;
            if (bar_h < 12.0f)
                bar_h = 12.0f;
            if (s->recovery_hold_start > 0.0) {
                progress = (float)((s->elapsed_time - s->recovery_hold_start)
                                   / 1.5);
                if (progress > 1.0f) progress = 1.0f;
            }
            render_draw_rect_rounded(bx, by, bar_w, bar_h, bar_h * 0.5f,
                                     t->dim_r, t->dim_g, t->dim_b, 0.35f);
            render_draw_rect_rounded(bx, by, bar_w * progress, bar_h,
                                     bar_h * 0.5f, SHELL_COLOR_DANGER_R,
                                     SHELL_COLOR_DANGER_G,
                                     SHELL_COLOR_DANGER_B, 1.0f);
        }

        {
            struct ui_hint hints[2] = {
                { "A", "Hold to confirm" }, { "B", "Cancel" }
            };
            ui_hint_row_draw(s, hints, 2, py + ph * 0.72f);
        }
        return;
    }

    ui_header_draw(s, "Recovery Mode", "System recovery tools");

    {
        float item_scale = ui_font_scale(h, UI_FONT_FOCUS_FRAC);
        float item_px = (float)render_font_size(item_scale);
        float item_step = item_px * 1.65f;
        float menu_top = h * 0.30f;
        float menu_bottom = h * 0.92f;
        if (RECOVERY_ITEMS > 1 && (menu_bottom - menu_top) / item_step > (float)RECOVERY_ITEMS)
            item_step = (menu_bottom - menu_top) / (float)(RECOVERY_ITEMS - 1);
        for (int i = 0; i < RECOVERY_ITEMS; i++) {
            int sel = (i == s->recovery_cursor);
            const char *label = recovery_items[i];
            float tw = render_text_width(label, item_scale);
            {
                float ar = t->text_r, ag = t->text_g, ab = t->text_b;
                if (sel)
                    shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &ar, &ag, &ab);
                render_draw_text(label, (w - tw) * 0.5f,
                                 menu_top + i * item_step, item_scale,
                                 sel ? ar : t->dim_r,
                                 sel ? ag : t->dim_g,
                                 sel ? ab : t->dim_b, 1.0f);
            }
        }
    }

    {
        struct ui_hint hints[3] = {
            { "D-PAD", "Navigate" }, { "A", "Select" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 3);
    }
}

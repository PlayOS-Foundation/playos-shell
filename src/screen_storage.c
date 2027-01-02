/**
 * screen_storage.c — Storage & Saves: internal storage and removable SD card
 * (Sprint 140)
 *
 * Reached from Settings → Storage & Saves. Shows internal /data usage and the
 * removable card state read from QueryStatus.removable (1 Hz poll; absent
 * object in a desktop session renders as unavailable). A safe eject asks
 * playos-init for EjectRemovable, which unmounts the card and latches until it
 * is removed.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_paths.h"
#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "storage_model.h"
#include "shell_strings.h"

#include "playos-runtime/trusted_control.h"

#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>

static void
storage_collect_internal(struct shell_storage_state *st)
{
    struct statvfs vfs;

    st->data_free_bytes = 0;
    st->data_total_bytes = 0;
    if (statvfs(shell_data_dir(), &vfs) == 0) {
        unsigned long long b = vfs.f_frsize ? vfs.f_frsize : vfs.f_bsize;
        st->data_free_bytes = (unsigned long long)vfs.f_bavail * b;
        st->data_total_bytes = (unsigned long long)vfs.f_blocks * b;
    }
    if (st->data_total_bytes > 0) {
        char f[24], t[24];

        storage_model_format_bytes(st->data_free_bytes, f, sizeof(f));
        storage_model_format_bytes(st->data_total_bytes, t, sizeof(t));
        snprintf(st->data_space, sizeof(st->data_space),
                 shell_str(SHELL_STR_FREE_OF_FMT), f,
                 t);
    } else {
        snprintf(st->data_space, sizeof(st->data_space), "%s",
                 shell_str(SHELL_STR_UNKNOWN));
    }
}

static void
storage_refresh(struct playos_shell *s)
{
    char status[2048];

    if (playos_trusted_query_status(-1, status, sizeof(status)) == 0) {
        if (storage_model_parse_status(status, &s->storage.card) != 0)
            storage_model_reset(&s->storage.card);
    } else {
        storage_model_reset(&s->storage.card);
    }
    storage_model_format_space(&s->storage.card, s->storage.card_space,
                               sizeof(s->storage.card_space));
    storage_collect_internal(&s->storage);
}

void
screen_storage_enter(struct playos_shell *s)
{
    shell_storage_state_reset(&s->storage);
    s->storage.poll_next = 0.0;
    storage_refresh(s);
}

void
screen_storage_update(struct playos_shell *s)
{
    if (s->is_suspended)
        return;

    if (s->elapsed_time >= s->storage.poll_next) {
        s->storage.poll_next = s->elapsed_time + 1.0;
        storage_refresh(s);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_SETTINGS);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        char reason[32] = {0};

        if (!storage_model_can_eject(&s->storage.card)) {
            shell_toast_push(s, shell_str(SHELL_STR_STORAGE_TOAST_NO_CARD),
                             2.2);
            shell_ui_tone_play(s, SHELL_TONE_ERROR);
            return;
        }
        if (playos_trusted_eject_removable(-1, reason, sizeof(reason)) == 0) {
            shell_toast_push(s, shell_str(SHELL_STR_STORAGE_TOAST_EJECTED),
                             2.8);
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            s->storage.poll_next = 0.0;
            storage_refresh(s);
        } else {
            if (strcmp(reason, "busy") == 0)
                shell_toast_push(s, shell_str(SHELL_STR_STORAGE_TOAST_BUSY),
                                 2.8);
            else if (strcmp(reason, "no_card") == 0)
                shell_toast_push(s,
                                 shell_str(SHELL_STR_STORAGE_TOAST_NO_CARD),
                                 2.2);
            else
                shell_toast_push(s, shell_str(SHELL_STR_STORAGE_TOAST_EJECT_FAILED),
                                 2.5);
            shell_ui_tone_play(s, SHELL_TONE_ERROR);
        }
    }
}

static void
storage_row(struct playos_shell *s, const char *label, const char *value,
            float x, float value_x, float y, float scale, float max_w,
            int accent)
{
    const struct shell_theme *t = shell_theme_get();

    (void)s;
    render_draw_text_clipped(label, x, y, scale, value_x - x - 16.0f,
                             t->dim_r, t->dim_g, t->dim_b, 0.95f);
    if (accent)
        render_draw_text_clipped(value, value_x, y, scale, max_w,
                                 t->accent_r, t->accent_g, t->accent_b, 1.0f);
    else
        render_draw_text_clipped(value, value_x, y, scale, max_w,
                                 t->text_r, t->text_g, t->text_b, 1.0f);
}

void
screen_storage_draw(struct playos_shell *s)
{
    struct shell_storage_state *st = &s->storage;
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float fw = (float)w;
    float fh = (float)h;
    float scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
    ui_rect safe;
    float panel_y, panel_h, row_x, value_x, max_w, row_y, step;
    int mounted = st->card.state == SHELL_STORAGE_CARD_MOUNTED;
    char label_txt[64];
    char format_txt[32];
    char capacity_txt[96];
    char eject_txt[48];
    char detail[128];
    int rows = 6;

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);
    ui_header_draw(s, shell_str(SHELL_STR_STORAGE_TITLE),
                   shell_str(SHELL_STR_STORAGE_SUBTITLE));

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);
    panel_y = safe.y;
    panel_h = safe.h;
    ui_glass_panel(safe.x + fw * 0.04f, panel_y, safe.w - fw * 0.08f, panel_h,
                   fh * UI_CARD_RADIUS_FRAC, false, 0.82f);

    row_x = safe.x + fw * 0.09f;
    value_x = safe.x + safe.w * 0.34f;
    max_w = safe.x + safe.w - value_x - fw * 0.07f;
    row_y = panel_y + panel_h * 0.10f;
    step = panel_h * 0.66f / (float)(rows + 1);

    if (mounted && st->card.label[0])
        snprintf(label_txt, sizeof(label_txt), "%s", st->card.label);
    else
        snprintf(label_txt, sizeof(label_txt), "-");
    snprintf(format_txt, sizeof(format_txt), "%s",
             mounted ? st->card.fs : "-");
    snprintf(capacity_txt, sizeof(capacity_txt), "%s", st->card_space);
    if (storage_model_can_eject(&st->card))
        snprintf(eject_txt, sizeof(eject_txt), "%s",
                 shell_str(SHELL_STR_STORAGE_EJECT_HINT));
    else
        snprintf(eject_txt, sizeof(eject_txt), "%s",
                 shell_str(SHELL_STR_NOT_AVAILABLE));

    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_INTERNAL),
                st->data_space, row_x, value_x, row_y,
                scale, max_w, 0);
    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_CARD),
                storage_model_state_label(st->card.state), row_x,
                value_x, row_y + step, scale, max_w, 0);
    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_LABEL), label_txt,
                row_x, value_x, row_y + step * 2.0f,
                scale, max_w, 0);
    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_FORMAT), format_txt,
                row_x, value_x, row_y + step * 3.0f,
                scale, max_w, 0);
    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_CAPACITY), capacity_txt,
                row_x, value_x,
                row_y + step * 4.0f, scale, max_w, 0);
    storage_row(s, shell_str(SHELL_STR_STORAGE_ROW_SAFE_EJECT), eject_txt,
                row_x, value_x,
                row_y + step * 5.0f, scale, max_w,
                storage_model_can_eject(&st->card));

    snprintf(detail, sizeof(detail), "%s",
             storage_model_state_detail(st->card.state));
    render_draw_text_clipped(detail, row_x, row_y + step * 6.4f,
                             ui_font_scale(fh, UI_FONT_META_FRAC),
                             safe.w - fw * 0.12f, t->dim_r, t->dim_g, t->dim_b,
                             0.9f);

}

/*
 * playos-shell/src/lv_screen_recovery.c — Sprint 18 T9: the converted
 * Recovery menu.
 *
 * Menu (Reboot / Shutdown / Factory Reset / Rollback / View Logs), a confirm
 * overlay for Factory Reset, and the two log views (file list + tail view).
 * All trusted actions reuse the logic exported from screen_recovery.c.
 *
 * SPDX-License-Identifier: MIT
 */

#include "lv_screens.h"

#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "theme.h"
#include "playos/playos_logging.h"

#include "playos-runtime/trusted_control.h"

#define RECOVERY_ITEMS 5
#define RECOVERY_TAIL_CAP 4096

static const char *const g_items[RECOVERY_ITEMS] = {
    "Reboot",
    "Shutdown",
    "Factory Reset",
    "Rollback",
    "View Logs",
};

static struct playos_shell *g_s;
static lv_group_t          *g_group;

enum {
    REC_VIEW_MENU = 0,
    REC_VIEW_CONFIRM,
    REC_VIEW_LOGS,
    REC_VIEW_CONTENT,
};

static int g_view;

static int
sh(float frac)
{
    return (int)((float)g_s->output_height * frac);
}

static const struct playos_theme_styles *
ts(void)
{
    return playos_theme_styles();
}

/* Handlers (defined below; referenced by the view builders above them). */
static void menu_row_cb(lv_event_t *e);
static void confirm_ok_cb(lv_event_t *e);
static void confirm_cancel_cb(lv_event_t *e);
static void log_row_cb(lv_event_t *e);
static void logs_back_cb(lv_event_t *e);
static void content_back_cb(lv_event_t *e);

/* ── Rebuild: wipe the active screen and draw the current view. ────────── */

static void
build_menu(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "Recovery Mode");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.05f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    int y = sh(0.16f);
    int row_h = sh(0.085f);

    for (int i = 0; i < RECOVERY_ITEMS; i++) {
        lv_obj_t *row = lv_button_create(scr);

        lv_obj_set_size(row, lv_pct(40), row_h);
        lv_obj_set_pos(row, lv_pct(30), y);
        lv_obj_add_style(row, st->surface, 0);
        lv_obj_add_style(row, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

        lv_obj_t *lbl = lv_label_create(row);

        lv_label_set_text(lbl, g_items[i]);
        lv_obj_center(lbl);
        lv_obj_set_style_text_font(row, &lv_font_montserrat_24, 0);
        lv_obj_add_event_cb(row, menu_row_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);

        lv_group_add_obj(g_group, row);
        y += row_h + sh(0.02f);
    }

    lv_obj_t *hint = lv_label_create(scr);

    lv_label_set_text(hint, "D-pad: Navigate    A: Select");
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_set_pos(hint, 0, sh(0.86f));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(hint, st->text_secondary, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);

    lv_group_focus_obj(lv_obj_get_child(scr, 1));
}

static void
build_confirm(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "Factory Reset?");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.34f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    lv_obj_t *sub = lv_label_create(scr);

    lv_label_set_text(sub, "Erases all games, settings and data.");
    lv_obj_set_width(sub, lv_pct(100));
    lv_obj_set_pos(sub, 0, sh(0.44f));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(sub, st->text_secondary, 0);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_20, 0);

    lv_obj_t *ok = lv_button_create(scr);
    lv_obj_t *ok_lbl = lv_label_create(ok);

    lv_label_set_text(ok_lbl, "Confirm");
    lv_obj_set_width(ok_lbl, lv_pct(100));
    lv_obj_set_style_text_align(ok_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(ok_lbl);
    lv_obj_set_size(ok, lv_pct(26), sh(0.06f));
    lv_obj_set_pos(ok, lv_pct(28), sh(0.56f));
    lv_obj_add_style(ok, st->button, 0);
    lv_obj_add_style(ok, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(ok, confirm_ok_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *cancel = lv_button_create(scr);
    lv_obj_t *cancel_lbl = lv_label_create(cancel);

    lv_label_set_text(cancel_lbl, "Cancel");
    lv_obj_set_width(cancel_lbl, lv_pct(100));
    lv_obj_set_style_text_align(cancel_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(cancel_lbl);
    lv_obj_set_size(cancel, lv_pct(26), sh(0.06f));
    lv_obj_set_pos(cancel, lv_pct(46), sh(0.56f));
    lv_obj_add_style(cancel, st->surface, 0);
    lv_obj_add_style(cancel, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(cancel, confirm_cancel_cb, LV_EVENT_CLICKED, NULL);

    lv_group_add_obj(g_group, ok);
    lv_group_add_obj(g_group, cancel);
    lv_group_focus_obj(ok);
}

static void
build_logs(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "System logs (/data/log)");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.04f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);

    if (g_s->recovery_log_count == 0) {
        lv_obj_t *empty = lv_label_create(scr);

        lv_label_set_text(empty, "No logs available");
        lv_obj_center(empty);
        lv_obj_add_style(empty, st->text_secondary, 0);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_20, 0);
    } else {
        int y = sh(0.12f);
        int row_h = sh(0.06f);

        for (int i = 0; i < g_s->recovery_log_count; i++) {
            lv_obj_t *row = lv_button_create(scr);

            lv_obj_set_size(row, lv_pct(70), row_h);
            lv_obj_set_pos(row, lv_pct(15), y);
            lv_obj_add_style(row, st->surface, 0);
            lv_obj_add_style(row, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

            lv_obj_t *lbl = lv_label_create(row);

            lv_label_set_text(lbl, g_s->recovery_log_files[i]);
            lv_obj_center(lbl);
            lv_obj_set_style_text_font(row, &lv_font_montserrat_20, 0);
            lv_obj_add_event_cb(row, log_row_cb, LV_EVENT_CLICKED,
                                (void *)(uintptr_t)i);
            lv_obj_add_event_cb(row, logs_back_cb, LV_EVENT_KEY, NULL);

            lv_group_add_obj(g_group, row);
            y += row_h + sh(0.012f);
        }
    }

    lv_obj_t *back = lv_button_create(scr);
    lv_obj_t *back_lbl = lv_label_create(back);

    lv_label_set_text(back_lbl, "Back");
    lv_obj_set_width(back_lbl, lv_pct(100));
    lv_obj_set_style_text_align(back_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(back_lbl);
    lv_obj_set_size(back, lv_pct(20), sh(0.055f));
    lv_obj_set_pos(back, lv_pct(40), sh(0.82f));
    lv_obj_add_style(back, st->surface, 0);
    lv_obj_add_style(back, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(back, logs_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(back, logs_back_cb, LV_EVENT_KEY, NULL);
    lv_group_add_obj(g_group, back);

    if (g_s->recovery_log_count > 0)
        lv_group_focus_obj(lv_obj_get_child(scr, 1));
    else
        lv_group_focus_obj(back);
}

static void
build_content(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, g_s->recovery_log_path);
    lv_obj_set_width(title, lv_pct(96));
    lv_obj_set_pos(title, lv_pct(2), sh(0.04f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);

    char tail[RECOVERY_TAIL_CAP];

    recovery_log_tail(g_s, tail, sizeof(tail));

    lv_obj_t *body = lv_label_create(scr);

    lv_label_set_text(body, tail);
    lv_obj_set_width(body, lv_pct(96));
    lv_obj_set_pos(body, lv_pct(2), sh(0.10f));
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_14, 0);

    lv_obj_t *back = lv_button_create(scr);
    lv_obj_t *back_lbl = lv_label_create(back);

    lv_label_set_text(back_lbl, "Back to list");
    lv_obj_set_width(back_lbl, lv_pct(100));
    lv_obj_set_style_text_align(back_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(back_lbl);
    lv_obj_set_size(back, lv_pct(26), sh(0.055f));
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -sh(0.05f));
    lv_obj_add_style(back, st->surface, 0);
    lv_obj_add_style(back, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(back, content_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(back, content_back_cb, LV_EVENT_KEY, NULL);
    lv_group_add_obj(g_group, back);
    lv_group_focus_obj(back);
}

static void
rebuild(void)
{
    switch (g_view) {
    case REC_VIEW_CONFIRM:  build_confirm();   break;
    case REC_VIEW_LOGS:     build_logs();      break;
    case REC_VIEW_CONTENT:  build_content();   break;
    case REC_VIEW_MENU:
    default:                build_menu();      break;
    }
}

/* ── Handlers ──────────────────────────────────────────────────────────── */

static void
menu_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);

    switch (idx) {
    case 0: /* Reboot */
        PLAYOS_LOG_I("recovery", "reboot requested");
        playos_trusted_reboot(-1);
        break;
    case 1: /* Shutdown */
        PLAYOS_LOG_I("recovery", "shutdown requested");
        playos_trusted_shutdown(-1);
        break;
    case 2: /* Factory Reset */
        g_view = REC_VIEW_CONFIRM;
        rebuild();
        break;
    case 3: /* Rollback */
        recovery_rollback(g_s);
        break;
    case 4: /* View Logs */
        recovery_log_load(g_s);
        g_view = REC_VIEW_LOGS;
        rebuild();
        break;
    }
}

static void
confirm_ok_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    PLAYOS_LOG_I("recovery", "factory reset requested");
    playos_trusted_factory_reset(-1, 1, 1, 1, 1, 1);
}

static void
confirm_cancel_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    g_view = REC_VIEW_MENU;
    rebuild();
}

static void
log_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);

    snprintf(g_s->recovery_log_path, sizeof(g_s->recovery_log_path),
             "/data/log/%s", g_s->recovery_log_files[idx]);
    g_view = REC_VIEW_CONTENT;
    rebuild();
}

static void
logs_back_cb(lv_event_t *e)
{
    uint32_t code = lv_event_get_code(e);

    if (code == LV_EVENT_CLICKED ||
        (code == LV_EVENT_KEY && lv_event_get_key(e) == LV_KEY_ESC)) {
        g_view = REC_VIEW_MENU;
        rebuild();
    }
}

static void
content_back_cb(lv_event_t *e)
{
    uint32_t code = lv_event_get_code(e);

    if (code == LV_EVENT_CLICKED ||
        (code == LV_EVENT_KEY && lv_event_get_key(e) == LV_KEY_ESC)) {
        g_view = REC_VIEW_LOGS;
        rebuild();
    }
}

/* ── Screen builder ────────────────────────────────────────────────────── */

void
lv_screen_recovery_create(struct playos_shell *s, lv_group_t *group)
{
    g_s = s;
    g_group = group;
    g_view = REC_VIEW_MENU;

    lv_obj_add_style(lv_screen_active(), playos_theme_styles()->screen, 0);
    rebuild();

    PLAYOS_LOG_I("shell", "LVGL recovery: screen built");
}

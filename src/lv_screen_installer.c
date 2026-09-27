/*
 * playos-shell/src/lv_screen_installer.c — Sprint 18 T10: the converted
 * installer front-end.
 *
 * Views mirror the raylib screen: the disk picker, the destructive confirm
 * (hold A for three seconds), the worker's progress bar, and the success /
 * error cards. The trusted actions reuse installer_confirm_start() exported
 * from screen_installer.c; progress events keep arriving through the main
 * loop's IPC pump, so this module only renders the state.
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

#define INSTALLER_HOLD_SECONDS 3.0

static struct playos_shell *g_s;
static lv_group_t          *g_group;
static lv_timer_t          *g_timer;

static lv_obj_t *g_hold_bar;
static double    g_hold_start;   /* s->elapsed_time when A went down, or 0 */

static int g_last_stage   = -1;
static int g_last_confirm = -1;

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

/* ── Handlers ──────────────────────────────────────────────────────────── */

static void rebuild(void);

static void
row_pick_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);

    g_s->installer_cursor = (int)idx;
    g_s->installer_confirm = true;
    rebuild();
}

static void
back_to_settings_cb(lv_event_t *e)
{
    uint32_t code = lv_event_get_code(e);

    if (code == LV_EVENT_CLICKED ||
        (code == LV_EVENT_KEY && lv_event_get_key(e) == LV_KEY_ESC))
        shell_switch_screen(g_s, SCREEN_SETTINGS);
}

static void
confirm_cancel_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    g_s->installer_confirm = false;
    g_hold_start = 0.0;
    rebuild();
}

static void
confirm_hold_down_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_PRESSED && g_hold_start == 0.0)
        g_hold_start = g_s->elapsed_time;
}

static void
confirm_hold_up_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RELEASED)
        g_hold_start = 0.0;
}

static void
complete_reboot_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (g_s->elapsed_time - g_s->install_stage_since < INSTALL_CARD_HOLD_OFF)
        return;

    PLAYOS_LOG_I("shell", "installer: reboot requested from the card");
    (void)playos_trusted_reboot(-1);
    shell_set_toast(g_s, "Rebooting...");
}

static void
card_back_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (g_s->elapsed_time - g_s->install_stage_since < INSTALL_CARD_HOLD_OFF)
        return;

    g_s->install_stage = SHELL_INSTALL_IDLE;
    PLAYOS_LOG_I("shell", "installer: back to the picker");
    screen_installer_enter(g_s);
    rebuild();
}

/* ── View builders ─────────────────────────────────────────────────────── */

static void
build_picker(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "Install PlayOS");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.05f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    lv_obj_t *sub = lv_label_create(scr);

    lv_label_set_text(sub, "Choose the internal disk PlayOS will be installed to.");
    lv_obj_set_width(sub, lv_pct(90));
    lv_obj_set_pos(sub, lv_pct(5), sh(0.13f));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(sub, st->text_secondary, 0);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_20, 0);

    lv_obj_t *warn = lv_label_create(scr);

    lv_label_set_text(warn, "Existing data on the chosen disk will be destroyed.");
    lv_obj_set_width(warn, lv_pct(90));
    lv_obj_set_pos(warn, lv_pct(5), sh(0.18f));
    lv_obj_set_style_text_align(warn, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(warn, lv_color_hex(0xE5484D), 0);
    lv_obj_set_style_text_font(warn, &lv_font_montserrat_14, 0);

    if (g_s->installer_count <= 0) {
        lv_obj_t *empty = lv_label_create(scr);

        lv_label_set_text(empty, "No suitable internal disk found.");
        lv_obj_set_width(empty, lv_pct(100));
        lv_obj_align(empty, LV_ALIGN_CENTER, 0, -sh(0.02f));
        lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(0xE5484D), 0);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_24, 0);
    } else {
        int y = sh(0.26f);
        int row_h = sh(0.075f);

        for (int i = 0; i < g_s->installer_count; i++) {
            lv_obj_t *row = lv_button_create(scr);

            lv_obj_set_size(row, lv_pct(64), row_h);
            lv_obj_set_pos(row, lv_pct(18), y);
            lv_obj_add_style(row, st->surface, 0);
            lv_obj_add_style(row, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

            lv_obj_t *lbl = lv_label_create(row);

            lv_label_set_text_fmt(lbl, "%s  %s", g_s->installer_path[i],
                                  g_s->installer_label[i]);
            lv_obj_center(lbl);
            lv_obj_set_style_text_font(row, &lv_font_montserrat_20, 0);
            lv_obj_add_event_cb(row, row_pick_cb, LV_EVENT_CLICKED,
                                (void *)(uintptr_t)i);
            lv_obj_add_event_cb(row, back_to_settings_cb, LV_EVENT_KEY, NULL);

            lv_group_add_obj(g_group, row);
            y += row_h + sh(0.02f);
        }
    }

    lv_obj_t *back = lv_button_create(scr);
    lv_obj_t *back_lbl = lv_label_create(back);

    lv_label_set_text(back_lbl, "Back");
    lv_obj_set_width(back_lbl, lv_pct(100));
    lv_obj_set_style_text_align(back_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(back_lbl);
    lv_obj_set_size(back, lv_pct(20), sh(0.055f));
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -sh(0.06f));
    lv_obj_add_style(back, st->surface, 0);
    lv_obj_add_style(back, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(back, back_to_settings_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(back, back_to_settings_cb, LV_EVENT_KEY, NULL);
    lv_group_add_obj(g_group, back);

    if (g_s->installer_count > 0)
        lv_group_focus_obj(lv_obj_get_child(scr, 3));
    else
        lv_group_focus_obj(back);
}

static void
build_confirm(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);
    g_hold_start = 0.0;

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text_fmt(title, "Install to %s?",
                          g_s->installer_path[g_s->installer_cursor]);
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.24f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    lv_obj_t *warn = lv_label_create(scr);

    lv_label_set_text(warn, "This erases ALL DATA on that disk.");
    lv_obj_set_width(warn, lv_pct(100));
    lv_obj_set_pos(warn, 0, sh(0.34f));
    lv_obj_set_style_text_align(warn, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(warn, lv_color_hex(0xE5484D), 0);
    lv_obj_set_style_text_font(warn, &lv_font_montserrat_20, 0);

    /* Hold progress bar. */
    g_hold_bar = lv_bar_create(scr);

    lv_obj_set_size(g_hold_bar, lv_pct(45), sh(0.028f));
    lv_obj_align(g_hold_bar, LV_ALIGN_CENTER, 0, -sh(0.02f));
    lv_obj_add_style(g_hold_bar, st->panel, 0);
    lv_obj_set_style_bg_color(g_hold_bar, playos_theme_get()->accent,
                              LV_PART_INDICATOR);
    lv_bar_set_value(g_hold_bar, 0, LV_ANIM_OFF);

    lv_obj_t *prompt = lv_label_create(scr);

    lv_label_set_text(prompt, "Hold A to erase and install");
    lv_obj_set_width(prompt, lv_pct(100));
    lv_obj_set_pos(prompt, 0, sh(0.55f));
    lv_obj_set_style_text_align(prompt, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(prompt, st->text_secondary, 0);
    lv_obj_set_style_text_font(prompt, &lv_font_montserrat_20, 0);

    /* The focusable target that receives the held A. */
    lv_obj_t *hold = lv_button_create(scr);

    lv_obj_set_size(hold, lv_pct(45), sh(0.075f));
    lv_obj_align(hold, LV_ALIGN_CENTER, 0, sh(0.10f));
    lv_obj_add_style(hold, st->button, 0);
    lv_obj_add_style(hold, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

    lv_obj_t *hold_lbl = lv_label_create(hold);

    lv_label_set_text(hold_lbl, "Confirm");
    lv_obj_center(hold_lbl);
    lv_obj_add_event_cb(hold, confirm_hold_down_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(hold, confirm_hold_up_cb, LV_EVENT_RELEASED, NULL);

    lv_obj_t *cancel = lv_button_create(scr);
    lv_obj_t *cancel_lbl = lv_label_create(cancel);

    lv_label_set_text(cancel_lbl, "Cancel");
    lv_obj_set_width(cancel_lbl, lv_pct(100));
    lv_obj_set_style_text_align(cancel_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(cancel_lbl);
    lv_obj_set_size(cancel, lv_pct(20), sh(0.055f));
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, -sh(0.06f));
    lv_obj_add_style(cancel, st->surface, 0);
    lv_obj_add_style(cancel, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(cancel, confirm_cancel_cb, LV_EVENT_CLICKED, NULL);

    lv_group_add_obj(g_group, hold);
    lv_group_add_obj(g_group, cancel);
    lv_group_focus_obj(hold);
}

static void
build_stage(void)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *scr = lv_screen_active();

    lv_obj_clean(scr);
    lv_group_remove_all_objs(g_group);
    g_hold_bar = NULL;

    const char *title;
    int is_complete = (g_s->install_stage == SHELL_INSTALL_COMPLETE);
    int is_error    = (g_s->install_stage == SHELL_INSTALL_ERROR);

    if (is_complete)
        title = "Installation complete";
    else if (is_error)
        title = "Installation failed";
    else
        title = "Installing PlayOS";

    lv_obj_t *title_lbl = lv_label_create(scr);

    lv_label_set_text(title_lbl, title);
    lv_obj_set_width(title_lbl, lv_pct(100));
    lv_obj_set_pos(title_lbl, 0, sh(0.06f));
    lv_obj_set_style_text_align(title_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title_lbl, &lv_font_montserrat_40, 0);

    /* Progress bar (full on complete). */
    lv_obj_t *bar = lv_bar_create(scr);

    lv_obj_set_size(bar, lv_pct(60), sh(0.028f));
    lv_obj_align(bar, LV_ALIGN_CENTER, 0, sh(0.08f));
    lv_obj_add_style(bar, st->panel, 0);
    lv_obj_set_style_bg_color(bar, playos_theme_get()->accent,
                              LV_PART_INDICATOR);

    int pct = is_complete ? 100 : g_s->install_percent;

    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    lv_bar_set_value(bar, pct, LV_ANIM_OFF);

    if (is_error) {
        lv_obj_t *err = lv_label_create(scr);

        lv_label_set_text(err, g_s->install_error);
        lv_obj_set_width(err, lv_pct(90));
        lv_obj_align(err, LV_ALIGN_CENTER, 0, -sh(0.04f));
        lv_obj_set_style_text_align(err, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(err, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(err, lv_color_hex(0xE5484D), 0);
        lv_obj_set_style_text_font(err, &lv_font_montserrat_20, 0);

        lv_obj_t *back = lv_button_create(scr);
        lv_obj_t *back_lbl = lv_label_create(back);

        lv_label_set_text(back_lbl, "Back to the disk picker");
        lv_obj_set_size(back, lv_pct(40), sh(0.06f));
        lv_obj_align(back, LV_ALIGN_CENTER, 0, sh(0.12f));
        lv_obj_add_style(back, st->surface, 0);
        lv_obj_add_style(back, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(back, card_back_cb, LV_EVENT_CLICKED, NULL);
        lv_group_add_obj(g_group, back);
        lv_group_focus_obj(back);
        return;
    }

    if (is_complete) {
        lv_obj_t *ok = lv_label_create(scr);

        lv_label_set_text(ok, "Installation successful");
        lv_obj_set_width(ok, lv_pct(100));
        lv_obj_align(ok, LV_ALIGN_CENTER, 0, -sh(0.08f));
        lv_obj_set_style_text_align(ok, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(ok, lv_color_hex(0x4ADE80), 0);
        lv_obj_set_style_text_font(ok, &lv_font_montserrat_28, 0);

        lv_obj_t *msg = lv_label_create(scr);

        lv_label_set_text(msg, "Remove the USB stick, then reboot to start it.");
        lv_obj_set_width(msg, lv_pct(100));
        lv_obj_align(msg, LV_ALIGN_CENTER, 0, -sh(0.02f));
        lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_style(msg, st->text_secondary, 0);
        lv_obj_set_style_text_font(msg, &lv_font_montserrat_20, 0);

        lv_obj_t *reboot = lv_button_create(scr);
        lv_obj_t *reboot_lbl = lv_label_create(reboot);

        lv_label_set_text(reboot_lbl, "Reboot now");
        lv_obj_set_width(reboot_lbl, lv_pct(100));
        lv_obj_set_style_text_align(reboot_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(reboot_lbl);
        lv_obj_set_size(reboot, lv_pct(30), sh(0.06f));
        lv_obj_align(reboot, LV_ALIGN_CENTER, 0, sh(0.08f));
        lv_obj_add_style(reboot, st->button, 0);
        lv_obj_add_style(reboot, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(reboot, complete_reboot_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *stay = lv_button_create(scr);
        lv_obj_t *stay_lbl = lv_label_create(stay);

        lv_label_set_text(stay_lbl, "Stay in the live session");
        lv_obj_set_width(stay_lbl, lv_pct(100));
        lv_obj_set_style_text_align(stay_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(stay_lbl);
        lv_obj_set_size(stay, lv_pct(40), sh(0.055f));
        lv_obj_align(stay, LV_ALIGN_CENTER, 0, sh(0.16f));
        lv_obj_add_style(stay, st->surface, 0);
        lv_obj_add_style(stay, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(stay, card_back_cb, LV_EVENT_CLICKED, NULL);

        lv_group_add_obj(g_group, reboot);
        lv_group_add_obj(g_group, stay);
        lv_group_focus_obj(reboot);
        return;
    }

    /* Progress: step line + step name. */
    lv_obj_t *step = lv_label_create(scr);

    lv_label_set_text_fmt(step, "Step %d of %d   %d%%",
                          g_s->install_step + 1,
                          g_s->install_count > 0 ? g_s->install_count : 8,
                          pct);
    lv_obj_set_width(step, lv_pct(100));
    lv_obj_align(step, LV_ALIGN_CENTER, 0, sh(0.02f));
    lv_obj_set_style_text_align(step, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(step, &lv_font_montserrat_20, 0);

    lv_obj_t *name = lv_label_create(scr);

    lv_label_set_text(name, g_s->install_step_name);
    lv_obj_set_width(name, lv_pct(90));
    lv_obj_align(name, LV_ALIGN_CENTER, 0, sh(0.14f));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(name, &lv_font_montserrat_20, 0);

    lv_obj_t *hint = lv_label_create(scr);

    lv_label_set_text(hint, "Do not remove the USB stick");
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -sh(0.05f));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(hint, st->text_secondary, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
}

static void
rebuild(void)
{
    switch (g_s->install_stage) {
    case SHELL_INSTALL_COMPLETE:
    case SHELL_INSTALL_ERROR:
    case SHELL_INSTALL_PROGRESS:
        build_stage();
        break;
    default:
        if (g_s->installer_confirm)
            build_confirm();
        else
            build_picker();
        break;
    }

    g_last_stage   = g_s->install_stage;
    g_last_confirm = g_s->installer_confirm;
}

/* ── Refresh timer ─────────────────────────────────────────────────────── */

static void
installer_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    /* The timer outlives screen switches; it must not touch widgets that
     * belong to a screen that is no longer visible. */
    if (!g_s || g_s->current_screen != SCREEN_INSTALLER)
        return;

    /* Stage/confirm transitions rebuild the view. */
    if (g_s->install_stage != g_last_stage ||
        g_s->installer_confirm != g_last_confirm) {
        rebuild();
        return;
    }

    /* Hold-to-confirm progress. */
    if (g_s->installer_confirm && g_hold_bar) {
        double progress = 0.0;

        if (g_hold_start > 0.0) {
            progress = (g_s->elapsed_time - g_hold_start) /
                       INSTALLER_HOLD_SECONDS;
            if (progress > 1.0)
                progress = 1.0;
            if (progress >= 1.0) {
                g_hold_start = 0.0;
                installer_confirm_start(g_s);
                return;
            }
        }
        lv_bar_set_value(g_hold_bar, (int)(progress * 100.0), LV_ANIM_OFF);
    }
}

/* ── Screen builder ────────────────────────────────────────────────────── */

void
lv_screen_installer_create(struct playos_shell *s, lv_group_t *group)
{
    g_s = s;
    g_group = group;
    g_hold_start = 0.0;
    g_hold_bar = NULL;   /* re-entry: the old bar was freed with the screen */
    g_last_stage = -1;
    g_last_confirm = -1;

    lv_obj_add_style(lv_screen_active(), playos_theme_styles()->screen, 0);
    rebuild();

    if (!g_timer)
        g_timer = lv_timer_create(installer_timer_cb, 50, NULL);
    lv_timer_resume(g_timer);

    PLAYOS_LOG_I("shell", "LVGL installer: screen built");
}

/*
 * playos-shell/src/lv_screen_library.c — Sprint 18 T6: the converted Library.
 *
 * A scrolling, focusable list of installed games: one row per game with its
 * PNG icon (decoded by LVGL's bundled lodepng), display name and version.
 * The game data arrays are the same ones screen_library_enter() fills — this
 * module is presentation only. A selects through shell_switch_screen() into
 * Game Detail; B returns Home.
 *
 * SPDX-License-Identifier: MIT
 */

#include "lv_screens.h"

#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "theme.h"
#include "playos/playos_storage.h"
#include "playos/playos_logging.h"

#define LIB_MAX_ROWS 64

static struct playos_shell *g_s;

/* Icon paths must outlive the lv_image objects (LVGL references the path
 * string for its image cache). */
static char g_icon_paths[LIB_MAX_ROWS][640];

static int
sh(float frac)
{
    return (int)((float)g_s->output_height * frac);
}

static void
back_key_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY)
        return;
    if (lv_event_get_key(e) != LV_KEY_ESC)
        return;

    shell_switch_screen(g_s, SCREEN_HOME);
}

static void
row_click_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);

    g_s->selected_game_index = (int)idx;
    PLAYOS_LOG_I("shell", "LVGL library: %s selected",
                 g_s->game_names[idx][0] ? g_s->game_names[idx]
                                         : g_s->game_ids[idx]);
    shell_switch_screen(g_s, SCREEN_GAME_DETAIL);
}

static void
back_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED)
        shell_switch_screen(g_s, SCREEN_HOME);
}

void
lv_screen_library_create(struct playos_shell *s, lv_group_t *group)
{
    const struct playos_theme_styles *ts = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();
    char      line[96];

    g_s = s;

    lv_obj_add_style(scr, ts->screen, 0);

    /* ── Header ── */
    lv_obj_t *header = lv_label_create(scr);

    lv_label_set_text(header, "Library");
    lv_obj_set_width(header, lv_pct(100));
    lv_obj_set_pos(header, 0, sh(0.012f));
    lv_obj_set_style_text_align(header, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(header, &lv_font_montserrat_40, 0);

    snprintf(line, sizeof(line), "%d game(s) installed", s->game_count);
    lv_obj_t *count = lv_label_create(scr);

    lv_label_set_text(count, line);
    lv_obj_set_width(count, lv_pct(100));
    lv_obj_set_pos(count, 0, sh(0.072f));
    lv_obj_set_style_text_align(count, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(count, ts->text_secondary, 0);
    lv_obj_set_style_text_font(count, &lv_font_montserrat_20, 0);

    lv_group_remove_all_objs(group);

    /* ── Empty state ── */
    if (s->game_count == 0) {
        lv_obj_t *empty1 = lv_label_create(scr);
        lv_obj_t *empty2 = lv_label_create(scr);

        lv_label_set_text(empty1, "No games installed.");
        lv_obj_set_width(empty1, lv_pct(100));
        lv_obj_align(empty1, LV_ALIGN_CENTER, 0, -sh(0.03f));
        lv_obj_set_style_text_align(empty1, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(empty1, &lv_font_montserrat_24, 0);

        lv_label_set_text(empty2, "Place game directories in /data/games/");
        lv_obj_set_width(empty2, lv_pct(100));
        lv_obj_align(empty2, LV_ALIGN_CENTER, 0, sh(0.03f));
        lv_obj_set_style_text_align(empty2, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_style(empty2, ts->text_secondary, 0);
        lv_obj_set_style_text_font(empty2, &lv_font_montserrat_14, 0);

        /* One focusable row so B can still leave the empty state. */
        lv_obj_t *back = lv_button_create(scr);

        lv_obj_set_size(back, lv_pct(30), sh(0.06f));
        lv_obj_align(back, LV_ALIGN_CENTER, 0, sh(0.12f));
        lv_obj_add_style(back, ts->surface, 0);
        lv_obj_add_style(back, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

        lv_obj_t *back_lbl = lv_label_create(back);

        lv_label_set_text(back_lbl, "Back");
        lv_obj_center(back_lbl);
        lv_obj_add_event_cb(back, back_row_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_add_event_cb(back, back_key_cb, LV_EVENT_KEY, NULL);
        lv_group_add_obj(group, back);
        lv_group_focus_obj(back);

        PLAYOS_LOG_I("shell", "LVGL library: screen built (empty)");
        return;
    }

    /* ── Scrolling list ── */
    const char *games_path = playos_storage_get_games_path();
    int list_x = sh(0.06f);
    int list_y = sh(0.11f);
    int list_w = g_s->output_width - 2 * list_x;
    int list_h = g_s->output_height - list_y - sh(0.09f);

    lv_obj_t *list = lv_obj_create(scr);

    lv_obj_set_size(list, list_w, list_h);
    lv_obj_set_pos(list, list_x, list_y);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, sh(0.012f), 0);

    int row_h = sh(0.085f);
    int icon_sz = sh(0.06f);

    for (int i = 0; i < s->game_count; i++) {
        lv_obj_t *row = lv_button_create(list);

        lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_height(row, row_h);
        lv_obj_add_style(row, ts->surface, 0);
        lv_obj_add_style(row, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(row, row_click_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        lv_obj_add_event_cb(row, back_key_cb, LV_EVENT_KEY, NULL);

        /* Icon (PNG via lodepng) or a "?" placeholder. */
        if (s->game_has_icon[i] && games_path) {
            snprintf(g_icon_paths[i], sizeof(g_icon_paths[i]),
                     "%s/%s/assets/icon.png", games_path, s->game_ids[i]);

            lv_obj_t *icon = lv_image_create(row);

            lv_image_set_src(icon, g_icon_paths[i]);
            lv_obj_set_size(icon, icon_sz, icon_sz);
            lv_obj_align(icon, LV_ALIGN_LEFT_MID, sh(0.015f), 0);
        } else {
            lv_obj_t *ph = lv_obj_create(row);

            lv_obj_set_size(ph, icon_sz, icon_sz);
            lv_obj_align(ph, LV_ALIGN_LEFT_MID, sh(0.015f), 0);
            lv_obj_set_style_bg_color(ph, playos_theme_get()->panel, 0);
            lv_obj_set_style_bg_opa(ph, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(ph, 0, 0);

            lv_obj_t *q = lv_label_create(ph);

            lv_label_set_text(q, "?");
            lv_obj_center(q);
            lv_obj_set_style_text_font(q, &lv_font_montserrat_28, 0);
        }

        /* Name + version. */
        const char *name = s->game_names[i][0] ? s->game_names[i]
                                               : s->game_ids[i];

        lv_obj_t *name_lbl = lv_label_create(row);

        lv_label_set_text(name_lbl, name);
        lv_obj_align(name_lbl, LV_ALIGN_LEFT_MID, sh(0.10f), 0);
        lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_24, 0);

        lv_obj_t *ver_lbl = lv_label_create(row);

        lv_label_set_text_fmt(ver_lbl, "v%s", s->game_versions[i]);
        lv_obj_align(ver_lbl, LV_ALIGN_RIGHT_MID, -sh(0.03f), 0);
        lv_obj_add_style(ver_lbl, ts->text_secondary, 0);
        lv_obj_set_style_text_font(ver_lbl, &lv_font_montserrat_14, 0);

        lv_group_add_obj(group, row);
    }

    lv_group_focus_obj(lv_obj_get_child(list, 0));

    PLAYOS_LOG_I("shell", "LVGL library: screen built (%d games)",
                 s->game_count);
}

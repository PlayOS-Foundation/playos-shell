/*
 * playos-shell/src/lv_screen_home.c — Sprint 18 T4 + concept dashboard.
 *
 * Replaces screen_home_draw/update when the LVGL shell is active. Layout
 * follows the blue dashboard concept (2026-09-27): a left sidebar with the
 * main destinations, two large featured cards for the first installed games,
 * and a bottom shelf of game tiles plus a dashed "store coming" tile.
 *
 * Layout is fraction-of-screen (never hardcoded pixels), themed through the
 * T3 style bundle, and navigated by the keypad indev (d-pad = focus, A =
 * enter). Screen changes go through shell_switch_screen() so the raylib
 * state machine stays exactly as it is.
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

#define SHELF_MAX 5

static struct playos_shell *g_s;

static int
sh(float frac)
{
    return (int)((float)g_s->output_height * frac);
}

static int
sw(float frac)
{
    return (int)((float)g_s->output_width * frac);
}

static void
open_game(int index)
{
    if (index < 0 || index >= g_s->game_count)
        return;

    g_s->selected_game_index = index;
    shell_switch_screen(g_s, SCREEN_GAME_DETAIL);
}

static void
sidebar_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t target = (uintptr_t)lv_event_get_user_data(e);

    if (target == SCREEN_HOME)
        return;   /* already home */

    shell_switch_screen(g_s, (enum playos_screen)target);
}

static void
feature_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t index = (uintptr_t)lv_event_get_user_data(e);

    if (index < (uintptr_t)g_s->game_count)
        open_game((int)index);
    else
        shell_switch_screen(g_s, SCREEN_SETTINGS);   /* "add games" card */
}

static void
tile_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t index = (uintptr_t)lv_event_get_user_data(e);

    if (index < (uintptr_t)g_s->game_count)
        open_game((int)index);
    else
        PLAYOS_LOG_I("shell", "LVGL home: store tile pressed (not live)");
}

/* Icon with a "?" placeholder when the game has no PNG icon. */
static lv_obj_t *
make_icon(lv_obj_t *parent, const char *path, int size)
{
    if (path) {
        lv_obj_t *icon = lv_image_create(parent);

        lv_image_set_src(icon, path);
        lv_obj_set_size(icon, size, size);
        return icon;
    }

    lv_obj_t *ph = lv_obj_create(parent);

    lv_obj_set_size(ph, size, size);
    lv_obj_set_style_bg_color(ph, playos_theme_get()->panel, 0);
    lv_obj_set_style_bg_opa(ph, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ph, 0, 0);
    lv_obj_set_style_radius(ph, 0, 0);

    lv_obj_t *q = lv_label_create(ph);

    lv_label_set_text(q, "?");
    lv_obj_center(q);
    lv_obj_set_style_text_font(q, &lv_font_montserrat_28, 0);

    return ph;
}

static lv_obj_t *
add_sidebar_button(lv_obj_t *parent, lv_group_t *group, const char *label,
                   enum playos_screen target, int focus_first)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_t *lbl = lv_label_create(btn);

    lv_label_set_text(lbl, label);
    lv_obj_set_width(lbl, lv_pct(100));
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(lbl);

    lv_obj_set_size(btn, lv_pct(100), sh(0.055f));
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, 0, 0);
    lv_obj_set_style_text_font(btn, &lv_font_montserrat_20, 0);
    lv_obj_add_style(btn, playos_theme_styles()->focus,
                     LV_PART_MAIN | LV_STATE_FOCUSED);

    lv_obj_add_event_cb(btn, sidebar_cb, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)target);
    lv_group_add_obj(group, btn);
    if (focus_first)
        lv_group_focus_obj(btn);

    return btn;
}

void
lv_screen_home_create(struct playos_shell *s, lv_group_t *group)
{
    const struct playos_theme_styles *ts = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();
    const char *games_path = playos_storage_get_games_path();

    g_s = s;

    /* Game discovery normally runs when the Library screen is entered; run it
     * here so the dashboard shows the installed set without visiting Library
     * first. */
    screen_library_enter(s);

    lv_obj_add_style(scr, ts->screen, 0);
    lv_group_remove_all_objs(group);

    /* ── Sidebar ── */
    lv_obj_t *side = lv_obj_create(scr);

    lv_obj_set_size(side, sw(0.16f), lv_pct(100));
    lv_obj_set_pos(side, 0, 0);
    lv_obj_set_style_bg_color(side, playos_theme_get()->panel, 0);
    lv_obj_set_style_bg_opa(side, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(side, 0, 0);
    lv_obj_set_style_radius(side, 0, 0);
    lv_obj_set_style_pad_all(side, 0, 0);

    lv_obj_t *wordmark = lv_label_create(side);

    lv_label_set_text(wordmark, "PlayOS");
    lv_obj_set_width(wordmark, lv_pct(100));
    lv_obj_set_pos(wordmark, 0, sh(0.03f));
    lv_obj_set_style_text_align(wordmark, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(wordmark, &lv_font_montserrat_24, 0);

    lv_obj_t *menu = lv_obj_create(side);

    lv_obj_set_size(menu, lv_pct(100), sh(0.22f));
    lv_obj_set_pos(menu, 0, sh(0.12f));
    lv_obj_set_flex_flow(menu, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(menu, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(menu, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(menu, 0, 0);
    lv_obj_set_style_pad_all(menu, 0, 0);

    add_sidebar_button(menu, group, "Home", SCREEN_HOME, 1);
    add_sidebar_button(menu, group, "Library", SCREEN_LIBRARY, 0);
    add_sidebar_button(menu, group, "Settings", SCREEN_SETTINGS, 0);

    /* ── Main column ── */
    lv_obj_t *main = lv_obj_create(scr);

    lv_obj_set_size(main, sw(0.84f), lv_pct(100));
    lv_obj_set_pos(main, sw(0.16f), 0);
    lv_obj_set_style_bg_opa(main, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(main, 0, 0);
    lv_obj_set_style_pad_all(main, 0, 0);

    lv_obj_t *title = lv_label_create(main);

    lv_label_set_text(title, "Home");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, sh(0.025f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);

    /* ── Featured cards ── */
    int card_w = sw(0.40f);
    int card_h = sh(0.38f);
    int card_y = sh(0.11f);

    if (s->game_count == 0) {
        lv_obj_t *empty = lv_button_create(main);

        lv_obj_set_size(empty, sw(0.82f), card_h);
        lv_obj_set_pos(empty, sw(0.02f), card_y);
        lv_obj_add_style(empty, ts->surface, 0);
        lv_obj_add_style(empty, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

        lv_obj_t *e1 = lv_label_create(empty);

        lv_label_set_text(e1, "No games installed.");
        lv_obj_set_width(e1, lv_pct(100));
        lv_obj_set_style_text_align(e1, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(e1, LV_ALIGN_CENTER, 0, -sh(0.02f));
        lv_obj_set_style_text_font(e1, &lv_font_montserrat_24, 0);

        lv_obj_t *e2 = lv_label_create(empty);

        lv_label_set_text(e2, "Place game directories in /data/games/");
        lv_obj_set_width(e2, lv_pct(100));
        lv_obj_set_style_text_align(e2, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_style(e2, ts->text_secondary, 0);
        lv_obj_align(e2, LV_ALIGN_CENTER, 0, sh(0.03f));
        lv_obj_set_style_text_font(e2, &lv_font_montserrat_14, 0);

        lv_group_add_obj(group, empty);
        lv_group_focus_obj(empty);
    } else {
        for (int i = 0; i < 2; i++) {
            lv_obj_t *card = lv_button_create(main);

            lv_obj_set_size(card, card_w, card_h);
            lv_obj_set_pos(card, sw(0.02f) + i * (card_w + sw(0.02f)),
                           card_y);
            lv_obj_add_style(card, ts->surface, 0);
            lv_obj_add_style(card, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

            if (i < s->game_count) {
                char icon_path[640];

                snprintf(icon_path, sizeof(icon_path), "%s/%s/assets/icon.png",
                         games_path ? games_path : "", s->game_ids[i]);

                int icon_sz = sh(0.10f);
                lv_obj_t *icon = make_icon(card,
                                           s->game_has_icon[i] ? icon_path
                                                               : NULL,
                                           icon_sz);

                lv_obj_align(icon, LV_ALIGN_TOP_LEFT, sw(0.015f), sh(0.02f));

                lv_obj_t *name = lv_label_create(card);

                lv_label_set_text(name, s->game_names[i][0]
                                         ? s->game_names[i] : s->game_ids[i]);
                lv_obj_align(name, LV_ALIGN_TOP_LEFT,
                             sw(0.015f) + icon_sz + sw(0.015f), sh(0.02f));
                lv_obj_set_style_text_font(name, &lv_font_montserrat_24, 0);

                lv_obj_t *ver = lv_label_create(card);

                lv_label_set_text_fmt(ver, "v%s", s->game_versions[i]);
                lv_obj_align(ver, LV_ALIGN_TOP_LEFT,
                             sw(0.015f) + icon_sz + sw(0.015f),
                             sh(0.02f) + sh(0.05f));
                lv_obj_add_style(ver, ts->text_secondary, 0);
                lv_obj_set_style_text_font(ver, &lv_font_montserrat_14, 0);

                if (s->game_descriptions[i][0]) {
                    lv_obj_t *desc = lv_label_create(card);

                    lv_label_set_text(desc, s->game_descriptions[i]);
                    lv_obj_set_width(desc, card_w - 2 * sw(0.015f));
                    lv_obj_align(desc, LV_ALIGN_BOTTOM_LEFT, sw(0.015f),
                                 -sh(0.015f));
                    lv_label_set_long_mode(desc, LV_LABEL_LONG_WRAP);
                    lv_obj_add_style(desc, ts->text_secondary, 0);
                    lv_obj_set_style_text_font(desc, &lv_font_montserrat_14, 0);
                }

                lv_obj_add_event_cb(card, feature_cb, LV_EVENT_CLICKED,
                                    (void *)(uintptr_t)i);
                lv_group_add_obj(group, card);
            } else {
                /* Second slot when only one game exists: point at Settings. */
                lv_obj_t *add_lbl = lv_label_create(card);

                lv_label_set_text(add_lbl, "Add more games");
                lv_obj_set_width(add_lbl, lv_pct(100));
                lv_obj_set_style_text_align(add_lbl, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_align(add_lbl, LV_ALIGN_CENTER, 0, -sh(0.01f));
                lv_obj_set_style_text_font(add_lbl, &lv_font_montserrat_24, 0);

                lv_obj_t *hint = lv_label_create(card);

                lv_label_set_text(hint, "Open Settings");
                lv_obj_set_width(hint, lv_pct(100));
                lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_add_style(hint, ts->text_secondary, 0);
                lv_obj_align(hint, LV_ALIGN_CENTER, 0, sh(0.03f));
                lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);

                lv_obj_add_event_cb(card, feature_cb, LV_EVENT_CLICKED,
                                    (void *)(uintptr_t)i);
                lv_group_add_obj(group, card);
            }
        }
    }

    /* ── Shelf ── */
    lv_obj_t *shelf_title = lv_label_create(main);

    lv_label_set_text(shelf_title, "Your games");
    lv_obj_set_width(shelf_title, lv_pct(100));
    lv_obj_set_pos(shelf_title, 0, sh(0.52f));
    lv_obj_set_style_text_align(shelf_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(shelf_title, ts->text_secondary, 0);
    lv_obj_set_style_text_font(shelf_title, &lv_font_montserrat_20, 0);

    lv_obj_t *shelf = lv_obj_create(main);

    lv_obj_set_size(shelf, lv_pct(96), sh(0.30f));
    lv_obj_align(shelf, LV_ALIGN_TOP_MID, 0, sh(0.58f));
    lv_obj_set_flex_flow(shelf, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(shelf, LV_FLEX_ALIGN_SPACE_EVENLY,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(shelf, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(shelf, 0, 0);
    lv_obj_set_style_pad_all(shelf, 0, 0);

    int tile_w = sw(0.155f);
    int shown = (s->game_count < SHELF_MAX) ? s->game_count : SHELF_MAX;

    for (int i = 0; i < shown; i++) {
        lv_obj_t *tile = lv_button_create(shelf);

        lv_obj_set_size(tile, tile_w, lv_pct(100));
        lv_obj_add_style(tile, ts->surface, 0);
        lv_obj_add_style(tile, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

        char icon_path[640];

        snprintf(icon_path, sizeof(icon_path), "%s/%s/assets/icon.png",
                 games_path ? games_path : "", s->game_ids[i]);

        lv_obj_t *icon = make_icon(tile, s->game_has_icon[i] ? icon_path : NULL,
                                   tile_w - 2 * sw(0.01f));

        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, sh(0.015f));

        lv_obj_t *name = lv_label_create(tile);

        lv_label_set_text(name, s->game_names[i][0] ? s->game_names[i]
                                                    : s->game_ids[i]);
        lv_obj_set_width(name, tile_w - 2 * sw(0.008f));
        lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, -sh(0.015f));
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);

        lv_obj_add_event_cb(tile, tile_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        lv_group_add_obj(group, tile);
    }

    /* Dashed "store coming" tile. */
    lv_obj_t *store = lv_button_create(shelf);
    lv_obj_t *plus = lv_label_create(store);
    lv_obj_t *store_lbl = lv_label_create(store);

    lv_label_set_text(plus, "+");
    lv_obj_set_style_text_font(plus, &lv_font_montserrat_40, 0);
    lv_obj_align(plus, LV_ALIGN_CENTER, 0, -sh(0.03f));

    lv_label_set_text(store_lbl, "Store coming");
    lv_obj_set_style_text_font(store_lbl, &lv_font_montserrat_14, 0);
    lv_obj_add_style(store_lbl, ts->text_secondary, 0);
    lv_obj_align(store_lbl, LV_ALIGN_CENTER, 0, sh(0.04f));

    lv_obj_set_size(store, tile_w, lv_pct(100));
    lv_obj_set_style_bg_opa(store, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(store, 2, 0);
    lv_obj_set_style_border_color(store, lv_color_hex(0x9FB1DC), 0);
    lv_obj_set_style_border_opa(store, LV_OPA_70, 0);
    lv_obj_set_style_radius(store, 0, 0);
    lv_obj_add_style(store, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

    lv_obj_add_event_cb(store, tile_cb, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)-1);
    lv_group_add_obj(group, store);

    /* ── Hint ── */
    lv_obj_t *hint = lv_label_create(main);

    lv_label_set_text(hint, "[D-Pad] Navigate    [A] Select");
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_set_pos(hint, 0, sh(0.92f));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(hint, ts->text_secondary, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);

    PLAYOS_LOG_I("shell", "LVGL home: screen built (%d games)",
                 s->game_count);
}

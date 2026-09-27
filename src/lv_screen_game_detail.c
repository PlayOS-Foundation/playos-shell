/*
 * playos-shell/src/lv_screen_game_detail.c — Sprint 18 T7: Game Detail.
 *
 * Shows the selected game's title, version, icon (PNG via lodepng, or a
 * themed "?" placeholder), description and a Launch CTA. A launches through
 * playos_trusted_launch_game() exactly like the raylib screen; B returns to
 * the Library, terminating a running game first (the same safety path).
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

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

static struct playos_shell *g_s;

/* The icon path must outlive the lv_image object (LVGL image cache). */
static char g_icon_path[640];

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

#ifdef PLAYOS_TRUSTED_IPC
    if (g_s->game_running) {
        PLAYOS_LOG_I("shell", "game_detail: terminating running game");
        playos_trusted_terminate_game(-1);
        g_s->game_running = false;
    }
#endif
    shell_switch_screen(g_s, SCREEN_LIBRARY);
}

static void
launch_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    const char *game_id = g_s->game_ids[g_s->selected_game_index];

#ifdef PLAYOS_TRUSTED_IPC
    PLAYOS_LOG_I("shell", "game_detail: launching '%s' via IPC", game_id);

    /* playos_trusted_launch_game() opens its own connection
     * (connect->send->recv->close). Do NOT pre-open a second connection —
     * the single-connection IPC server would block reading the unused fd. */
    int ret = playos_trusted_launch_game(-1, game_id);

    if (ret == 0) {
        PLAYOS_LOG_I("shell", "game_detail: launch accepted for '%s'", game_id);
        g_s->game_running = true;
    } else {
        PLAYOS_LOG_E("shell", "game_detail: launch failed for '%s'", game_id);
    }
#else
    PLAYOS_LOG_W("shell", "game_detail: launch requested for '%s' "
                 "(IPC not available)", game_id);
#endif
}

void
lv_screen_game_detail_create(struct playos_shell *s, lv_group_t *group)
{
    const struct playos_theme_styles *ts = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();
    int idx = s->selected_game_index;

    g_s = s;

    lv_obj_add_style(scr, ts->screen, 0);

    /* ── Title + version ── */
    const char *name = s->game_names[idx][0] ? s->game_names[idx]
                                             : s->game_ids[idx];

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, name);
    lv_obj_set_width(title, lv_pct(90));
    lv_obj_set_pos(title, lv_pct(5), sh(0.05f));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    if (s->game_versions[idx][0]) {
        lv_obj_t *ver = lv_label_create(scr);

        lv_label_set_text_fmt(ver, "v%s", s->game_versions[idx]);
        lv_obj_set_width(ver, lv_pct(90));
        lv_obj_set_pos(ver, lv_pct(5), sh(0.11f));
        lv_obj_set_style_text_align(ver, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_style(ver, ts->text_secondary, 0);
        lv_obj_set_style_text_font(ver, &lv_font_montserrat_20, 0);
    }

    /* ── Icon (PNG or themed placeholder) ── */
    int icon_sz = sh(0.16f);

    if (s->game_has_icon[idx]) {
        const char *games_path = playos_storage_get_games_path();

        if (games_path) {
            snprintf(g_icon_path, sizeof(g_icon_path), "%s/%s/assets/icon.png",
                     games_path, s->game_ids[idx]);

            lv_obj_t *icon = lv_image_create(scr);

            lv_image_set_src(icon, g_icon_path);
            lv_obj_set_size(icon, icon_sz, icon_sz);
            lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, sh(0.15f));
        }
    } else {
        lv_obj_t *ph = lv_obj_create(scr);

        lv_obj_set_size(ph, icon_sz, icon_sz);
        lv_obj_align(ph, LV_ALIGN_TOP_MID, 0, sh(0.15f));
        lv_obj_set_style_bg_color(ph, playos_theme_get()->panel, 0);
        lv_obj_set_style_bg_opa(ph, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(ph, 0, 0);

        lv_obj_t *q = lv_label_create(ph);

        lv_label_set_text(q, "?");
        lv_obj_center(q);
        lv_obj_set_style_text_font(q, &lv_font_montserrat_40, 0);
    }

    /* ── Description ── */
    const char *desc = s->game_descriptions[idx][0]
                           ? s->game_descriptions[idx]
                           : "No description available.";

    lv_obj_t *desc_lbl = lv_label_create(scr);

    lv_label_set_text(desc_lbl, desc);
    lv_obj_set_width(desc_lbl, lv_pct(80));
    lv_obj_set_pos(desc_lbl, lv_pct(10), sh(0.34f));
    lv_obj_set_style_text_align(desc_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(desc_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_add_style(desc_lbl, ts->text_secondary, 0);
    lv_obj_set_style_text_font(desc_lbl, &lv_font_montserrat_20, 0);

    /* ── Launch CTA ── */
    lv_obj_t *launch = lv_button_create(scr);

    lv_obj_set_size(launch, lv_pct(30), sh(0.07f));
    lv_obj_align(launch, LV_ALIGN_TOP_MID, 0, sh(0.58f));
    lv_obj_add_style(launch, ts->button, 0);
    lv_obj_add_style(launch, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

    lv_obj_t *launch_lbl = lv_label_create(launch);

    lv_label_set_text(launch_lbl, "Launch");
    lv_obj_center(launch_lbl);
    lv_obj_set_style_text_font(launch, &lv_font_montserrat_24, 0);
    lv_obj_add_event_cb(launch, launch_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(launch, back_key_cb, LV_EVENT_KEY, NULL);

    /* ── Hint ── */
    lv_obj_t *hint = lv_label_create(scr);

    lv_label_set_text(hint, "[A] Launch    [B] Back to Library");
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_set_pos(hint, 0, sh(0.90f));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(hint, ts->text_secondary, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);

    lv_group_remove_all_objs(group);
    lv_group_add_obj(group, launch);
    lv_group_focus_obj(launch);

    PLAYOS_LOG_I("shell", "LVGL game detail: screen built (%s)", name);
}

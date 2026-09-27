/*
 * playos-shell/src/lv_screen_home.c — Sprint 18 T4: the converted Home screen.
 *
 * Replaces screen_home_draw/update when the LVGL shell is active. Layout is
 * fraction-of-screen (never hardcoded pixels), themed through the T3 style
 * bundle, and navigated by the keypad indev (d-pad = focus, A = enter).
 * Screen changes go through shell_switch_screen() so the raylib state machine
 * and the screen_*_enter logic stay exactly as they are.
 *
 * SPDX-License-Identifier: MIT
 */

#include "lv_screens.h"

#include <stdio.h>

#include "shell.h"
#include "theme.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"

struct home_menu_item {
    const char        *label;
    enum playos_screen target;
};

static const struct home_menu_item g_menu[] = {
    { "Library",  SCREEN_LIBRARY  },
    { "Settings", SCREEN_SETTINGS },
};

#define MENU_COUNT (sizeof(g_menu) / sizeof(g_menu[0]))

static struct playos_shell *g_shell;

static void
menu_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
    struct playos_shell *s = g_shell;

    if (!s || idx >= MENU_COUNT)
        return;

    PLAYOS_LOG_I("shell", "LVGL home: %s selected", g_menu[idx].label);
    shell_switch_screen(s, g_menu[idx].target);
}

void
lv_screen_home_create(struct playos_shell *s, lv_group_t *group)
{
    const struct playos_theme_styles *ts = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();
    char      footer[256];

    g_shell = s;

    lv_obj_add_style(scr, ts->screen, 0);

    PLAYOS_LOG_I("shell", "LVGL home: screen built");

    /* ── Wordmark ── */
    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "PlayOS");
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_pos(title, 0, lv_pct(14));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);

    /* ── Subtitle ── */
    lv_obj_t *sub = lv_label_create(scr);

    lv_label_set_text(sub, "Gaming Console OS");
    lv_obj_set_width(sub, lv_pct(100));
    lv_obj_set_pos(sub, 0, lv_pct(22));
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_style(sub, ts->text_secondary, 0);

    /* ── Menu (Library / Settings) ── */
    lv_obj_t *menu = lv_obj_create(scr);

    lv_obj_set_size(menu, lv_pct(40), lv_pct(24));
    lv_obj_set_pos(menu, lv_pct(30), lv_pct(32));
    lv_obj_set_flex_flow(menu, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(menu, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    /* The menu column is layout-only: no background of its own. */
    lv_obj_set_style_bg_opa(menu, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(menu, 0, 0);
    lv_obj_set_style_pad_all(menu, 0, 0);

    lv_group_remove_all_objs(group);

    for (uintptr_t i = 0; i < MENU_COUNT; i++) {
        lv_obj_t *btn = lv_button_create(menu);
        lv_obj_t *lbl = lv_label_create(btn);

        lv_label_set_text(lbl, g_menu[i].label);
        lv_obj_set_width(lbl, lv_pct(100));
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(lbl);
        lv_obj_set_width(btn, lv_pct(100));
        lv_obj_set_height(btn, lv_pct(30));   /* fraction of the menu column */
        lv_obj_add_style(btn, ts->surface, 0);
        lv_obj_add_style(btn, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_set_style_text_font(btn, &lv_font_montserrat_24, 0);
        lv_obj_add_event_cb(btn, menu_btn_cb, LV_EVENT_CLICKED,
                            (void *)i);
        lv_group_add_obj(group, btn);
        if (i == 0)
            lv_group_focus_obj(btn);
    }

    /* ── System info footer ── */
    const char *device = playos_system_device_model();
    const char *os_ver = playos_system_os_version();

    snprintf(footer, sizeof(footer), "%s  |  PlayOS %s",
             device ? device : "Unknown Device",
             os_ver ? os_ver : "0.3.0");

    lv_obj_t *foot = lv_label_create(scr);

    lv_label_set_text(foot, footer);
    lv_obj_set_width(foot, lv_pct(100));
    lv_obj_set_pos(foot, 0, lv_pct(80));
    lv_obj_set_style_text_align(foot, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(foot, &lv_font_montserrat_14, 0);
    lv_obj_add_style(foot, ts->text_secondary, 0);

    /* ── Navigation hint ── */
    lv_obj_t *hint = lv_label_create(scr);

    lv_label_set_text(hint, "[D-Pad] Navigate    [A] Select");
    lv_obj_set_width(hint, lv_pct(100));
    lv_obj_set_pos(hint, 0, lv_pct(86));
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_add_style(hint, ts->text_secondary, 0);
}

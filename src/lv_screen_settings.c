/*
 * playos-shell/src/lv_screen_settings.c — Sprint 18 T5: Settings + Appearance.
 *
 * The converted Settings screen: a themed LVGL tabview (Display, Audio, Power,
 * System, Network, Input, Appearance). Every row is a built-in LVGL widget
 * composed from the T3 theme bundle — no custom drawing. Trusted actions
 * (screenshot toggle, power, updates, install) reuse the logic layer exported
 * from screen_settings.c, so the raylib path and the LVGL path cannot drift.
 *
 * The Network tab is a placeholder until T8; the Input tab is a simplified
 * diagnostic (raw evdev, held-button chips, LT/RT bars) refreshed by an LVGL
 * timer while the tab is active.
 *
 * SPDX-License-Identifier: MIT
 */

#include "lv_screens.h"

#include <stdio.h>
#include <string.h>

#include "shell.h"
#include "theme.h"
#include "playos/playos_audio.h"
#include "playos/playos_display.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

/* ── Tabs ──────────────────────────────────────────────────────────────── */

enum {
    TAB_DISPLAY = 0,
    TAB_AUDIO,
    TAB_POWER,
    TAB_SYSTEM,
    TAB_NETWORK,
    TAB_INPUT,
    TAB_APPEARANCE,
    TAB_COUNT
};

static const char *g_tab_names[TAB_COUNT] = {
    "Display", "Audio", "Power", "System", "Network", "Input", "Appearance",
};

#define MAX_ROWS 48

/* ── State ─────────────────────────────────────────────────────────────── */

static struct playos_shell *g_s;
static lv_group_t          *g_group;
static lv_obj_t            *g_tv;
static lv_obj_t            *g_pages[TAB_COUNT];
static int                  g_page_built[TAB_COUNT];

static lv_obj_t *g_focusables[TAB_COUNT][MAX_ROWS];
static int       g_focus_count[TAB_COUNT];

/* Confirm overlay (power off / restart / restart-to-apply). */
static lv_obj_t *g_confirm;
static int       g_confirm_action;   /* 1=power off, 2=restart, 3=restart-apply */

/* Input-tab widgets refreshed by the diagnostic timer. */
static lv_timer_t *g_input_timer;
static lv_obj_t   *g_input_raw;
static lv_obj_t   *g_input_mask;
static lv_obj_t   *g_input_chips[17];
static int         g_input_chip_count;
static lv_obj_t   *g_input_lt;
static lv_obj_t   *g_input_rt;

/* Network-tab widgets (Sprint 18 T8), driven by the screen_network.c logic
 * layer through the net_* API. The AP rows are a fixed pool created once —
 * updates only change labels/visibility, never the object tree (deleting
 * flex children from a timer callback corrupts LVGL's deferred deletion). */
#define NET_POOL_ROWS 32
static lv_timer_t *g_net_timer;
static lv_obj_t   *g_net_state;
static lv_obj_t   *g_net_lan;
static lv_obj_t   *g_net_ip;
static lv_obj_t   *g_net_pass_label;
static lv_obj_t   *g_net_pass_value;
static lv_obj_t   *g_net_pass_hint;
static lv_obj_t   *g_net_list;
static lv_obj_t   *g_net_message;
static lv_obj_t   *g_net_status;                 /* Scanning... / No networks */
static lv_obj_t   *g_net_rows[NET_POOL_ROWS];
static lv_obj_t   *g_net_row_ssid[NET_POOL_ROWS];
static lv_obj_t   *g_net_row_sec[NET_POOL_ROWS];
static lv_obj_t   *g_net_row_bars[NET_POOL_ROWS][4];
static int         g_net_last_count = -1;
static int         g_net_last_have_scanned = -1;
static char        g_net_last_status[48];

/* Height of a fraction of the output, so layout stays proportional. */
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

/* ── Group bookkeeping ─────────────────────────────────────────────────── */

static void
reg(int tab, lv_obj_t *obj)
{
    if (g_focus_count[tab] < MAX_ROWS)
        g_focusables[tab][g_focus_count[tab]++] = obj;
}

static int
active_tab(void)
{
    return lv_tabview_get_tab_active(g_tv);
}

static void
refill_group(void)
{
    lv_group_remove_all_objs(g_group);

    if (g_confirm)
        return;   /* the confirm overlay registers its own buttons */

    /* The tab bar stays in the group so LEFT/RIGHT + ENTER switch tabs. */
    lv_group_add_obj(g_group, lv_tabview_get_tab_bar(g_tv));

    int tab = active_tab();
    for (int i = 0; i < g_focus_count[tab]; i++)
        lv_group_add_obj(g_group, g_focusables[tab][i]);

    lv_group_focus_obj(lv_tabview_get_tab_bar(g_tv));
}

/* ── Key helpers ───────────────────────────────────────────────────────── */

static void
back_key_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY)
        return;
    if (lv_event_get_key(e) != LV_KEY_ESC)
        return;

    if (g_confirm) {
        lv_obj_del(g_confirm);
        g_confirm = NULL;
        g_confirm_action = 0;
        refill_group();
        return;
    }

    shell_switch_screen(g_s, SCREEN_HOME);
}

/* ── Info + action rows ────────────────────────────────────────────────── */

static void
info_line(lv_obj_t *page, const char *label, const char *value, int *y)
{
    const struct playos_theme_styles *st = ts();
    int margin = sh(0.02f);

    lv_obj_t *l = lv_label_create(page);

    lv_label_set_text(l, label);
    lv_obj_set_pos(l, margin, *y);
    lv_obj_add_style(l, st->text_secondary, 0);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);

    lv_obj_t *v = lv_label_create(page);

    lv_label_set_text(v, value && value[0] ? value : "-");
    lv_obj_align(v, LV_ALIGN_TOP_RIGHT, -margin, *y);
    lv_obj_set_style_text_font(v, &lv_font_montserrat_20, 0);

    *y += sh(0.05f);
}

static lv_obj_t *
action_row(lv_obj_t *page, int *y, const char *label,
           lv_event_cb_t click_cb, int user_data)
{
    const struct playos_theme_styles *st = ts();
    lv_obj_t *row = lv_button_create(page);

    lv_obj_set_size(row, lv_pct(100), sh(0.055f));
    lv_obj_set_pos(row, 0, *y);
    lv_obj_add_style(row, st->surface, 0);
    lv_obj_add_style(row, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);

    lv_obj_t *lbl = lv_label_create(row);

    lv_label_set_text(lbl, label);
    lv_obj_set_width(lbl, lv_pct(100));
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(lbl);
    lv_obj_set_style_text_font(row, &lv_font_montserrat_20, 0);

    lv_obj_add_event_cb(row, back_key_cb, LV_EVENT_KEY, NULL);
    if (click_cb)
        lv_obj_add_event_cb(row, click_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)user_data);

    *y += sh(0.062f);
    return row;
}

/* ── Confirm overlay ───────────────────────────────────────────────────── */

static void
confirm_do(void)
{
    int action = g_confirm_action;

    lv_obj_del(g_confirm);
    g_confirm = NULL;
    g_confirm_action = 0;
    refill_group();

    switch (action) {
    case 1:   /* power off */
#ifdef PLAYOS_TRUSTED_IPC
        PLAYOS_LOG_I("shell", "settings: power-off confirmed");
        playos_trusted_shutdown(-1);
#else
        PLAYOS_LOG_W("shell", "settings: power-off requested (no trusted IPC)");
#endif
        break;
    case 2:   /* restart */
    case 3:   /* restart to apply */
#ifdef PLAYOS_TRUSTED_IPC
        PLAYOS_LOG_I("shell", "settings: reboot confirmed");
        playos_trusted_reboot(-1);
#else
        PLAYOS_LOG_W("shell", "settings: reboot requested (no trusted IPC)");
#endif
        break;
    }
}

static void
confirm_ok_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) == LV_EVENT_CLICKED)
        confirm_do();
}

static void
confirm_cancel_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    lv_obj_del(g_confirm);
    g_confirm = NULL;
    g_confirm_action = 0;
    refill_group();
}

static void
confirm_show(const char *title, int action)
{
    const struct playos_theme_styles *st = ts();

    if (g_confirm)
        return;

    g_confirm_action = action;

    lv_obj_t *scrim = lv_obj_create(lv_screen_active());

    lv_obj_set_size(scrim, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_70, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    g_confirm = scrim;

    lv_obj_t *panel = lv_obj_create(scrim);

    lv_obj_set_size(panel, lv_pct(50), lv_pct(26));
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_style(panel, st->surface, 0);
    lv_obj_set_style_border_width(panel, 0, 0);

    lv_obj_t *t = lv_label_create(panel);

    lv_label_set_text(t, title);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, sh(0.03f));
    lv_obj_set_style_text_font(t, &lv_font_montserrat_28, 0);

    lv_obj_t *ok = lv_button_create(panel);
    lv_obj_t *ok_lbl = lv_label_create(ok);

    lv_label_set_text(ok_lbl, "Confirm");
    lv_obj_set_size(ok, lv_pct(38), sh(0.05f));
    lv_obj_align(ok, LV_ALIGN_BOTTOM_LEFT, sh(0.06f), -sh(0.03f));
    lv_obj_add_style(ok, st->button, 0);
    lv_obj_add_style(ok, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(ok, confirm_ok_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ok, back_key_cb, LV_EVENT_KEY, NULL);

    lv_obj_t *cancel = lv_button_create(panel);
    lv_obj_t *cancel_lbl = lv_label_create(cancel);

    lv_label_set_text(cancel_lbl, "Cancel");
    lv_obj_set_size(cancel, lv_pct(38), sh(0.05f));
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_RIGHT, -sh(0.06f), -sh(0.03f));
    lv_obj_add_style(cancel, st->surface, 0);
    lv_obj_add_style(cancel, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(cancel, confirm_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(cancel, back_key_cb, LV_EVENT_KEY, NULL);

    lv_group_remove_all_objs(g_group);
    lv_group_add_obj(g_group, ok);
    lv_group_add_obj(g_group, cancel);
    lv_group_focus_obj(ok);
}

/* ── Row action handlers ───────────────────────────────────────────────── */

static void
row_screenshot_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    g_s->screenshot_enabled = !g_s->screenshot_enabled;
    shell_screenshot_setting_save(g_s);

    lv_obj_t *row = lv_event_get_target_obj(e);
    lv_obj_t *lbl = lv_obj_get_child(row, 0);
    char buf[64];

    snprintf(buf, sizeof(buf), "Screenshot on COMMAND   %s",
             g_s->screenshot_enabled ? "ON" : "OFF");
    lv_label_set_text(lbl, buf);

    PLAYOS_LOG_I("shell", "settings: screenshot capture %s",
                 g_s->screenshot_enabled ? "enabled" : "disabled");
    shell_set_toast(g_s, g_s->screenshot_enabled ? "Screenshots: ON"
                                                 : "Screenshots: OFF");
}

static void
row_power_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    int which = (int)(uintptr_t)lv_event_get_user_data(e);

    if (which == 2)
        confirm_show("Restart PlayOS?", 2);
    else
        confirm_show("Power off PlayOS?", 1);
}

static void
row_check_update_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (settings_scan_update_bundle(g_s)) {
        const char *base = strrchr(g_s->update_bundle_path, '/');

        base = base ? base + 1 : g_s->update_bundle_path;
        char msg[256];

        snprintf(msg, sizeof(msg), "Update found: %.220s", base);
        shell_set_toast(g_s, msg);
    } else {
        shell_set_toast(g_s, "No update found (place .playosb in /data/updates)");
    }
}

static void
row_apply_update_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (!g_s->update_bundle_found) {
        shell_set_toast(g_s, "No bundle selected");
        return;
    }

    g_s->update_in_progress = true;
    g_s->update_ready = false;
    g_s->update_percent = 0;
    snprintf(g_s->update_step, sizeof(g_s->update_step), "Applying update...");
    shell_set_toast(g_s, "Applying update...");
#ifdef PLAYOS_TRUSTED_IPC
    if (playos_trusted_apply_update(g_s->update_bundle_path) != 0) {
        g_s->update_in_progress = false;
        shell_set_toast(g_s, "Update failed");
    }
#else
    PLAYOS_LOG_W("shell", "settings: apply update requested (no trusted IPC)");
    g_s->update_in_progress = false;
    shell_set_toast(g_s, "Update failed");
#endif
}

static void
row_restart_apply_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (g_s->update_ready) {
        confirm_show("Restart to apply update?", 3);
        return;
    }
    shell_set_toast(g_s, "No update ready to apply");
}

static void
row_install_cb(lv_event_t *e)
{
    (void)e;
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    if (g_s->install_payload_present) {
        shell_switch_screen(g_s, SCREEN_INSTALLER);
        return;
    }
    shell_set_toast(g_s, "No install payload found");
}

/* ── Appearance tab ────────────────────────────────────────────────────── */

struct theme_card {
    const char *name;
    const char *id;
    lv_color_t  swatch[3];   /* bg, surface, accent */
};

static struct theme_card g_cards[2] = {
    { "Blue", "blue", { { 0 }, { 0 }, { 0 } } },
    { "Dark", "dark", { { 0 }, { 0 }, { 0 } } },
};

static lv_obj_t *g_active_tags[2];   /* "Active" captions, updated on switch */

static void
theme_cards_update_tags(void)
{
    const char *active = playos_theme_get()->id;

    for (int i = 0; i < 2; i++) {
        if (!g_active_tags[i])
            continue;
        lv_label_set_text(g_active_tags[i],
                          strcmp(g_cards[i].id, active) == 0 ? "Active" : "");
    }
}

static void
theme_card_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    const struct theme_card *card = lv_event_get_user_data(e);

    if (playos_theme_set(card->id)) {
        theme_cards_update_tags();
        shell_set_toast(g_s, "Theme applied");
    }
    PLAYOS_LOG_I("shell", "settings: theme %s selected", card->name);
}

static void
appearance_tab(lv_obj_t *page)
{
    const struct playos_theme_styles *st = ts();
    int y = sh(0.02f);

    /* Fill the swatch palettes (lv_color_hex is not a constant expression). */
    g_cards[0].swatch[0] = lv_color_hex(0x0A0E1A);   /* Blue bg   */
    g_cards[0].swatch[1] = lv_color_hex(0x111729);   /* Blue surface */
    g_cards[0].swatch[2] = lv_color_hex(0x4C9AFF);   /* Blue accent */
    g_cards[1].swatch[0] = lv_color_hex(0x0B0B0F);   /* Dark bg   */
    g_cards[1].swatch[1] = lv_color_hex(0x14141B);   /* Dark surface */
    g_cards[1].swatch[2] = lv_color_hex(0xE8B45A);   /* Dark accent */

    lv_obj_t *hint = lv_label_create(page);

    lv_label_set_text(hint, "Pick a theme - it applies instantly and survives "
                            "reboots.");
    lv_obj_set_pos(hint, sh(0.02f), y);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_20, 0);
    lv_obj_add_style(hint, st->text_secondary, 0);
    y += sh(0.06f);

    for (uintptr_t i = 0; i < 2; i++) {
        lv_obj_t *card = lv_button_create(page);

        lv_obj_set_size(card, lv_pct(100), sh(0.16f));
        lv_obj_set_pos(card, 0, y);
        lv_obj_add_style(card, st->surface, 0);
        lv_obj_add_style(card, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(card, theme_card_cb, LV_EVENT_CLICKED,
                            (void *)&g_cards[i]);
        lv_obj_add_event_cb(card, back_key_cb, LV_EVENT_KEY, NULL);

        lv_obj_t *name = lv_label_create(card);

        lv_label_set_text(name, g_cards[i].name);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, sh(0.03f), 0);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_28, 0);

        /* Three colour swatches: bg / surface / accent. */
        for (int s = 0; s < 3; s++) {
            lv_obj_t *sw = lv_obj_create(card);

            lv_obj_set_size(sw, sh(0.05f), sh(0.05f));
            lv_obj_align(sw, LV_ALIGN_RIGHT_MID,
                         -(sh(0.03f) + (2 - s) * sh(0.055f)), 0);
            lv_obj_set_style_bg_color(sw, g_cards[i].swatch[s], 0);
            lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(sw, 1, 0);
            lv_obj_set_style_border_color(sw, lv_color_hex(0xFFFFFF), 0);
        }

        /* "Active" caption on the currently applied theme. */
        lv_obj_t *tag = lv_label_create(card);

        lv_label_set_text(tag, "");
        lv_obj_align(tag, LV_ALIGN_LEFT_MID, sh(0.18f), 0);
        lv_obj_add_style(tag, st->text_secondary, 0);
        lv_obj_set_style_text_font(tag, &lv_font_montserrat_14, 0);
        g_active_tags[i] = tag;

        reg(TAB_APPEARANCE, card);
        y += sh(0.18f);
    }

    theme_cards_update_tags();
}

/* ── Input tab (simplified diagnostic) ─────────────────────────────────── */

static void input_chip_refresh(void);

static void
input_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    /* The timer outlives screen switches; never touch widgets that belong to
     * a Settings screen that is no longer visible. */
    if (!g_s || g_s->current_screen != SCREEN_SETTINGS || !g_input_raw)
        return;

    if (g_s->raw_evdev_valid) {
        char raw[112];

        snprintf(raw, sizeof(raw), "raw %-7s type=%u code=0x%03X value=%d",
                 g_s->raw_evdev_dev[0] ? g_s->raw_evdev_dev : "-",
                 (unsigned)g_s->raw_evdev_type,
                 (unsigned)g_s->raw_evdev_code, g_s->raw_evdev_value);
        lv_label_set_text(g_input_raw, raw);
    } else {
        lv_label_set_text(g_input_raw, "raw (no events yet)");
    }

    char mask[48];

    snprintf(mask, sizeof(mask), "0x%08X", (unsigned)g_s->controller.buttons);
    lv_label_set_text(g_input_mask, mask);

    input_chip_refresh();

    if (g_input_lt) {
        int pct = (int)(g_s->controller.axes[PLAYOS_AXIS_LEFT_TRIGGER] * 100.0f);
        lv_bar_set_value(g_input_lt, pct, LV_ANIM_OFF);
    }
    if (g_input_rt) {
        int pct = (int)(g_s->controller.axes[PLAYOS_AXIS_RIGHT_TRIGGER] * 100.0f);
        lv_bar_set_value(g_input_rt, pct, LV_ANIM_OFF);
    }
}

static void
input_chip_refresh(void)
{
    const struct playos_theme *t = playos_theme_get();
    static const struct {
        const char *label;
        playos_button_mask_t mask;
    } chips[] = {
        { "A", PLAYOS_BUTTON_SOUTH },       { "B", PLAYOS_BUTTON_EAST },
        { "X", PLAYOS_BUTTON_WEST },        { "Y", PLAYOS_BUTTON_NORTH },
        { "UP", PLAYOS_BUTTON_DPAD_UP },    { "DOWN", PLAYOS_BUTTON_DPAD_DOWN },
        { "LEFT", PLAYOS_BUTTON_DPAD_LEFT },{ "RIGHT", PLAYOS_BUTTON_DPAD_RIGHT },
        { "L1", PLAYOS_BUTTON_L1 },         { "R1", PLAYOS_BUTTON_R1 },
        { "L3", PLAYOS_BUTTON_L3 },         { "R3", PLAYOS_BUTTON_R3 },
        { "START", PLAYOS_BUTTON_START },   { "SELECT", PLAYOS_BUTTON_SELECT },
        { "HOME", PLAYOS_BUTTON_SYSTEM },   { "COMMAND", PLAYOS_BUTTON_QUICK_MENU },
        { "PWR", PLAYOS_BUTTON_POWER },
    };

    for (int i = 0; i < g_input_chip_count && i < 17; i++) {
        lv_color_t c = shell_input_button_held(g_s, chips[i].mask)
                           ? t->accent
                           : t->panel;

        lv_obj_set_style_bg_color(g_input_chips[i], c, 0);
    }
}

static void
input_tab(lv_obj_t *page)
{
    const struct playos_theme_styles *st = ts();
    static const struct {
        const char *label;
        playos_button_mask_t mask;
    } chips[] = {
        { "A", PLAYOS_BUTTON_SOUTH },       { "B", PLAYOS_BUTTON_EAST },
        { "X", PLAYOS_BUTTON_WEST },        { "Y", PLAYOS_BUTTON_NORTH },
        { "UP", PLAYOS_BUTTON_DPAD_UP },    { "DOWN", PLAYOS_BUTTON_DPAD_DOWN },
        { "LEFT", PLAYOS_BUTTON_DPAD_LEFT },{ "RIGHT", PLAYOS_BUTTON_DPAD_RIGHT },
        { "L1", PLAYOS_BUTTON_L1 },         { "R1", PLAYOS_BUTTON_R1 },
        { "L3", PLAYOS_BUTTON_L3 },         { "R3", PLAYOS_BUTTON_R3 },
        { "START", PLAYOS_BUTTON_START },   { "SELECT", PLAYOS_BUTTON_SELECT },
        { "HOME", PLAYOS_BUTTON_SYSTEM },   { "COMMAND", PLAYOS_BUTTON_QUICK_MENU },
        { "PWR", PLAYOS_BUTTON_POWER },
    };
    int y = sh(0.02f);

    g_input_raw = lv_label_create(page);
    lv_label_set_text(g_input_raw, "raw (no events yet)");
    lv_obj_set_pos(g_input_raw, sh(0.02f), y);
    lv_obj_set_style_text_font(g_input_raw, &lv_font_montserrat_14, 0);
    lv_obj_add_style(g_input_raw, st->text_secondary, 0);
    y += sh(0.04f);

    /* Held-button chips, wrapping across the content width. */
    int x = sh(0.02f);
    int chip_w = sh(0.10f);
    int gap = sh(0.012f);

    for (size_t i = 0; i < sizeof(chips) / sizeof(chips[0]); i++) {
        if (x + chip_w > g_s->output_width - sh(0.02f)) {
            x = sh(0.02f);
            y += sh(0.045f);
        }

        lv_obj_t *chip = lv_obj_create(page);

        lv_obj_set_size(chip, chip_w, sh(0.035f));
        lv_obj_set_pos(chip, x, y);
        lv_obj_set_style_bg_color(chip, lv_color_hex(0x1B1B24), 0);
        lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(chip, 0, 0);
        lv_obj_set_style_radius(chip, 4, 0);

        lv_obj_t *lbl = lv_label_create(chip);

        lv_label_set_text(lbl, chips[i].label);
        lv_obj_center(lbl);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);

        g_input_chips[g_input_chip_count++] = chip;
        x += chip_w + gap;
    }
    y += sh(0.05f);

    /* LT / RT bars. */
    lv_obj_t *lt_label = lv_label_create(page);

    lv_label_set_text(lt_label, "LT");
    lv_obj_set_pos(lt_label, sh(0.02f), y);
    g_input_lt = lv_bar_create(page);
    lv_obj_set_size(g_input_lt, lv_pct(88), sh(0.03f));
    lv_obj_set_pos(g_input_lt, sh(0.06f), y);
    lv_obj_add_style(g_input_lt, st->panel, 0);
    lv_obj_set_style_bg_color(g_input_lt, playos_theme_get()->accent,
                              LV_PART_INDICATOR);
    y += sh(0.045f);

    lv_obj_t *rt_label = lv_label_create(page);

    lv_label_set_text(rt_label, "RT");
    lv_obj_set_pos(rt_label, sh(0.02f), y);
    g_input_rt = lv_bar_create(page);
    lv_obj_set_size(g_input_rt, lv_pct(88), sh(0.03f));
    lv_obj_set_pos(g_input_rt, sh(0.06f), y);
    lv_obj_add_style(g_input_rt, st->panel, 0);
    lv_obj_set_style_bg_color(g_input_rt, playos_theme_get()->accent,
                              LV_PART_INDICATOR);
    y += sh(0.045f);

    g_input_mask = lv_label_create(page);
    lv_label_set_text(g_input_mask, "0x00000000");
    lv_obj_set_pos(g_input_mask, sh(0.02f), y);
    lv_obj_set_style_text_font(g_input_mask, &lv_font_montserrat_14, 0);
    lv_obj_add_style(g_input_mask, st->text_secondary, 0);

    input_chip_refresh();

    if (!g_input_timer)
        g_input_timer = lv_timer_create(input_timer_cb, 150, NULL);
    lv_timer_resume(g_input_timer);
}

/* ── Tab builders ──────────────────────────────────────────────────────── */

static void
brightness_key_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_KEY)
        return;

    uint32_t key = lv_event_get_key(e);
    int delta = 0;

    if (key == LV_KEY_LEFT)
        delta = -5;
    else if (key == LV_KEY_RIGHT)
        delta = +5;
    else
        return;

    settings_adjust_brightness(g_s, delta);

    lv_obj_t *row = lv_event_get_target_obj(e);
    lv_obj_t *lbl = lv_obj_get_child(row, 0);
    char buf[32];

    snprintf(buf, sizeof(buf), "Brightness   %d%%",
             g_s->display_brightness_valid ? g_s->display_brightness : -1);
    lv_label_set_text(lbl, buf);
}

static void
build_display_tab(lv_obj_t *page)
{
    int y = sh(0.02f);
    char buf[64];

    snprintf(buf, sizeof(buf), "%dx%d", g_s->output_width, g_s->output_height);
    info_line(page, "Resolution", buf, &y);

    snprintf(buf, sizeof(buf), "%.1f", g_s->dpi_scale);
    info_line(page, "DPI Scale", buf, &y);

    info_line(page, "GPU", playos_system_gpu_description(), &y);

    /* Focusable brightness row: LEFT/RIGHT adjusts by 5%. */
    snprintf(buf, sizeof(buf), "Brightness   %d%%",
             g_s->display_brightness_valid ? g_s->display_brightness : -1);
    lv_obj_t *row = action_row(page, &y, buf, NULL, 0);

    lv_obj_add_event_cb(row, brightness_key_cb, LV_EVENT_KEY, NULL);
    reg(TAB_DISPLAY, row);
}

static void
build_audio_tab(lv_obj_t *page)
{
    int y = sh(0.02f);
    PlayOSAudioInfo audio;

    info_line(page, "Output", "Built-in Speakers", &y);

    if (playos_audio_get_info(&audio) == 0) {
        char vol[32];

        if (audio.muted)
            snprintf(vol, sizeof(vol), "%.0f%% (muted)",
                     audio.master_volume * 100.0f);
        else
            snprintf(vol, sizeof(vol), "%.0f%%", audio.master_volume * 100.0f);
        info_line(page, "Volume", vol, &y);
    } else {
        info_line(page, "Volume", "-", &y);
    }

    info_line(page, "Audio Driver", "ALSA", &y);
}

static void
build_power_tab(lv_obj_t *page)
{
    int y = sh(0.02f);
    char buf[64];
    uint64_t total_mem = playos_system_total_memory_bytes();

    snprintf(buf, sizeof(buf), "%llu MB",
             (unsigned long long)(total_mem / (1024 * 1024)));
    info_line(page, "Total Memory", buf, &y);

    uint64_t avail_mem = playos_system_available_memory_bytes();

    snprintf(buf, sizeof(buf), "%llu MB",
             (unsigned long long)(avail_mem / (1024 * 1024)));
    info_line(page, "Available Memory", buf, &y);

    const char *profile = "Balanced";

    if (g_s->power_info_valid) {
        if (g_s->power_info.active_profile == PLAYOS_PERF_POWER_SAVE)
            profile = "Power Save";
        else if (g_s->power_info.active_profile == PLAYOS_PERF_PERFORMANCE)
            profile = "Performance";
    }
    info_line(page, "Performance Mode", profile, &y);
}

static void
build_system_tab(lv_obj_t *page)
{
    int y = sh(0.02f);
    char slot[64];

    info_line(page, "Device", playos_system_device_model(), &y);
    info_line(page, "OS Version", playos_system_os_version(), &y);

    if (g_s->boot_slot[0] == 'a' || g_s->boot_slot[0] == 'b')
        snprintf(slot, sizeof(slot), "%s (%s)", g_s->boot_slot,
                 g_s->boot_slot_health);
    else
        snprintf(slot, sizeof(slot), "unknown");
    info_line(page, "Slot", slot, &y);

    info_line(page, "CPU", playos_system_cpu_description(), &y);
    info_line(page, "Locale", playos_system_locale(), &y);

    y += sh(0.02f);

    char shot[64];

    snprintf(shot, sizeof(shot), "Screenshot on COMMAND   %s",
             g_s->screenshot_enabled ? "ON" : "OFF");
    action_row(page, &y, shot, row_screenshot_cb, 0);
    action_row(page, &y, "Power Off", row_power_cb, 1);
    action_row(page, &y, "Restart", row_power_cb, 2);

    y += sh(0.02f);
    action_row(page, &y, "Check for Update", row_check_update_cb, 0);
    action_row(page, &y, "Apply Update", row_apply_update_cb, 0);
    action_row(page, &y, "Restart to Apply", row_restart_apply_cb, 0);

    if (g_s->install_payload_present) {
        y += sh(0.02f);
        action_row(page, &y, "Install PlayOS to internal disk",
                   row_install_cb, 0);
    }

    if (g_s->update_in_progress) {
        char buf[160];

        y += sh(0.02f);
        snprintf(buf, sizeof(buf), "Update: %d%% %s", g_s->update_percent,
                 g_s->update_step);
        info_line(page, "Update", buf, &y);
    }
}

/* ── Network tab (Sprint 18 T8: AP list + OSK passphrase flow) ─────────── */

static int
net_bars_for(int dbm)
{
    if (dbm >= -55) return 4;
    if (dbm >= -65) return 3;
    if (dbm >= -75) return 2;
    if (dbm >= -85) return 1;
    return 0;
}

static void
net_row_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);

    net_cursor_set((int)idx);
    net_select((int)idx);
}

static void
net_rescan_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED)
        net_rescan();
}

static void
net_disconnect_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED)
        net_disconnect();
}

/* Refresh the fixed AP row pool from the net_* state: labels, bar colours and
 * visibility. Never creates or deletes objects — object-tree churn from a
 * timer callback is what crashed the original rebuild approach. */
static void
net_refresh_rows(int refocus)
{
    int count = net_ap_count();
    int have  = net_have_scanned();

    /* One status label covers Scanning... / No networks / Press Rescan. */
    if (g_net_status) {
        const char *txt =
            count > 0            ? ""
            : net_scanning() && !have ? "Scanning..."
            : have                    ? "No networks found"
                                      : "Press Rescan to scan";

        if (strcmp(g_net_last_status, txt) != 0) {
            snprintf(g_net_last_status, sizeof(g_net_last_status), "%s", txt);
            lv_label_set_text(g_net_status, txt);
        }
        if (count > 0)
            lv_obj_add_flag(g_net_status, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_clear_flag(g_net_status, LV_OBJ_FLAG_HIDDEN);
    }

    for (int i = 0; i < NET_POOL_ROWS; i++) {
        lv_obj_t *row = g_net_rows[i];

        if (!row)
            continue;

        if (i >= count) {
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        struct net_ap_view ap;

        net_ap_get(i, &ap);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(g_net_row_ssid[i], ap.ssid);
        lv_label_set_text(g_net_row_sec[i], ap.security);

        int bars = net_bars_for(ap.dbm);

        for (int b = 0; b < 4; b++) {
            lv_obj_set_style_bg_color(g_net_row_bars[i][b],
                                      b < bars ? playos_theme_get()->accent
                                               : playos_theme_get()->panel, 0);
            lv_obj_set_style_bg_opa(g_net_row_bars[i][b],
                                    b < bars ? LV_OPA_COVER : LV_OPA_50, 0);
        }
    }

    if (refocus) {
        if (count > 0)
            lv_group_focus_obj(g_net_rows[0]);
        else
            lv_group_focus_obj(lv_tabview_get_tab_bar(g_tv));
    }
}

static void
net_timer_cb(lv_timer_t *timer)
{
    (void)timer;

    /* The timer outlives screen switches; never touch widgets that belong to
     * a Settings screen that is no longer visible. */
    if (!g_s || g_s->current_screen != SCREEN_SETTINGS || !g_net_state)
        return;

    net_tick();
    net_pass_poll();

    /* Link-state rows. */
    const char *state = net_state();
    char line[160];

    if (strcmp(state, "connected") == 0 && net_ssid()[0])
        snprintf(line, sizeof(line), "Connected - %s", net_ssid());
    else if (strcmp(state, "connecting") == 0)
        snprintf(line, sizeof(line), "Connecting...");
    else
        snprintf(line, sizeof(line), "Not connected");

    lv_label_set_text(g_net_state, line);

    if (g_net_lan) {
        if (net_lan_ip()[0]) {
            lv_obj_clear_flag(g_net_lan, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text_fmt(g_net_lan, "LAN   %s", net_lan_ip());
        } else {
            lv_obj_add_flag(g_net_lan, LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (g_net_ip) {
        if (net_ip()[0]) {
            lv_obj_clear_flag(g_net_ip, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text_fmt(g_net_ip, "IP   %s", net_ip());
        } else {
            lv_obj_add_flag(g_net_ip, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* OSK passphrase mirror. */
    if (g_net_pass_label) {
        if (net_kb_open()) {
            lv_obj_clear_flag(g_net_pass_label, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(g_net_pass_value, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(g_net_pass_hint, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(g_net_pass_value, net_pass_masked());
        } else {
            lv_obj_add_flag(g_net_pass_label, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(g_net_pass_value, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(g_net_pass_hint, LV_OBJ_FLAG_HIDDEN);
        }
    }

    /* Refresh the AP row pool; refill + refocus only when the result set
     * changed, so the user's focus is never yanked mid-navigation. */
    if (net_ap_count() != g_net_last_count ||
        net_have_scanned() != g_net_last_have_scanned) {
        g_net_last_count = net_ap_count();
        g_net_last_have_scanned = net_have_scanned();

        if (active_tab() == TAB_NETWORK) {
            refill_group();
            net_refresh_rows(true);
        } else {
            net_refresh_rows(false);
        }
    } else {
        net_refresh_rows(false);
    }

    if (g_net_message) {
        const char *msg = net_message();

        if (msg && msg[0])
            lv_label_set_text(g_net_message, msg);
        else
            lv_label_set_text(g_net_message, "");
    }
}

static void
build_network_tab(lv_obj_t *page)
{
    const struct playos_theme_styles *st = ts();
    int y = sh(0.02f);

    /* Wi-Fi state (updated by the timer). */
    g_net_state = lv_label_create(page);

    lv_label_set_text(g_net_state, "Not connected");
    lv_obj_set_pos(g_net_state, sh(0.02f), y);
    lv_obj_set_style_text_font(g_net_state, &lv_font_montserrat_20, 0);
    y += sh(0.04f);

    g_net_lan = lv_label_create(page);
    lv_label_set_text(g_net_lan, "");
    lv_obj_set_pos(g_net_lan, sh(0.02f), y);
    lv_obj_add_style(g_net_lan, st->text_secondary, 0);
    lv_obj_set_style_text_font(g_net_lan, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(g_net_lan, LV_OBJ_FLAG_HIDDEN);
    y += sh(0.03f);

    g_net_ip = lv_label_create(page);
    lv_label_set_text(g_net_ip, "");
    lv_obj_set_pos(g_net_ip, sh(0.02f), y);
    lv_obj_add_style(g_net_ip, st->text_secondary, 0);
    lv_obj_set_style_text_font(g_net_ip, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(g_net_ip, LV_OBJ_FLAG_HIDDEN);
    y += sh(0.03f);

    /* OSK passphrase mirror (shown only while the OSK is open). */
    g_net_pass_label = lv_label_create(page);
    lv_label_set_text(g_net_pass_label, "Passphrase");
    lv_obj_set_pos(g_net_pass_label, sh(0.02f), y);
    lv_obj_add_style(g_net_pass_label, st->text_secondary, 0);
    lv_obj_set_style_text_font(g_net_pass_label, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(g_net_pass_label, LV_OBJ_FLAG_HIDDEN);

    g_net_pass_value = lv_label_create(page);
    lv_label_set_text(g_net_pass_value, "-");
    lv_obj_align(g_net_pass_value, LV_ALIGN_TOP_RIGHT, -sh(0.02f), y);
    lv_obj_set_style_text_font(g_net_pass_value, &lv_font_montserrat_20, 0);
    lv_obj_add_flag(g_net_pass_value, LV_OBJ_FLAG_HIDDEN);
    y += sh(0.035f);

    g_net_pass_hint = lv_label_create(page);
    lv_label_set_text(g_net_pass_hint,
                      "Use the on-screen keyboard - Done commits, B cancels");
    lv_obj_set_pos(g_net_pass_hint, sh(0.02f), y);
    lv_obj_add_style(g_net_pass_hint, st->text_secondary, 0);
    lv_obj_set_style_text_font(g_net_pass_hint, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(g_net_pass_hint, LV_OBJ_FLAG_HIDDEN);
    y += sh(0.03f);

    /* AP list: scrollable, focus scrolls into view. */
    int list_h = sh(0.42f);

    g_net_list = lv_obj_create(page);
    lv_obj_set_size(g_net_list, lv_pct(100), list_h);
    lv_obj_set_pos(g_net_list, 0, y);
    lv_obj_set_flex_flow(g_net_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(g_net_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(g_net_list, LV_DIR_VER);
    lv_obj_add_flag(g_net_list, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_set_style_bg_opa(g_net_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_net_list, 0, 0);
    lv_obj_set_style_pad_all(g_net_list, 0, 0);
    lv_obj_set_style_pad_row(g_net_list, sh(0.008f), 0);
    y += list_h + sh(0.02f);

    /* Message + controls. */
    g_net_message = lv_label_create(page);
    lv_label_set_text(g_net_message, "");
    lv_obj_set_pos(g_net_message, sh(0.02f), y);
    lv_obj_set_style_text_font(g_net_message, &lv_font_montserrat_14, 0);
    y += sh(0.035f);

    lv_obj_t *rescan = lv_button_create(page);
    lv_obj_t *rescan_lbl = lv_label_create(rescan);

    lv_label_set_text(rescan_lbl, "Rescan");
    lv_obj_set_width(rescan_lbl, lv_pct(100));
    lv_obj_set_style_text_align(rescan_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(rescan_lbl);
    lv_obj_set_size(rescan, lv_pct(30), sh(0.055f));
    lv_obj_set_pos(rescan, sh(0.02f), y);
    lv_obj_add_style(rescan, st->surface, 0);
    lv_obj_add_style(rescan, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(rescan, net_rescan_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(rescan, back_key_cb, LV_EVENT_KEY, NULL);

    lv_obj_t *disc = lv_button_create(page);
    lv_obj_t *disc_lbl = lv_label_create(disc);

    lv_label_set_text(disc_lbl, "Disconnect");
    lv_obj_set_width(disc_lbl, lv_pct(100));
    lv_obj_set_style_text_align(disc_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(disc_lbl);
    lv_obj_set_size(disc, lv_pct(30), sh(0.055f));
    lv_obj_set_pos(disc, lv_pct(100) - lv_pct(30) - sh(0.02f), y);
    lv_obj_add_style(disc, st->surface, 0);
    lv_obj_add_style(disc, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_event_cb(disc, net_disconnect_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(disc, back_key_cb, LV_EVENT_KEY, NULL);

    y += sh(0.07f);

    lv_obj_t *hint = lv_label_create(page);

    lv_label_set_text(hint, "A connect   Rescan/Disconnect rows above   B back");
    lv_obj_set_pos(hint, sh(0.02f), y);
    lv_obj_add_style(hint, st->text_secondary, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);

    /* ── Fixed AP row pool (created once; the timer only updates them) ── */
    int row_h = sh(0.062f);

    g_net_status = lv_label_create(g_net_list);

    lv_label_set_text(g_net_status, "");
    lv_obj_add_style(g_net_status, st->text_secondary, 0);
    lv_obj_set_style_text_font(g_net_status, &lv_font_montserrat_20, 0);
    lv_obj_add_flag(g_net_status, LV_OBJ_FLAG_HIDDEN);
    g_net_last_status[0] = '\0';

    for (int i = 0; i < NET_POOL_ROWS; i++) {
        lv_obj_t *row = lv_button_create(g_net_list);

        lv_obj_set_size(row, lv_pct(100), row_h);
        lv_obj_add_style(row, st->surface, 0);
        lv_obj_add_style(row, st->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(row, net_row_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
        lv_obj_add_event_cb(row, back_key_cb, LV_EVENT_KEY, NULL);
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);

        for (int b = 0; b < 4; b++) {
            lv_obj_t *bar = lv_obj_create(row);

            lv_obj_set_size(bar, sh(0.008f), sh(0.015f) + b * sh(0.008f));
            lv_obj_align(bar, LV_ALIGN_LEFT_MID,
                         sh(0.02f) + b * sh(0.014f), sh(0.004f) * (3 - b));
            lv_obj_set_style_bg_color(bar, playos_theme_get()->panel, 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_50, 0);
            lv_obj_set_style_border_width(bar, 0, 0);
            g_net_row_bars[i][b] = bar;
        }

        g_net_row_ssid[i] = lv_label_create(row);

        lv_label_set_text(g_net_row_ssid[i], "");
        lv_obj_align(g_net_row_ssid[i], LV_ALIGN_LEFT_MID, sh(0.085f), 0);
        lv_obj_set_style_text_font(g_net_row_ssid[i], &lv_font_montserrat_20, 0);

        g_net_row_sec[i] = lv_label_create(row);

        lv_label_set_text(g_net_row_sec[i], "");
        lv_obj_align(g_net_row_sec[i], LV_ALIGN_RIGHT_MID, -sh(0.02f), 0);
        lv_obj_add_style(g_net_row_sec[i], st->text_secondary, 0);
        lv_obj_set_style_text_font(g_net_row_sec[i], &lv_font_montserrat_14, 0);

        g_net_rows[i] = row;
        reg(TAB_NETWORK, row);
    }

    /* Action buttons are focusables too (after the pool rows). */
    reg(TAB_NETWORK, rescan);
    reg(TAB_NETWORK, disc);

    g_net_last_count = -1;
    g_net_last_have_scanned = -1;
    net_refresh_rows(false);

    if (!g_net_timer)
        g_net_timer = lv_timer_create(net_timer_cb, 200, NULL);
    lv_timer_resume(g_net_timer);
}

/* ── Screen builder ────────────────────────────────────────────────────── */

static void
build_page(int tab)
{
    lv_obj_t *page = g_pages[tab];

    switch (tab) {
    case TAB_DISPLAY:    build_display_tab(page);    break;
    case TAB_AUDIO:      build_audio_tab(page);      break;
    case TAB_POWER:      build_power_tab(page);      break;
    case TAB_SYSTEM:     build_system_tab(page);     break;
    case TAB_NETWORK:    build_network_tab(page);    break;
    case TAB_INPUT:      input_tab(page);            break;
    case TAB_APPEARANCE: appearance_tab(page);       break;
    }
}

static void
tab_changed_cb(lv_event_t *e)
{
    (void)e;

    if (g_confirm)
        return;

    int tab = active_tab();

    if (!g_page_built[tab]) {
        build_page(tab);
        g_page_built[tab] = 1;
    }

    /* The diagnostic timer runs only while the Input tab is active. */
    if (g_input_timer) {
        if (tab == TAB_INPUT)
            lv_timer_resume(g_input_timer);
        else
            lv_timer_pause(g_input_timer);
    }

    /* The Network tab's scan/status/OSK timer runs only while visible. */
    if (g_net_timer) {
        if (tab == TAB_NETWORK)
            lv_timer_resume(g_net_timer);
        else
            lv_timer_pause(g_net_timer);
    }

    refill_group();
}

/* Shoulder-button tab switching (the raylib Settings used L1/R1 for tabs).
 * dir is -1 (L1) or +1 (R1); wraps around the strip. lv_tabview_set_active()
 * does not emit VALUE_CHANGED, so run the same side effects manually. */
void
lv_screen_settings_shoulder(int dir)
{
    if (!g_tv || !g_s)
        return;

    int tab = lv_tabview_get_tab_active(g_tv);
    int next = tab + dir;

    if (next < 0)
        next = TAB_COUNT - 1;
    if (next >= TAB_COUNT)
        next = 0;
    if (next == tab)
        return;

    lv_tabview_set_active(g_tv, (uint32_t)next, LV_ANIM_OFF);
    tab_changed_cb(NULL);
}

void
lv_screen_settings_create(struct playos_shell *s, lv_group_t *group)
{
    const struct playos_theme_styles *st = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();

    g_s = s;
    g_group = group;

    /* Re-entry: pause the per-tab timers and drop every widget pointer from
     * the previous visit. lv_obj_clean() has already freed those widgets, so
     * a running timer with a stale pointer is a use-after-free. */
    if (g_input_timer)
        lv_timer_pause(g_input_timer);
    if (g_net_timer)
        lv_timer_pause(g_net_timer);
    g_net_state      = NULL;
    g_net_lan        = NULL;
    g_net_ip         = NULL;
    g_net_pass_label = NULL;
    g_net_pass_value = NULL;
    g_net_pass_hint  = NULL;
    g_net_list       = NULL;
    g_net_message    = NULL;
    g_net_status     = NULL;
    g_input_raw      = NULL;
    g_input_mask     = NULL;
    g_input_lt       = NULL;
    g_input_rt       = NULL;

    for (int i = 0; i < TAB_COUNT; i++) {
        g_page_built[i] = 0;
        g_focus_count[i] = 0;
    }
    g_input_chip_count = 0;
    g_confirm = NULL;
    g_confirm_action = 0;

    lv_obj_add_style(scr, st->screen, 0);

    /* ── Header ── */
    lv_obj_t *header = lv_label_create(scr);

    lv_label_set_text(header, "Settings");
    lv_obj_set_width(header, lv_pct(100));
    lv_obj_set_pos(header, 0, sh(0.012f));
    lv_obj_set_style_text_align(header, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(header, &lv_font_montserrat_40, 0);

    /* ── Tabview ── */
    g_tv = lv_tabview_create(scr);

    lv_obj_set_size(g_tv, lv_pct(100), g_s->output_height - sh(0.075f));
    lv_obj_set_pos(g_tv, 0, sh(0.075f));
    lv_obj_add_style(g_tv, st->screen, 0);

    for (int i = 0; i < TAB_COUNT; i++)
        g_pages[i] = lv_tabview_add_tab(g_tv, g_tab_names[i]);

    /* Theme the tab bar (it is a buttonmatrix) from the active palette. */
    lv_obj_t *tab_bar = lv_tabview_get_tab_bar(g_tv);
    const struct playos_theme *t = playos_theme_get();

    lv_obj_set_style_bg_color(tab_bar, t->panel, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(tab_bar, t->accent,
                              LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(tab_bar, t->text, LV_PART_ITEMS);
    lv_obj_set_style_text_font(tab_bar, &lv_font_montserrat_20,
                               LV_PART_ITEMS);
    lv_obj_set_style_border_width(tab_bar, 0, 0);

    /* Content pages: transparent (the screen style shows through), vertical
     * scroll, and scroll-into-view on focus. */
    for (int i = 0; i < TAB_COUNT; i++) {
        lv_obj_set_style_bg_opa(g_pages[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(g_pages[i], 0, 0);
        lv_obj_set_scroll_dir(g_pages[i], LV_DIR_VER);
        lv_obj_add_flag(g_pages[i], LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    }

    lv_obj_add_event_cb(g_tv, tab_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(tab_bar, back_key_cb, LV_EVENT_KEY, NULL);

    /* Build the first page and focus the tab bar. */
    build_page(TAB_DISPLAY);
    g_page_built[TAB_DISPLAY] = 1;
    refill_group();

    PLAYOS_LOG_I("shell", "LVGL settings: screen built");
}

/**
 * media_bar.c — PlayOS Media Bar rail/column presentation (Sprint 28)
 *
 * One root scene: categories sit on a horizontal rail, the focused category
 * owns a vertical item column. Movement is eased; transitions set a busy
 * deadline so the shell's idle policy does not stutter them.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "ui_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MB_CATEGORY_PITCH_FRAC   0.16f
#define MB_ACTIVE_X_FRAC         0.44f
#define MB_CATEGORY_BASELINE_FRAC 0.34f
#define MB_CATEGORY_ICON_FRAC    0.25f
#define MB_CATEGORY_ICON_DIM_FRAC 0.16f
#define MB_ITEM_FOCUS_FRAC       0.71f
#define MB_ITEM_PITCH_FRAC       0.115f
#define MB_ITEM_ICON_FRAC        0.22f
#define MB_ITEM_ICON_DIM_FRAC    0.10f
#define MB_ITEM_LABEL_X_FRAC     0.53f
#define MB_ANIM_CATEGORY_S       0.25
#define MB_ANIM_ITEM_S           0.20
#define MB_REPEAT_DELAY_S        0.30
#define MB_REPEAT_RATE_S         0.09
#define MB_STICK_THRESHOLD       0.60f
#define MB_EASE_RATE             16.0f

static const char *const k_labels[MEDIA_BAR_CATEGORY_COUNT] = {
    "Games", "Settings", "Network", "System", "Power",
};

const char *
media_bar_category_label(int category)
{
    if (category < 0 || category >= MEDIA_BAR_CATEGORY_COUNT)
        return "";
    return k_labels[category];
}

int
media_bar_category_count(void)
{
    return MEDIA_BAR_CATEGORY_COUNT;
}

static float
rail_pitch(float h)
{
    return MEDIA_BAR_CATEGORY_COUNT > 1
               ? h * UI_RAIL_SPAN_FRAC / (float)(MEDIA_BAR_CATEGORY_COUNT - 1)
               : 0.0f;
}

static float
content_pitch(float w, int category)
{
    return w * (category == MEDIA_BAR_GAMES ? UI_GAME_CARD_W_FRAC
                                            : UI_CATEGORY_CARD_W_FRAC);
}

static float
clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static float
ease_toward(float current, float target, float dt)
{
    float k = 1.0f - expf(-MB_EASE_RATE * dt);
    return current + (target - current) * clamp01(k);
}

static float
frame_dt(const struct playos_shell *s)
{
    float dt = (float)s->frame_time;
    if (dt <= 0.0f || dt > 0.25f)
        dt = 1.0f / 60.0f;
    return dt;
}

static void
set_category(struct playos_shell *s, int category)
{
    struct media_bar_state *mb = &s->media_bar;

    if (category < 0)
        category = MEDIA_BAR_CATEGORY_COUNT - 1;
    if (category >= MEDIA_BAR_CATEGORY_COUNT)
        category = 0;
    if (category == mb->category)
        return;

    mb->category = category;
    mb->item = 0;
    if (category == MEDIA_BAR_GAMES) {
        int first = library_view_first_game_row(&s->library);
        if (first >= 0)
            mb->item = first;
    }
    mb->anim_until = s->elapsed_time + MB_ANIM_CATEGORY_S;
}

static void
move_category(struct playos_shell *s, int delta)
{
    int next = s->media_bar.category + delta;

    if (next < 0)
        next = MEDIA_BAR_CATEGORY_COUNT - 1;
    if (next >= MEDIA_BAR_CATEGORY_COUNT)
        next = 0;

    set_category(s, next);
}

static int
item_count(struct playos_shell *s, int category)
{
    switch (category) {
    case MEDIA_BAR_GAMES:
        return s->library.count;
    case MEDIA_BAR_SETTINGS:
        return 5;
    case MEDIA_BAR_NETWORK: {
        int n = 1; /* link state */
        if (net_have_scanned())
            n += net_ap_count();
        n += 2; /* Rescan, Disconnect */
        if (net_current_saved())
            n += 1; /* S48: Forget <ssid> */
        return n;
    }
    case MEDIA_BAR_SYSTEM:
        return 10; /* S47 + S21: updates, install, screenshot, about, screenshots, time, switch/log out */
    case MEDIA_BAR_POWER:
        return 3; /* S47 split: sleep, restart, power off */
    default:
        return 0;
    }
}

static void
item_text(struct playos_shell *s, int category, int idx,
          char *label, size_t labelsz, char *value, size_t valuesz)
{
    label[0] = '\0';
    value[0] = '\0';

    if (category == MEDIA_BAR_GAMES) {
        if (idx >= 0 && idx < s->library.count) {
            const struct library_row *row = &s->library.rows[idx];
            if (row->game < 0) {
                snprintf(label, labelsz, "%s",
                         library_group_label(row->group));
            } else {
                snprintf(label, labelsz, "%s",
                         s->game_names[row->game]);
                snprintf(value, valuesz, "%s",
                         s->game_versions[row->game]);
            }
        }
        return;
    }
    if (category == MEDIA_BAR_SETTINGS) {
        static const char *names[5] = {
            "Display", "Audio", "Power", "Input", "Appearance"
        };
        if (idx < 0 || idx > 4)
            return;
        snprintf(label, labelsz, "%s", names[idx]);
        if (idx == 0) {
            if (s->display_brightness_valid)
                snprintf(value, valuesz, "%d%%", s->display_brightness);
            else
                snprintf(value, valuesz, "--");
        } else if (idx == 1) {
            snprintf(value, valuesz, "ALSA");
        } else if (idx == 2) {
            const char *pname = "Balanced";
            if (s->power_info.active_profile == PLAYOS_PERF_PERFORMANCE)
                pname = "Performance";
            else if (s->power_info.active_profile == PLAYOS_PERF_POWER_SAVE)
                pname = "Power Save";
            snprintf(value, valuesz, "%s", pname);
        } else if (idx == 3) {
            snprintf(value, valuesz, "Diagnostic");
        } else {
            snprintf(value, valuesz, "%s", media_bar_theme_id());
        }
        return;
    }
    if (category == MEDIA_BAR_NETWORK) {
        int aps = net_have_scanned() ? net_ap_count() : 0;
        if (idx == 0) {
            const char *st = net_state();
            snprintf(label, labelsz, "Network");
            if (st && strcmp(st, "connected") == 0)
                snprintf(value, valuesz, "%s", net_ssid());
            else
                snprintf(value, valuesz, "%s", st ? st : "off");
        } else if (idx <= aps) {
            struct net_ap_view ap;
            net_ap_get(idx - 1, &ap);
            snprintf(label, labelsz, "%s", ap.ssid);
            /* S48: mark stored networks so the row explains why selecting it
             * will not ask for a key. */
            snprintf(value, valuesz, "%s%s - %d dBm", ap.security,
                     ap.saved ? " saved" : "", ap.dbm);
        } else if (idx == aps + 1) {
            snprintf(label, labelsz, "Rescan");
            snprintf(value, valuesz, "%s", net_scanning() ? "scanning" : "");
        } else if (idx == aps + 2) {
            snprintf(label, labelsz, "Disconnect");
        } else if (net_forget_pending()) {
            snprintf(label, labelsz, "Forget? A again");
        } else {
            const char *ssid = net_ssid();
            snprintf(label, labelsz, "Forget %.32s", ssid ? ssid : "");
        }
        return;
    }
    if (category == MEDIA_BAR_SYSTEM) {
        static const char *names[10] = {
            "Check for Update", "Apply Update", "Restart to Apply",
            "Install PlayOS", "Screenshot", "About", "Screenshots",
            "Date & Time", "Switch User", "Log Out"
        };
        const struct shell_update_flow *f = &s->update_flow;

        if (idx < 0 || idx > 9)
            return;
        snprintf(label, labelsz, "%s", names[idx]);
        if (idx == 0) {
            switch (f->phase) {
            case SHELL_UPDATE_CHECKING:
                snprintf(value, valuesz, "checking");
                break;
            case SHELL_UPDATE_AVAILABLE:
                snprintf(value, valuesz, "%s", f->version);
                break;
            case SHELL_UPDATE_DOWNLOADING:
                snprintf(value, valuesz, "%d%%", f->percent);
                break;
            case SHELL_UPDATE_STAGED:
                snprintf(value, valuesz, "%s",
                         f->version[0] ? f->version : "ready");
                break;
            case SHELL_UPDATE_APPLYING:
                snprintf(value, valuesz, "applying");
                break;
            case SHELL_UPDATE_APPLIED:
                snprintf(value, valuesz, "applied");
                break;
            case SHELL_UPDATE_ERROR:
                snprintf(value, valuesz, "%s", f->error);
                break;
            case SHELL_UPDATE_IDLE:
            default:
                snprintf(value, valuesz, "%s",
                         s->update_bundle_found ? "found" : "--");
                break;
            }
        } else if (idx == 1) {
            if (f->phase == SHELL_UPDATE_APPLYING)
                snprintf(value, valuesz, "applying");
            else if (f->phase == SHELL_UPDATE_APPLIED)
                snprintf(value, valuesz, "ready");
            else if (f->phase == SHELL_UPDATE_STAGED)
                snprintf(value, valuesz, "ready");
            else if (f->phase == SHELL_UPDATE_ERROR)
                snprintf(value, valuesz, "%s", f->error);
            else
                snprintf(value, valuesz, "%s",
                         s->update_bundle_found ? "ready" : "--");
        } else if (idx == 2) {
            snprintf(value, valuesz, "%s", f->applied ? "ready" : "--");
        } else if (idx == 3) {
            snprintf(value, valuesz, "%s", s->install_payload_present ? "USB" : "--");
        } else if (idx == 4) {
            snprintf(value, valuesz, "%s", s->screenshot_enabled ? "On" : "Off");
        } else if (idx == 8 || idx == 9) {
            snprintf(value, valuesz, "%s",
                     s->profile_signed_in && s->profile_name[0]
                         ? s->profile_name : "Sign in");
        }
        return;
    }
    if (category == MEDIA_BAR_POWER) {
        static const char *names[3] = { "Sleep", "Restart", "Power Off" };
        if (idx < 0 || idx > 2)
            return;
        snprintf(label, labelsz, "%s", names[idx]);
        if (idx == 0 && s->power_info.battery_percent >= 0)
            snprintf(value, valuesz, "%d%%", s->power_info.battery_percent);
        return;
    }
}

static void
move_item(struct playos_shell *s, int delta)
{
    struct media_bar_state *mb = &s->media_bar;
    int count = item_count(s, mb->category);
    int next;

    if (count <= 0)
        return;

    if (mb->category == MEDIA_BAR_GAMES) {
        next = library_view_step_game_row(&s->library, mb->item, delta);
    } else {
        next = mb->item + delta;
        if (next < 0)
            next = 0;
        if (next >= count)
            next = count - 1;
    }
    if (next != mb->item) {
        mb->item = next;
        mb->anim_until = s->elapsed_time + MB_ANIM_ITEM_S;
    }
}
static void
activate(struct playos_shell *s)
{
    struct media_bar_state *mb = &s->media_bar;
    int count = item_count(s, mb->category);

    if (mb->item < 0 || mb->item >= count)
        return;

    switch (mb->category) {
    case MEDIA_BAR_GAMES:
        if (mb->item >= 0 && mb->item < s->library.count) {
            int game = s->library.rows[mb->item].game;
            if (game >= 0) {
                s->selected_game_index = game;
                shell_switch_screen(s, SCREEN_GAME_DETAIL);
            }
        }
        break;
    case MEDIA_BAR_SETTINGS: {
        static const int tabs[5] = {
            SHELL_TAB_DISPLAY, SHELL_TAB_AUDIO, SHELL_TAB_POWER,
            SHELL_TAB_INPUT, SHELL_TAB_APPEARANCE
        };
        s->settings_pending_tab = tabs[mb->item];
        shell_switch_screen(s, SCREEN_SETTINGS);
        break;
    }
    case MEDIA_BAR_NETWORK: {
        int aps = net_have_scanned() ? net_ap_count() : 0;
        if (mb->item == 0) {
            net_rescan();
        } else if (mb->item <= aps) {
            net_cursor_set(mb->item - 1);
            net_select(mb->item - 1);
        } else if (mb->item == aps + 1) {
            net_rescan();
        } else if (mb->item == aps + 2) {
            net_disconnect();
        } else {
            net_forget(net_ssid());
        }
        break;
    }
    case MEDIA_BAR_SYSTEM:
        screen_system_activate(s, mb->item);
        break;
    case MEDIA_BAR_POWER:
        screen_power_activate(s, mb->item);
        break;
    default:
        break;
    }
}
void
media_bar_enter(struct playos_shell *s, int category)
{
    struct media_bar_state *mb = &s->media_bar;
    float h = (float)s->output_height;

    if (category >= 0 && category < MEDIA_BAR_CATEGORY_COUNT)
        mb->category = category;

    if (!mb->initialized) {
        mb->category = (category >= 0 && category < MEDIA_BAR_CATEGORY_COUNT)
                           ? category : MEDIA_BAR_GAMES;
        mb->item = 0;
        mb->category_offset = (float)mb->category * rail_pitch(h);
        mb->item_offset = 0.0f;
        mb->touch_last_x = 0.0f;
        mb->anim_until = 0.0;
        mb->repeat_next = 0.0;
        mb->repeat_dir = 0;
        mb->stick_x = 0;
        mb->stick_y = 0;
        mb->initialized = true;
    } else if (category >= 0 && category < MEDIA_BAR_CATEGORY_COUNT) {
        mb->item = 0;
        mb->anim_until = s->elapsed_time + MB_ANIM_CATEGORY_S;
    }

    {
        int count = item_count(s, mb->category);
        if (mb->item >= count)
            mb->item = (count > 0) ? count - 1 : 0;

        if (mb->category == MEDIA_BAR_GAMES) {
            if (mb->item < 0 || mb->item >= s->library.count ||
                s->library.rows[mb->item].game < 0) {
                int first = library_view_first_game_row(&s->library);
                mb->item = first >= 0 ? first : 0;
            }
        }
    }
}

static void
handle_repeat(struct playos_shell *s, int dir,
              bool pressed, bool held)
{
    struct media_bar_state *mb = &s->media_bar;

    if (pressed) {
        if (dir < 0) move_category(s, -1);
        else         move_category(s, 1);
        mb->repeat_dir = dir;
        mb->repeat_next = s->elapsed_time + MB_REPEAT_DELAY_S;
        return;
    }

    if (!held) {
        if (mb->repeat_dir == dir)
            mb->repeat_dir = 0;
        return;
    }

    if (mb->repeat_dir == dir && s->elapsed_time >= mb->repeat_next) {
        if (dir < 0) move_category(s, -1);
        else         move_category(s, 1);
        mb->repeat_next = s->elapsed_time + MB_REPEAT_RATE_S;
    }
}

static void
handle_vertical_repeat(struct playos_shell *s, int dir,
                       bool pressed, bool held)
{
    struct media_bar_state *mb = &s->media_bar;

    if (pressed) {
        move_item(s, dir < 0 ? -1 : 1);
        mb->repeat_dir = dir;
        mb->repeat_next = s->elapsed_time + MB_REPEAT_DELAY_S;
        return;
    }

    if (!held) {
        if (mb->repeat_dir == dir)
            mb->repeat_dir = 0;
        return;
    }

    if (mb->repeat_dir == dir && s->elapsed_time >= mb->repeat_next) {
        move_item(s, dir < 0 ? -1 : 1);
        mb->repeat_next = s->elapsed_time + MB_REPEAT_RATE_S;
    }
}

static void
handle_touch(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    PlayOSTouchPoint pts[PLAYOS_TOUCH_POINT_MAX];
    int n = playos_input_get_touch_state(pts, PLAYOS_TOUCH_POINT_MAX);

    if (n <= 0) {
        mb->touch_down = false;
        return;
    }
    if (net_kb_open())
        return;

    float tx = pts[0].x * w;
    float ty = pts[0].y * h;
    float pitch = content_pitch(w, mb->category);
    float focus_x = layout_content_focus_x(w);
    ui_rect content;
    layout_content_bounds(w, h, s->status_bar_mode, &content);

    if (!mb->touch_down) {
        mb->touch_down = true;
        mb->touch_last_x = tx;
        mb->touch_last_y = ty;

        int cat = layout_rail_hit_category(w, h, tx, ty,
                                           MEDIA_BAR_CATEGORY_COUNT,
                                           s->status_bar_mode);
        if (cat >= 0) {
            set_category(s, cat);
            return;
        }

        if (tx >= w * UI_CONTENT_LEFT_FRAC &&
            tx <= w * UI_CONTENT_RIGHT_FRAC &&
            ty >= content.y && ty <= content.y + content.h &&
            pitch > 0.0f) {
            int count = item_count(s, mb->category);
            int idx = layout_item_from_x(w, tx, mb->item_offset, pitch, count);
            if (count > 0) {
                bool header = false;
                if (mb->category == MEDIA_BAR_GAMES &&
                    idx < s->library.count &&
                    s->library.rows[idx].game < 0)
                    header = true;
                if (!header) {
                    mb->item = idx;
                    mb->anim_until = s->elapsed_time + MB_ANIM_ITEM_S;
                    activate(s);
                }
            }
        }
    } else if (pitch > 0.0f &&
               fabsf(tx - mb->touch_last_x) > pitch * 0.60f) {
        move_item(s, tx > mb->touch_last_x ? 1 : -1);
        mb->touch_last_x = tx;
    }
    (void)focus_x;
}

void
media_bar_update(struct playos_shell *s)
{
    struct media_bar_state *mb = &s->media_bar;
    float dt = frame_dt(s);
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float cat_target, item_target;
    float ax, ay;
    int sx, sy;

    if (s->power_confirm || s->update_restart_confirm ||
        shell_update_modal_visible(&s->update_flow)) {
        screen_system_update_modal(s);
        return;
    }

    /* S35: the system OSK owns input while search is open. */
    if (library_search_active(s)) {
        library_search_poll(s);
        return;
    }

    if (!mb->initialized)
        media_bar_enter(s, MEDIA_BAR_GAMES);

    if (mb->category == MEDIA_BAR_NETWORK) {
        net_tick();
        net_pass_poll();
        if (net_kb_open())
            return;
    }

    cat_target = (float)mb->category * rail_pitch(h);
    item_target = (float)mb->item * content_pitch(w, mb->category);
    if (s->reduce_motion) {
        mb->category_offset = cat_target;
        mb->item_offset = item_target;
        mb->anim_until = 0.0;
    } else {
        mb->category_offset = ease_toward(mb->category_offset, cat_target, dt);
        mb->item_offset = ease_toward(mb->item_offset, item_target, dt);
    }

    handle_repeat(s, -1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_UP));
    handle_repeat(s, 1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_DOWN));
    handle_vertical_repeat(s, -1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_LEFT));
    handle_vertical_repeat(s, 1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_RIGHT));

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1))
        move_category(s, -1);
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1))
        move_category(s, 1);

    ax = s->controller.axes[PLAYOS_AXIS_LEFT_X];
    ay = s->controller.axes[PLAYOS_AXIS_LEFT_Y];
    sx = (ax > MB_STICK_THRESHOLD) ? 1 : (ax < -MB_STICK_THRESHOLD) ? -1 : 0;
    sy = (ay > MB_STICK_THRESHOLD) ? 1 : (ay < -MB_STICK_THRESHOLD) ? -1 : 0;

    if (sy != 0 && sy != mb->stick_y)
        move_category(s, sy);
    mb->stick_y = sy;

    if (sx != 0 && sx != mb->stick_x)
        move_item(s, sx);
    mb->stick_x = sx;

    handle_touch(s, w, h);

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SELECT) &&
        mb->category == MEDIA_BAR_GAMES) {
        library_search_start(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        activate(s);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        if (mb->category == MEDIA_BAR_GAMES &&
            s->library.filter[0] != '\0') {
            library_search_clear(s);
        } else if (mb->category != MEDIA_BAR_GAMES) {
            set_category(s, MEDIA_BAR_GAMES);
        }
    }
}
bool
media_bar_busy(const struct playos_shell *s)
{
    return !s->reduce_motion && s->media_bar.initialized &&
           s->elapsed_time < s->media_bar.anim_until;
}

static void
draw_game_icon(struct playos_shell *s, int index,
               float x, float y, float size, float alpha)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    char initial[2];
    float ar, ag, ab;

    media_bar_accent_rgb(MEDIA_BAR_GAMES, &ar, &ag, &ab);

    if (screen_library_draw_icon(s, index, x, y, size, alpha))
        return;

    render_draw_rect_rounded(x, y, size, size, size * 0.12f,
                             ar * 0.18f, ag * 0.22f, ab * 0.32f,
                             alpha * 0.8f);

    initial[0] = (s->game_names[index][0] != '\0')
                     ? s->game_names[index][0] : '?';
    initial[1] = '\0';
    render_draw_text(initial, x + size * 0.30f, y + size * 0.22f,
                     size / 62.0f, t->text_r, t->text_g, t->text_b, alpha);
}

static float
focus_curve_f(const struct playos_shell *s, float dist)
{
    float f = 1.0f - dist;
    if (f < 0.0f)
        f = 0.0f;
    if (f > 1.0f)
        f = 1.0f;
    if (s->reduce_motion)
        return f >= 0.5f ? 1.0f : f;
    return f;
}

static void
draw_rail(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    const struct media_bar_theme *t = media_bar_theme_get();
    float pitch = rail_pitch(h);
    float focus_pos = pitch > 0.0f ? mb->category_offset / pitch : 0.0f;
    float cx = layout_rail_category_x(w);
    float base_scale = h / 240.0f * s->dpi_scale;

    /* Active category accent bar slides with the eased offset. */
    {
        float ar, ag, ab;
        media_bar_accent_rgb(mb->category, &ar, &ag, &ab);
        float bar_x = w * 0.026f;
        float bar_w = w * 0.0045f;
        float bar_h = h * 0.072f;
        float bar_y = h * UI_RAIL_FIRST_CY_FRAC + mb->category_offset - bar_h * 0.5f;
        render_draw_rect_rounded(bar_x, bar_y, bar_w, bar_h, bar_w * 0.5f,
                                 ar, ag, ab, 0.95f);
        if (!s->reduce_motion)
            ui_focus_halo(bar_x, bar_y, bar_w, bar_h, bar_w * 0.5f, 0.45f);
    }

    for (int i = 0; i < MEDIA_BAR_CATEGORY_COUNT; i++) {
        float cy = layout_rail_category_y(h, i, MEDIA_BAR_CATEGORY_COUNT);
        float f = focus_curve_f(s, fabsf((float)i - focus_pos));
        bool active = (i == mb->category);
        float size = h * ui_lerpf(UI_RAIL_ICON_DIM_FRAC,
                                  UI_RAIL_ICON_ACTIVE_FRAC,
                                  s->reduce_motion ? (active ? 1.0f : 0.0f) : f);
        float alpha = ui_lerpf(0.45f, 1.0f, s->reduce_motion
                                               ? (active ? 1.0f : 0.0f) : f);
        float label_scale = ui_font_scale(h, UI_FONT_META_FRAC);
        const char *label = k_labels[i];

        media_bar_category_icon(i, cx - size * 0.5f, cy - size * 0.5f,
                                size, alpha);

        if (active) {
            float ar, ag, ab;
            media_bar_accent_rgb(i, &ar, &ag, &ab);
            float lw = render_text_width(label, label_scale);
            render_draw_text_bold_clipped(label, cx - lw * 0.5f,
                                          cy + size * 0.5f + h * 0.010f,
                                          label_scale, w * 0.18f,
                                          ui_lerpf(t->text_r, ar, 0.15f),
                                          ui_lerpf(t->text_g, ag, 0.15f),
                                          ui_lerpf(t->text_b, ab, 0.15f),
                                          1.0f);
        } else {
            float lw = render_text_width(label, label_scale);
            render_draw_text_clipped(label, cx - lw * 0.5f,
                                     cy + size * 0.5f + h * 0.010f,
                                     label_scale, w * 0.18f,
                                     t->dim_r, t->dim_g, t->dim_b,
                                     alpha * 0.85f);
        }
    }
    (void)base_scale;
}

static void
draw_empty_content(struct playos_shell *s, const char *title,
                   const char *detail)
{
    int w = s->output_width;
    int h = s->output_height;
    const struct media_bar_theme *t = media_bar_theme_get();
    ui_rect content;
    layout_content_bounds((float)w, (float)h, s->status_bar_mode, &content);

    float pw = content.w * 0.62f;
    float ph = (float)h * 0.24f;
    float px = content.x + (content.w - pw) * 0.5f;
    float py = content.y + (content.h - ph) * 0.5f;
    ui_glass_panel(px, py, pw, ph, (float)h * UI_CARD_RADIUS_FRAC,
                   false, 0.85f);

    float ts = ui_font_scale((float)h, UI_FONT_HEADER_FRAC);
    float ds = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float tw = render_text_width_bold(title, ts);
    float dw = render_text_width(detail, ds);
    render_draw_text_bold_clipped(title, px + (pw - tw) * 0.5f,
                                  py + ph * 0.32f, ts, pw * 0.86f,
                                  t->text_r, t->text_g, t->text_b, 0.96f);
    render_draw_text_clipped(detail, px + (pw - dw) * 0.5f,
                             py + ph * 0.55f, ds, pw * 0.86f,
                             t->dim_r, t->dim_g, t->dim_b, 0.85f);
}

static void
draw_category_heading(struct playos_shell *s, float w, float h)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    ui_rect content;
    layout_content_bounds(w, h, s->status_bar_mode, &content);
    float title_scale = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float title_px = (float)render_font_size(title_scale);
    float ar, ag, ab;

    media_bar_accent_rgb(s->media_bar.category, &ar, &ag, &ab);
    render_draw_text_bold_clipped(
        media_bar_category_label(s->media_bar.category),
        content.x, content.y, title_scale, content.w * 0.6f,
        t->text_r, t->text_g, t->text_b, 0.98f);
    render_draw_rect_rounded(content.x, content.y + title_px * 1.18f,
                             content.w * 0.08f, h * 0.004f,
                             h * 0.002f, ar, ag, ab, 0.90f);
    (void)title_px;
}

static void
draw_search_chip(struct playos_shell *s, float w, float h)
{
    if (s->media_bar.category != MEDIA_BAR_GAMES)
        return;
    if (!s->library.filter[0] && !s->library_search_inflight)
        return;
    const struct media_bar_theme *t = media_bar_theme_get();
    ui_rect content;
    layout_content_bounds(w, h, s->status_bar_mode, &content);
    char chip[80];
    snprintf(chip, sizeof(chip), "Search: \"%s\"",
             s->library.filter[0] ? s->library.filter : "...");
    float scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float y = content.y + (float)render_font_size(
                       ui_font_scale(h, UI_FONT_HEADER_FRAC)) * 1.35f;
    render_draw_text_clipped(chip, content.x, y, scale, content.w * 0.5f,
                             t->text_r, t->text_g, t->text_b, 0.85f);
}

static void
draw_game_card(struct playos_shell *s, int row, int game,
               float w, float h, float pitch, bool active)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    struct media_bar_state *mb = &s->media_bar;
    float cx = layout_item_center_x(w, row, mb->item_offset, pitch);
    float cy = layout_content_focus_y(h);
    float focus_x = layout_content_focus_x(w);
    float dist = fabsf(cx - focus_x) / (pitch > 0.0f ? pitch : 1.0f);
    float f = focus_curve_f(s, dist);
    float scale = s->reduce_motion ? 1.0f
                                   : ui_lerpf(0.90f, 1.04f, f);
    float cw = w * UI_GAME_CARD_W_FRAC * scale;
    float ch = h * UI_GAME_CARD_H_FRAC * scale;
    float alpha = ui_lerpf(0.46f, 1.0f, f);

    if (cx + cw * 0.5f < w * UI_CONTENT_LEFT_FRAC - pitch * 0.5f ||
        cx - cw * 0.5f > w * UI_CONTENT_RIGHT_FRAC + pitch * 0.5f)
        return;

    float px = cx - cw * 0.5f;
    float py = cy - ch * 0.5f;
    ui_glass_panel(px, py, cw, ch, h * UI_CARD_RADIUS_FRAC, active, alpha);

    float pad = ch * 0.08f;
    float icon = ch * 0.46f;
    float ix = px + (cw - icon) * 0.5f;
    float iy = py + pad;
    draw_game_icon(s, game, ix, iy, icon, alpha);

    float name_scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float name_y = iy + icon + pad * 0.55f;
    render_draw_text_bold_clipped(s->game_names[game], px + pad, name_y,
                                  name_scale, cw - pad * 2.0f,
                                  t->text_r, t->text_g, t->text_b, alpha);
    const char *ver = s->game_versions[game];
    if (ver[0]) {
        char vline[96];
        snprintf(vline, sizeof(vline), "v%s", ver);
        render_draw_text_clipped(vline, px + pad,
                                 name_y + (float)render_font_size(name_scale) * 1.15f,
                                 meta_scale, cw - pad * 2.0f,
                                 t->dim_r, t->dim_g, t->dim_b,
                                 alpha * 0.9f);
    }
}

static void
draw_category_card(struct playos_shell *s, int idx, int count,
                   float w, float h, float pitch, bool active)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    struct media_bar_state *mb = &s->media_bar;
    float cx = layout_item_center_x(w, idx, mb->item_offset, pitch);
    float cy = layout_content_focus_y(h);
    float focus_x = layout_content_focus_x(w);
    float dist = fabsf(cx - focus_x) / (pitch > 0.0f ? pitch : 1.0f);
    float f = focus_curve_f(s, dist);
    float scale = s->reduce_motion ? 1.0f : ui_lerpf(0.90f, 1.04f, f);
    float cw = w * UI_CATEGORY_CARD_W_FRAC * scale;
    float ch = h * UI_CATEGORY_CARD_H_FRAC * scale;
    float alpha = ui_lerpf(0.46f, 1.0f, f);
    char label[160] = {0};
    char value[128] = {0};
    float ar, ag, ab;

    if (idx < 0 || idx >= count)
        return;
    if (cx + cw * 0.5f < w * UI_CONTENT_LEFT_FRAC - pitch * 0.5f ||
        cx - cw * 0.5f > w * UI_CONTENT_RIGHT_FRAC + pitch * 0.5f)
        return;

    item_text(s, mb->category, idx, label, sizeof(label),
              value, sizeof(value));
    media_bar_accent_rgb(mb->category, &ar, &ag, &ab);

    float px = cx - cw * 0.5f;
    float py = cy - ch * 0.5f;
    ui_glass_panel(px, py, cw, ch, h * UI_CARD_RADIUS_FRAC, active, alpha);

    float pad = ch * 0.11f;
    float isz = ch * 0.42f;
    media_bar_category_icon(mb->category, px + cw - isz - pad,
                            py + ch * 0.5f - isz * 0.5f, isz,
                            alpha * 0.28f);

    render_draw_rect_rounded(px + pad, py + pad, cw * 0.06f, h * 0.005f,
                             h * 0.0025f, ar, ag, ab, alpha * 0.9f);

    float label_scale = ui_font_scale(h, UI_FONT_FOCUS_FRAC);
    float value_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float label_y = py + ch * 0.42f;
    render_draw_text_bold_clipped(label, px + pad, label_y, label_scale,
                                  cw - pad * 2.0f,
                                  t->text_r, t->text_g, t->text_b, alpha);
    if (value[0]) {
        render_draw_text_clipped(value, px + pad,
                                 label_y + (float)render_font_size(label_scale) * 1.25f,
                                 value_scale, cw - pad * 2.0f,
                                 t->dim_r, t->dim_g, t->dim_b,
                                 alpha * 0.92f);
    }
    /* index hint bottom-right */
    char num[32];
    snprintf(num, sizeof(num), "%d/%d", idx + 1, count);
    float ns = ui_font_scale(h, UI_FONT_META_FRAC) * 0.85f;
    float nw = render_text_width(num, ns);
    render_draw_text(num, px + cw - pad - nw,
                     py + ch - pad - (float)render_font_size(ns),
                     ns, t->dim_r, t->dim_g, t->dim_b, alpha * 0.7f);
}

static void
draw_games_shelf(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    const struct media_bar_theme *t = media_bar_theme_get();
    float pitch = content_pitch(w, MEDIA_BAR_GAMES);
    float focus_x = layout_content_focus_x(w);
    float cy = layout_content_focus_y(h);
    float card_h = h * UI_GAME_CARD_H_FRAC;
    float header_scale = ui_font_scale(h, UI_FONT_META_FRAC);

    if (s->game_count <= 0) {
        draw_empty_content(s, "No games installed",
                           "Install a game from USB or push one with the SDK.");
        return;
    }
    if (s->library.count <= 0) {
        draw_empty_content(s, "No games match",
                           "Nothing matches the current search.");
        return;
    }

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s->library.count; i++) {
            const struct library_row *row = &s->library.rows[i];
            bool active = (i == mb->item);
            if ((pass == 0) == active)
                continue;

            if (row->game < 0) {
                float cx = layout_item_center_x(w, i, mb->item_offset, pitch);
                if (cx < w * UI_CONTENT_LEFT_FRAC - pitch * 0.5f ||
                    cx > w * UI_CONTENT_RIGHT_FRAC + pitch * 0.5f)
                    continue;
                const char *glabel = library_group_label(row->group);
                float gw = render_text_width(glabel, header_scale);
                render_draw_text_bold_clipped(
                    glabel, cx - gw * 0.5f,
                    cy - card_h * 0.5f - h * 0.055f,
                    header_scale, pitch * 1.2f,
                    t->dim_r, t->dim_g, t->dim_b, 0.72f);
                render_draw_rect(cx - pitch * 0.45f,
                                 cy - card_h * 0.5f - h * 0.022f,
                                 pitch * 0.9f, 1.0f,
                                 t->dim_r, t->dim_g, t->dim_b, 0.24f);
                continue;
            }
            draw_game_card(s, i, row->game, w, h, pitch, active);
        }
    }
    (void)focus_x;
}

static void
draw_category_shelf(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    int count = item_count(s, mb->category);
    float pitch = content_pitch(w, mb->category);

    if (count <= 0) {
        draw_empty_content(s, "Nothing here",
                           "This category has no actions right now.");
        return;
    }

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            bool active = (i == mb->item);
            if ((pass == 0) == active)
                continue;
            draw_category_card(s, i, count, w, h, pitch, active);
        }
    }
}

static void
draw_network_status(struct playos_shell *s, float w, float h)
{
    float scale = ui_font_scale(h, UI_FONT_META_FRAC);
    char line[128];
    float r = 0.68f, g = 0.75f, b = 0.86f;
    const struct media_bar_theme *t = media_bar_theme_get();
    ui_rect content;
    layout_content_bounds(w, h, s->status_bar_mode, &content);

    if (net_message_age() < 4.0 && net_message()[0]) {
        snprintf(line, sizeof(line), "%.90s", net_message());
        if (net_message_is_error()) {
            r = 1.0f; g = 0.55f; b = 0.55f;
        } else {
            r = 0.70f; g = 0.80f; b = 0.92f;
        }
    } else if (net_scanning() || !net_have_scanned()) {
        snprintf(line, sizeof(line), "Scanning...");
    } else if (net_ap_count() == 0) {
        snprintf(line, sizeof(line), "No networks found");
    } else if (strcmp(net_state(), "connected") == 0 && net_ssid()[0]) {
        snprintf(line, sizeof(line), "Connected: %.60s", net_ssid());
        r = 0.55f; g = 0.80f; b = 0.70f;
    } else if (strcmp(net_state(), "failed") == 0) {
        snprintf(line, sizeof(line), "Connection failed");
        r = 1.0f; g = 0.55f; b = 0.55f;
    } else {
        snprintf(line, sizeof(line), "%s", net_state());
    }

    render_draw_text_clipped(line, content.x + content.w * 0.42f,
                             content.y, scale, content.w * 0.58f,
                             r * 0.7f + t->dim_r * 0.3f,
                             g * 0.7f + t->dim_g * 0.3f,
                             b * 0.7f + t->dim_b * 0.3f, 0.95f);
}

static void
draw_category_hints(struct playos_shell *s)
{
    struct ui_hint hints[4];
    int n = 0;

    switch (s->media_bar.category) {
    case MEDIA_BAR_GAMES:
        hints[n++] = (struct ui_hint){ "A", "Open" };
        hints[n++] = (struct ui_hint){ "SELECT", "Search" };
        hints[n++] = (struct ui_hint){ "L1/R1", "Category" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case MEDIA_BAR_SETTINGS:
        hints[n++] = (struct ui_hint){ "A", "Open Panel" };
        hints[n++] = (struct ui_hint){ "L1/R1", "Category" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case MEDIA_BAR_NETWORK:
        hints[n++] = (struct ui_hint){ "A", "Connect / Action" };
        hints[n++] = (struct ui_hint){ "L1/R1", "Category" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case MEDIA_BAR_SYSTEM:
        hints[n++] = (struct ui_hint){ "A", "Run Action" };
        hints[n++] = (struct ui_hint){ "L1/R1", "Category" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    case MEDIA_BAR_POWER:
        hints[n++] = (struct ui_hint){ "A", "Select" };
        hints[n++] = (struct ui_hint){ "L1/R1", "Category" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    default:
        hints[n++] = (struct ui_hint){ "A", "Select" };
        hints[n++] = (struct ui_hint){ "B", "Back" };
        break;
    }
    ui_hint_bar_draw(s, hints, n);
}

void
media_bar_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    draw_rail(s, (float)w, (float)h);
    draw_category_heading(s, (float)w, (float)h);
    draw_search_chip(s, (float)w, (float)h);

    if (s->media_bar.category == MEDIA_BAR_GAMES)
        draw_games_shelf(s, (float)w, (float)h);
    else
        draw_category_shelf(s, (float)w, (float)h);

    if (s->media_bar.category == MEDIA_BAR_NETWORK)
        draw_network_status(s, (float)w, (float)h);

    draw_category_hints(s);

    if (s->power_confirm || s->update_restart_confirm ||
        shell_update_modal_visible(&s->update_flow))
        screen_system_draw_modal(s);
}

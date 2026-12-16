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
    float w = (float)s->output_width;

    if (category >= 0 && category < MEDIA_BAR_CATEGORY_COUNT)
        mb->category = category;

    if (!mb->initialized) {
        mb->category = (category >= 0 && category < MEDIA_BAR_CATEGORY_COUNT)
                           ? category : MEDIA_BAR_GAMES;
        mb->item = 0;
        mb->category_offset = (float)mb->category
                              * w * MB_CATEGORY_PITCH_FRAC;
        mb->item_offset = 0.0f;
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
    float focus_y = h * MB_ITEM_FOCUS_FRAC;
    float pitch = h * MB_ITEM_PITCH_FRAC;

    if (!mb->touch_down) {
        mb->touch_down = true;
        mb->touch_last_y = ty;

        if (ty > h * 0.24f && ty < h * 0.60f) {
            float active_x = w * MB_ACTIVE_X_FRAC;
            float cpitch = w * MB_CATEGORY_PITCH_FRAC;
            int best = mb->category;
            float bestd = 1.0e9f;
            for (int i = 0; i < MEDIA_BAR_CATEGORY_COUNT; i++) {
                float cx = active_x + (float)i * cpitch - mb->category_offset;
                float d = fabsf(tx - cx);
                if (d < bestd) { bestd = d; best = i; }
            }
            set_category(s, best);
        } else if (ty > h * 0.55f && ty < h * 0.95f) {
            int count = item_count(s, mb->category);
            int idx = (int)lroundf((ty - focus_y + mb->item_offset) / pitch);
            if (idx < 0) idx = 0;
            if (idx >= count) idx = count > 0 ? count - 1 : 0;
            if (count > 0) {
                if (mb->category == MEDIA_BAR_GAMES &&
                    idx < s->library.count &&
                    s->library.rows[idx].game < 0) {
                    /* header tap: no-op */
                } else {
                    mb->item = idx;
                    mb->anim_until = s->elapsed_time + MB_ANIM_ITEM_S;
                    activate(s);
                }
            }
        }
    } else if (fabsf(ty - mb->touch_last_y) > pitch * 0.60f) {
        move_item(s, ty > mb->touch_last_y ? 1 : -1);
        mb->touch_last_y = ty;
    }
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

    cat_target = (float)mb->category * w * MB_CATEGORY_PITCH_FRAC;
    item_target = (float)mb->item * h * MB_ITEM_PITCH_FRAC;
    if (s->reduce_motion) {
        mb->category_offset = cat_target;
        mb->item_offset = item_target;
        mb->anim_until = 0.0;
    } else {
        mb->category_offset = ease_toward(mb->category_offset, cat_target, dt);
        mb->item_offset = ease_toward(mb->item_offset, item_target, dt);
    }

    handle_repeat(s, -1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_LEFT));
    handle_repeat(s, 1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_RIGHT));
    handle_vertical_repeat(s, -1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_UP));
    handle_vertical_repeat(s, 1,
                  shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN),
                  shell_input_button_held(s, PLAYOS_BUTTON_DPAD_DOWN));

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1))
        move_category(s, -1);
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1))
        move_category(s, 1);

    ax = s->controller.axes[PLAYOS_AXIS_LEFT_X];
    ay = s->controller.axes[PLAYOS_AXIS_LEFT_Y];
    sx = (ax > MB_STICK_THRESHOLD) ? 1 : (ax < -MB_STICK_THRESHOLD) ? -1 : 0;
    sy = (ay > MB_STICK_THRESHOLD) ? 1 : (ay < -MB_STICK_THRESHOLD) ? -1 : 0;

    if (sx != 0 && sx != mb->stick_x)
        move_category(s, sx);
    mb->stick_x = sx;

    if (sy != 0 && sy != mb->stick_y)
        move_item(s, sy);
    mb->stick_y = sy;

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

    render_draw_rect(x, y, size, size,
                     ar * 0.18f, ag * 0.22f, ab * 0.32f, alpha * 0.8f);

    initial[0] = (s->game_names[index][0] != '\0')
                     ? s->game_names[index][0] : '?';
    initial[1] = '\0';
    render_draw_text(initial, x + size * 0.30f, y + size * 0.22f,
                     size / 62.0f, t->text_r, t->text_g, t->text_b, alpha);
}

/* Shared focus curve (Sprint 32). Reduce motion keeps the size/alpha steps
 * but removes the scale delta, so rows stay legible without movement. */
static float
focus_scale(const struct playos_shell *s, int dist)
{
    if (dist == 0 || s->reduce_motion)
        return 1.0f;
    return (dist == 1 || dist == -1) ? 0.82f : 0.68f;
}

static float
focus_alpha(int dist)
{
    if (dist == 0)
        return 1.0f;
    return (dist == 1 || dist == -1) ? 0.58f : 0.28f;
}

/* Two nested translucent rectangles: a soft halo plus the row wash. */
static void
focus_glow(const struct playos_shell *s, float x, float y,
           float w, float h, float alpha)
{
    float ar, ag, ab;
    float pad = s->output_height * 0.004f;

    media_bar_accent_rgb(s->media_bar.category, &ar, &ag, &ab);
    render_draw_rect(x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f,
                     ar, ag, ab, alpha * 0.45f);
    render_draw_rect(x, y, w, h, ar, ag, ab, alpha);
}

static void
draw_rail(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    const struct media_bar_theme *t = media_bar_theme_get();
    float active_x = w * MB_ACTIVE_X_FRAC;
    float baseline = h * MB_CATEGORY_BASELINE_FRAC;
    float pitch = w * MB_CATEGORY_PITCH_FRAC;
    float base = h / 240.0f * s->dpi_scale;

    for (int i = 0; i < MEDIA_BAR_CATEGORY_COUNT; i++) {
        float x = active_x + (float)i * pitch - mb->category_offset;
        int dist = i - mb->category;
        bool active = (dist == 0);
        float scale = focus_scale(s, dist);
        float alpha = focus_alpha(dist);
        float size = h * (active ? MB_CATEGORY_ICON_FRAC
                                 : MB_CATEGORY_ICON_DIM_FRAC) * scale;
        float label_scale = base * (active ? 0.42f : 0.32f);
        const char *label = k_labels[i];
        float label_w = render_text_width(label, label_scale);
        float icon_x = x - size * 0.5f;
        float icon_y = baseline - size * 0.5f;

        if (x < -pitch || x > w + pitch)
            continue;

        media_bar_category_icon(i, icon_x, icon_y, size, alpha);
        render_draw_text(label, x - label_w * 0.5f,
                         baseline + h * MB_CATEGORY_ICON_FRAC * 0.52f,
                         label_scale, t->text_r, t->text_g, t->text_b,
                         active ? 1.0f : 0.55f);
    }
}

static void
draw_game_row(struct playos_shell *s, int row, int game,
              float w, float h,
              float focus_y, float pitch, float label_x, float base,
              int active)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float y = focus_y + (float)row * pitch - s->media_bar.item_offset;
    int dist = row - s->media_bar.item;
    float scale = focus_scale(s, dist);
    float alpha = focus_alpha(dist);
    float size = h * (active ? MB_ITEM_ICON_FRAC
                             : MB_ITEM_ICON_DIM_FRAC) * scale;
    float label_scale = base * (active ? 0.58f : 0.46f);
    float icon_x = w * MB_ACTIVE_X_FRAC - size * 0.5f;
    float icon_y = y - size * 0.5f;
    float label_y = y - label_scale * 5.0f;
    const char *name = s->game_names[game];
    const char *version = s->game_versions[game];

    if (icon_y < -pitch || icon_y > h + pitch)
        return;

    draw_game_icon(s, game, icon_x, icon_y, size, alpha);

    if (active) {
        float tw = render_text_width(name, label_scale);
        float max_w = w - label_x - base * 2.0f;
        if (tw > max_w)
            tw = max_w;
        focus_glow(s, label_x - label_scale * 1.5f,
                   label_y - label_scale * 1.2f,
                   tw + label_scale * 3.0f,
                   label_scale * 9.0f, 0.16f);
    }

    render_begin_scissor((int)label_x, 0, (int)(w - label_x), (int)h);
    render_draw_text(name, label_x, label_y, label_scale,
                     t->text_r, t->text_g, t->text_b, alpha);
    if (version[0] != '\0') {
        render_draw_text(version, label_x,
                         label_y + label_scale * 11.0f,
                         label_scale * 0.62f,
                         t->dim_r, t->dim_g, t->dim_b, alpha * 0.9f);
    }
    render_end_scissor();
}

static void
draw_games_column(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    float focus_y = h * MB_ITEM_FOCUS_FRAC;
    float pitch = h * MB_ITEM_PITCH_FRAC;
    float label_x = w * MB_ITEM_LABEL_X_FRAC;
    float base = h / 240.0f * s->dpi_scale;

    if (s->game_count <= 0) {
        shell_draw_empty_state(s, "No games installed",
                               "Install a game from USB or push one with the SDK.",
                               "B: Back");
        return;
    }
    if (s->library.count <= 0) {
        shell_draw_empty_state(s, "No games match",
                               "Nothing matches the current search.",
                               "B: Clear search");
        return;
    }

    /* Draw the neighbours first, then the focused row, so the large active
     * icon is never painted over by an adjacent row. */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s->library.count; i++) {
            const struct library_row *row = &s->library.rows[i];
            bool active = (i == mb->item);
            if ((pass == 0) == active)
                continue;

            if (row->game < 0) {
                const struct media_bar_theme *t = media_bar_theme_get();
                float hs = base * 0.44f;
                float y = focus_y + (float)i * pitch - mb->item_offset;
                render_draw_text(library_group_label(row->group),
                                 label_x, y, hs,
                                 t->dim_r, t->dim_g, t->dim_b, 0.55f);
                continue;
            }

            draw_game_row(s, i, row->game, w, h, focus_y, pitch, label_x,
                          base, active);
        }
    }
}

static void
draw_category_column(struct playos_shell *s, float w, float h)
{
    struct media_bar_state *mb = &s->media_bar;
    const struct media_bar_theme *t = media_bar_theme_get();
    float focus_y = h * MB_ITEM_FOCUS_FRAC;
    float pitch = h * MB_ITEM_PITCH_FRAC;
    float label_x = w * MB_ITEM_LABEL_X_FRAC;
    float base = h / 240.0f * s->dpi_scale;
    int count = item_count(s, mb->category);

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < count; i++) {
            bool active = (i == mb->item);
            char label[160], value[128];
            float y = focus_y + (float)i * pitch - mb->item_offset;
            int dist = i - mb->item;
            float alpha = focus_alpha(dist);
            float label_scale = base * (active ? 0.58f : 0.46f);
            float value_scale = base * (active ? 0.42f : 0.34f);
            float label_y = y - label_scale * 5.0f;

            if ((pass == 0) == active)
                continue;
            if (y < -pitch || y > h + pitch)
                continue;

            item_text(s, mb->category, i, label, sizeof(label),
                      value, sizeof(value));

            if (active) {
                focus_glow(s, label_x - label_scale * 1.5f,
                           label_y - label_scale * 1.2f,
                           w - label_x - base * 2.0f,
                           label_scale * 9.0f, 0.16f);
            }

            render_begin_scissor((int)label_x, 0,
                                 (int)(w - label_x), (int)h);
            render_draw_text(label, label_x, label_y, label_scale,
                             t->text_r, t->text_g, t->text_b, alpha);
            if (value[0]) {
                float vw = render_text_width(value, value_scale);
                render_draw_text(value, w * 0.90f - vw,
                                 label_y + label_scale * 1.0f,
                                 value_scale, t->dim_r, t->dim_g, t->dim_b,
                                 alpha);
            }
            render_end_scissor();
        }
    }
}

static void
draw_network_status(struct playos_shell *s, float w, float h)
{
    float base = h / 240.0f * s->dpi_scale;
    float scale = base * 0.46f;
    char line[128];
    float r = 0.62f, g = 0.68f, b = 0.78f;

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

    render_draw_text(line, (w - render_text_width(line, scale)) * 0.5f,
                     h * 0.855f, scale, r, g, b, 0.95f);
}

static void
draw_category_hint(struct playos_shell *s, float w, float h)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    const char *hint;
    float base = h / 240.0f * s->dpi_scale;
    float scale = base * 0.52f;
    float tw;

    switch (s->media_bar.category) {
    case MEDIA_BAR_SETTINGS: hint = "A: OPEN PANEL    B: BACK"; break;
    case MEDIA_BAR_NETWORK:  hint = "A: CONNECT / ACTION    B: BACK"; break;
    case MEDIA_BAR_SYSTEM:   hint = "A: RUN ACTION    B: BACK"; break;
    default:                 hint = "D-PAD: NAVIGATE    A: SELECT"; break;
    }

    tw = render_text_width(hint, scale);
    render_draw_text(hint, (w - tw) * 0.5f, h * 0.90f,
                     scale, t->dim_r, t->dim_g, t->dim_b, 0.9f);
}

void
media_bar_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base;

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    base = h / 240.0f * s->dpi_scale;

    draw_rail(s, (float)w, (float)h);

    if (s->media_bar.category == MEDIA_BAR_GAMES)
        draw_games_column(s, (float)w, (float)h);
    else
        draw_category_column(s, (float)w, (float)h);

    if (s->media_bar.category == MEDIA_BAR_NETWORK)
        draw_network_status(s, (float)w, (float)h);

    if (s->media_bar.category == MEDIA_BAR_GAMES &&
        (s->library.filter[0] || s->library_search_inflight)) {
        char chip[64];
        snprintf(chip, sizeof(chip), "Search: \"%s\"",
                 s->library.filter[0] ? s->library.filter : "...");
        {
            float ar, ag, ab;
            media_bar_accent_rgb(MEDIA_BAR_GAMES, &ar, &ag, &ab);
            render_draw_text(chip, w * MB_ITEM_LABEL_X_FRAC, h * 0.52f,
                             base * 0.46f, ar, ag, ab, 0.95f);
        }
    }

    draw_category_hint(s, (float)w, (float)h);

    if (s->power_confirm || s->update_restart_confirm ||
        shell_update_modal_visible(&s->update_flow))
        screen_system_draw_modal(s);
}

/**
 * screen_developer.c — Developer Companion screen (Sprint 114)
 *
 * Dev-image only. Shows the developer-only services (SSH bring-up/Dropbear,
 * playos-devd) with enable/disable/restart controls and a Wi-Fi stack restart
 * action, reachable from System without needing an SSH shell.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "xmb_ui.h"
#include "layout_math.h"
#include "json_util.h"
#include "dev_model.h"

#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <stdio.h>
#include <string.h>
#include <unistd.h>

int
screen_developer_available(void)
{
    return access("/usr/bin/playos-ssh-bringup", X_OK) == 0 ||
           access("/usr/sbin/playos-devd", X_OK) == 0 ||
           access("/etc/playos/devd.enable", F_OK) == 0;
}

static void
dev_poll_status(struct playos_shell *s)
{
    s->dev_next_poll = s->elapsed_time + 1.0;

#ifdef PLAYOS_TRUSTED_IPC
    {
        char json[512];
        struct dev_status st;

        memset(&st, 0, sizeof(st));
        if (playos_trusted_dev_status(-1, json, sizeof(json)) == 0 &&
            dev_model_parse_status(json, &st) == 0) {
            s->dev_status_valid = 1;
        } else {
            s->dev_status_valid = 0;
        }
        s->dev_supported = st.supported;
        s->dev_ssh_supported = st.ssh_supported;
        s->dev_ssh_enabled = st.ssh_enabled;
        s->dev_ssh_running = st.ssh_running;
        s->dev_devd_supported = st.devd_supported;
        s->dev_devd_enabled = st.devd_enabled;
        s->dev_devd_running = st.devd_running;
    }
    {
        char net[512];

        if (playos_trusted_network_status(-1, net, sizeof(net)) == 0) {
            (void)json_util_get_string(net, "state", s->dev_net_state,
                                       sizeof(s->dev_net_state));
            (void)json_util_get_string(net, "ssid", s->dev_ssid,
                                       sizeof(s->dev_ssid));
            (void)json_util_get_string(net, "ip", s->dev_ip,
                                       sizeof(s->dev_ip));
        }
    }
#else
    s->dev_status_valid = 0;
#endif
}

void
screen_developer_enter(struct playos_shell *s)
{
    s->dev_cursor = 0;
    s->dev_status_valid = 0;
    s->dev_supported = 0;
    s->dev_ssh_supported = 0;
    s->dev_ssh_enabled = 0;
    s->dev_ssh_running = 0;
    s->dev_devd_supported = 0;
    s->dev_devd_enabled = 0;
    s->dev_devd_running = 0;
    s->dev_net_state[0] = '\0';
    s->dev_ssid[0] = '\0';
    s->dev_ip[0] = '\0';
    s->dev_next_poll = 0.0;
    dev_poll_status(s);
}

static void
dev_toast_failed(struct playos_shell *s, const char *what, const char *reason)
{
    char msg[128];

    snprintf(msg, sizeof(msg), "%s failed (%s)", what,
             (reason && reason[0]) ? reason : "error");
    shell_toast_push(s, msg, 2.8);
    shell_ui_tone_play(s, SHELL_TONE_ERROR);
    PLAYOS_LOG_W("shell", "developer: %s failed: %s", what,
                 (reason && reason[0]) ? reason : "error");
}

static void
dev_action_toggle(int kind, struct playos_shell *s)
{
    int is_ssh = (kind == DEV_ROW_SSH_TOGGLE);
    int next = is_ssh ? !s->dev_ssh_enabled : !s->dev_devd_enabled;
    char reason[32] = {0};
    int rc = -1;

#ifdef PLAYOS_TRUSTED_IPC
    rc = is_ssh
         ? playos_trusted_dev_set_ssh(-1, next, reason, sizeof(reason))
         : playos_trusted_dev_set_devd(-1, next, reason, sizeof(reason));
#else
    snprintf(reason, sizeof(reason), "unavailable");
#endif
    if (rc == 0) {
        if (is_ssh)
            s->dev_ssh_enabled = next;
        else
            s->dev_devd_enabled = next;
        shell_toast_push(s, is_ssh ? (next ? "SSH enabled" : "SSH disabled")
                                   : (next ? "Developer companion enabled"
                                           : "Developer companion disabled"),
                         2.2);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->dev_next_poll = 0.0;
        PLAYOS_LOG_I("shell", "developer: %s -> %s", is_ssh ? "ssh" : "devd",
                     next ? "on" : "off");
    } else {
        dev_toast_failed(s, is_ssh ? "SSH" : "Developer companion", reason);
    }
}

static void
dev_action_restart(int kind, struct playos_shell *s)
{
    int is_ssh = (kind == DEV_ROW_SSH_RESTART);
    char reason[32] = {0};
    int rc = -1;

#ifdef PLAYOS_TRUSTED_IPC
    rc = is_ssh
         ? playos_trusted_dev_restart_ssh(-1, reason, sizeof(reason))
         : playos_trusted_dev_restart_devd(-1, reason, sizeof(reason));
#else
    snprintf(reason, sizeof(reason), "unavailable");
#endif
    if (rc == 0) {
        shell_toast_push(s, is_ssh ? "Restarting SSH"
                                   : "Restarting developer companion", 2.2);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->dev_next_poll = 0.0;
        PLAYOS_LOG_I("shell", "developer: restart %s", is_ssh ? "ssh" : "devd");
    } else {
        dev_toast_failed(s, is_ssh ? "Restart SSH"
                                   : "Restart developer companion", reason);
    }
}

static void
dev_action_restart_network(struct playos_shell *s)
{
    char reason[32] = {0};
    int rc = -1;

#ifdef PLAYOS_TRUSTED_IPC
    rc = playos_trusted_dev_restart_network(-1, reason, sizeof(reason));
#else
    snprintf(reason, sizeof(reason), "unavailable");
#endif
    if (rc == 0) {
        shell_toast_push(s, "Restarting Wi-Fi", 2.5);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->dev_next_poll = 0.0;
        PLAYOS_LOG_I("shell", "developer: restart network");
    } else {
        dev_toast_failed(s, "Restart Wi-Fi", reason);
    }
}

void
screen_developer_update(struct playos_shell *s)
{
    int rows, kind;

    if (s->elapsed_time >= s->dev_next_poll)
        dev_poll_status(s);

    rows = dev_model_row_count(s->dev_ssh_supported, s->dev_devd_supported);
    if (rows < 1)
        rows = 1;
    if (s->dev_cursor < 0)
        s->dev_cursor = 0;
    if (s->dev_cursor >= rows)
        s->dev_cursor = rows - 1;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (s->dev_cursor == 0) {
            shell_topbar_focus_enter(s);
            return;
        }
        s->dev_cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (s->dev_cursor < rows - 1)
            s->dev_cursor++;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
        return;
    }

    if (!shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) &&
        !shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) &&
        !shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
        return;

    kind = dev_model_row_kind(s->dev_cursor, s->dev_ssh_supported,
                              s->dev_devd_supported);
    switch (kind) {
    case DEV_ROW_SSH_TOGGLE:
    case DEV_ROW_DEVD_TOGGLE:
        dev_action_toggle(kind, s);
        break;
    case DEV_ROW_SSH_RESTART:
    case DEV_ROW_DEVD_RESTART:
        dev_action_restart(kind, s);
        break;
    case DEV_ROW_NETWORK_RESTART:
        dev_action_restart_network(s);
        break;
    case DEV_ROW_NETWORK_INFO:
    default:
        s->dev_next_poll = 0.0;
        break;
    }
}

static void
dev_row_text(struct playos_shell *s, const char *label, const char *value,
             float x, float value_x, float y, float scale, float max_w,
             int selected)
{
    const struct shell_theme *t = shell_theme_get();

    render_draw_text_clipped(label, x, y, scale, value_x - x - 16.0f,
                             selected ? XMB_FOCUS_R : t->dim_r,
                             selected ? XMB_FOCUS_G : t->dim_g,
                             selected ? XMB_FOCUS_B : t->dim_b, 1.0f);
    render_draw_text_clipped(value, value_x, y, scale, max_w,
                             selected ? XMB_FOCUS_R : t->text_r,
                             selected ? XMB_FOCUS_G : t->text_g,
                             selected ? XMB_FOCUS_B : t->text_b, 1.0f);
}

void
screen_developer_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    float fw = (float)w;
    float fh = (float)h;
    float scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
    ui_rect safe;
    float panel_y, panel_h, row_x, value_x, max_w, row_y, step;
    int rows = dev_model_row_count(s->dev_ssh_supported, s->dev_devd_supported);
    char net_buf[160];

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(shell_theme_get()->bg_r, shell_theme_get()->bg_g,
                       shell_theme_get()->bg_b, 1.0f);
    shell_background_draw(s);
    xmb_draw_topbar(s, fh / 720.0f, shell_topbar_selected_nav(s));
    ui_header_draw(s, "Developer Companion",
                   "Dev-image services, shell access and networking");

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);
    panel_y = safe.y;
    panel_h = safe.h;
    ui_glass_panel(safe.x + fw * 0.04f, panel_y,
                   safe.w - fw * 0.08f, panel_h,
                   fh * UI_CARD_RADIUS_FRAC, false, 0.82f);

    row_x = safe.x + fw * 0.09f;
    value_x = safe.x + safe.w * 0.42f;
    max_w = safe.x + safe.w - value_x - fw * 0.07f;

    if (rows < 1) {
        const struct shell_theme *t = shell_theme_get();
        render_draw_text_clipped("No developer services present on this image",
                                 row_x, panel_y + panel_h * 0.25f, scale,
                                 max_w + value_x - row_x, t->text_r,
                                 t->text_g, t->text_b, 1.0f);
    } else {
        int shown = rows + 1;   /* header line + rows */
        step = panel_h * 0.78f / (float)shown;
        row_y = panel_y + panel_h * 0.10f;
        for (int i = 0; i < rows; i++) {
            int kind = dev_model_row_kind(i, s->dev_ssh_supported,
                                          s->dev_devd_supported);
            const char *label = "";
            char value[96] = "";

            switch (kind) {
            case DEV_ROW_SSH_TOGGLE:
                label = "SSH";
                snprintf(value, sizeof(value), "%s",
                         s->dev_ssh_enabled
                             ? (s->dev_ssh_running ? "On" : "On (starting)")
                             : "Off");
                break;
            case DEV_ROW_SSH_RESTART:
                label = "Restart SSH";
                snprintf(value, sizeof(value), "%s", "Restart");
                break;
            case DEV_ROW_DEVD_TOGGLE:
                label = "Developer companion";
                snprintf(value, sizeof(value), "%s",
                         s->dev_devd_enabled
                             ? (s->dev_devd_running ? "On" : "On (starting)")
                             : "Off");
                break;
            case DEV_ROW_DEVD_RESTART:
                label = "Restart developer companion";
                snprintf(value, sizeof(value), "%s", "Restart");
                break;
            case DEV_ROW_NETWORK_INFO:
                label = "Network";
                if (s->dev_ssid[0] && s->dev_ip[0])
                    snprintf(net_buf, sizeof(net_buf), "%s - %s",
                             s->dev_ssid, s->dev_ip);
                else if (s->dev_net_state[0])
                    snprintf(net_buf, sizeof(net_buf), "%s",
                             s->dev_net_state);
                else
                    snprintf(net_buf, sizeof(net_buf), "--");
                snprintf(value, sizeof(value), "%s", net_buf);
                break;
            case DEV_ROW_NETWORK_RESTART:
                label = "Restart Wi-Fi";
                snprintf(value, sizeof(value), "%s", "Restart");
                break;
            default:
                break;
            }
            dev_row_text(s, label, value, row_x, value_x, row_y, scale,
                         max_w, i == s->dev_cursor);
            row_y += step;
        }
    }

    {
        struct ui_hint hints[2] = { { "A", "Select" }, { "B", "Back" } };
        ui_hint_bar_draw(s, hints, 2);
    }
}

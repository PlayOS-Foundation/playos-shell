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
#include "shell_strings.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "xmb_ui.h"
#include "layout_math.h"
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
        shell_toast_push(s, is_ssh ? (next ? shell_str(SHELL_STR_SSH_ENABLED) : shell_str(SHELL_STR_SSH_DISABLED))
                                   : (next ? shell_str(SHELL_STR_DEVELOPER_COMPANION_ENABLED)
                                           : shell_str(SHELL_STR_DEVELOPER_COMPANION_DISABLED)),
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
        shell_toast_push(s, is_ssh ? shell_str(SHELL_STR_RESTARTING_SSH)
                                   : shell_str(SHELL_STR_RESTARTING_DEVELOPER_COMPANION), 2.2);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        s->dev_next_poll = 0.0;
        PLAYOS_LOG_I("shell", "developer: restart %s", is_ssh ? "ssh" : "devd");
    } else {
        dev_toast_failed(s, is_ssh ? "Restart SSH"
                                   : "Restart developer companion", reason);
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
    default:
        s->dev_next_poll = 0.0;
        break;
    }
}

bool
screen_developer_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

static void
dev_draw_card(struct playos_shell *s, float u, float x, float y, float w,
              float h, const char *label, const char *value, int focused)
{
    (void)s;
    float radius = 12.0f * u;
    float pad = 16.0f * u;
    float label_scale = xmb_font_scale(17.0f, u);
    float val_scale = xmb_font_scale(13.0f, u);
    float label_px = (float)render_font_size(label_scale);
    float val_px = (float)render_font_size(val_scale);
    float val_w = value && value[0]
                ? render_text_width_face(RENDER_FONT_MONO, value, val_scale)
                : 0.0f;
    float avail = w - 2.0f * pad - (val_w > 0.0f ? val_w + 12.0f * u : 0.0f);

    if (focused) {
        xmb_draw_glow(x + w * 0.5f, y + h * 0.5f, h * 0.85f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.30f);
        render_draw_rect_rounded(x, y, w, h, radius,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.95f);
        render_draw_rect_rounded_lines(x, y, w, h, radius, 2.0f * u,
                                       XMB_FOCUS_R, XMB_FOCUS_G,
                                       XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_rect_rounded(x, y, w, h, radius,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.55f);
        render_draw_rect_rounded_lines(x, y, w, h, radius, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.70f);
    }

    if (focused)
        xmb_draw_text_glow_face(RENDER_FONT_BODY_MEDIUM, label,
                                x + pad, y + (h - label_px) * 0.5f,
                                label_scale, XMB_GLOW_CYAN_R,
                                XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.22f);
    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, label,
                                  x + pad, y + (h - label_px) * 0.5f,
                                  label_scale, avail,
                                  focused ? XMB_FOCUS_R : XMB_ON_SURF_VAR_R,
                                  focused ? XMB_FOCUS_G : XMB_ON_SURF_VAR_G,
                                  focused ? XMB_FOCUS_B : XMB_ON_SURF_VAR_B,
                                  1.0f);
    if (value && value[0])
        render_draw_text_face(RENDER_FONT_MONO, value,
                              x + w - pad - val_w,
                              y + (h - val_px) * 0.5f, val_scale,
                              focused ? XMB_FOCUS_R : XMB_ON_SURF_R,
                              focused ? XMB_FOCUS_G : XMB_ON_SURF_G,
                              focused ? XMB_FOCUS_B : XMB_ON_SURF_B, 1.0f);
}

void
screen_developer_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    float u;
    float safe_x, safe_y, main_top, title_px, grid_top;
    float row_h, row_gap, row_y;
    int rows = dev_model_row_count(s->dev_ssh_supported, s->dev_devd_supported);

    if (w <= 0 || h <= 0)
        return;
    u = (float)h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    title_px = (float)render_font_size(xmb_font_scale(42.0f, u));

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    main_top = safe_y + 62.0f * u;
    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_DEVELOPER_COMPANION), safe_x,
                          main_top, xmb_font_scale(42.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY,
                          shell_str(SHELL_STR_DEV_IMAGE_SERVICES_AND_SHELL_ACCESS),
                          safe_x, main_top + title_px + 6.0f * u,
                          xmb_font_scale(15.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    grid_top = main_top + title_px + 40.0f * u;
    row_gap = 10.0f * u;
    row_h = 56.0f * u;
    if (rows > 0) {
        float avail = (float)h - safe_y - 90.0f * u - grid_top;
        float fit = (avail - (float)(rows - 1) * row_gap) / (float)rows;
        if (fit > 4.0f * u && fit < row_h)
            row_h = fit;
        if (row_h > 70.0f * u)
            row_h = 70.0f * u;
    }
    row_y = grid_top;

    if (rows < 1) {
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_NO_DEVELOPER_SERVICES_PRESENT_ON_THIS_IMAGE),
                              safe_x, row_y, xmb_font_scale(17.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 1.0f);
    } else {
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
            default:
                break;
            }
            dev_draw_card(s, u, safe_x, row_y, (float)w - 2.0f * safe_x,
                          row_h, label, value,
                          i == s->dev_cursor && !s->topbar_focus);
            row_y += row_h + row_gap;
        }
    }

}

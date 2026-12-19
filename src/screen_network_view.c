/**
 * screen_network_view.c — OpenXMB Network screen (Sprint 71)
 *
 * Presentation only: the Wi-Fi scan/status/connect/OSK model lives in
 * screen_network.c and its state in s->network (shell_network_state).
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "playos/playos_logging.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define NET_VIEW_ROW_H   48.0f
#define NET_VIEW_GAP      6.0f
#define NET_VIEW_PITCH   (NET_VIEW_ROW_H + NET_VIEW_GAP)

static int
network_row_count(struct playos_shell *s)
{
    return net_ap_count(s) + 2 + (net_current_saved(s) ? 1 : 0);
}

static int
network_visible_rows(const struct playos_shell *s, float u)
{
    float h = (float)s->output_height;
    float safe_y = XMB_SAFE_Y * u;
    float title_px = (float)render_font_size(xmb_font_scale(42.0f, u));
    float card_top = safe_y + 62.0f * u + title_px + 34.0f * u;
    float list_top = card_top + 118.0f * u + 24.0f * u;
    float footer_top = h - XMB_SAFE_Y * u - XMB_HINT_CIRCLE * u - 12.0f * u;
    float avail = footer_top - list_top;
    int rows = avail > 0.0f ? (int)(avail / (NET_VIEW_PITCH * u)) : 1;

    if (rows < 1)
        rows = 1;
    if (rows > 6)
        rows = 6;
    return rows;
}

static int
bars_for_dbm(int dbm)
{
    if (dbm >= -55) return 4;
    if (dbm >= -65) return 3;
    if (dbm >= -75) return 2;
    if (dbm >= -85) return 1;
    return 0;
}

void
screen_network_view_enter(struct playos_shell *s)
{
    net_enter(s);
}

bool
screen_network_view_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_network_view_update(struct playos_shell *s)
{
    struct shell_network_state *n = &s->network;
    int rows, apc, visible;

    net_tick(s);
    net_pass_poll(s);
    if (net_kb_open(s))
        return;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    rows = network_row_count(s);
    apc = net_ap_count(s);
    if (n->view_cursor < 0)
        n->view_cursor = 0;
    if (n->view_cursor >= rows)
        n->view_cursor = rows > 0 ? rows - 1 : 0;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (n->view_cursor > 0)
            n->view_cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (n->view_cursor + 1 < rows)
            n->view_cursor++;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    }

    visible = network_visible_rows(s, (float)s->output_height / 720.0f);
    n->visible = visible;
    if (n->view_cursor < n->view_top)
        n->view_top = n->view_cursor;
    if (n->view_cursor >= n->view_top + visible)
        n->view_top = n->view_cursor - visible + 1;
    if (n->view_top > rows - visible) {
        n->view_top = rows - visible;
        if (n->view_top < 0)
            n->view_top = 0;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        net_rescan(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        net_disconnect(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        int row = n->view_cursor;

        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        if (row < apc) {
            net_select(s, row);
        } else if (row == apc) {
            net_rescan(s);
        } else if (row == apc + 1) {
            net_disconnect(s);
        } else if (net_current_saved(s)) {
            net_forget(s, net_ssid(s));
        }
    }
}

static void
network_state_line(struct playos_shell *s, char *out, size_t outsz)
{
    const char *st = net_state(s);
    const char *ssid = net_ssid(s);

    if (st && strcmp(st, "connected") == 0 && ssid && ssid[0])
        snprintf(out, outsz, "Connected - %s", ssid);
    else if (st && strcmp(st, "connecting") == 0)
        snprintf(out, outsz, "Connecting...");
    else if (st && strcmp(st, "failed") == 0)
        snprintf(out, outsz, "Connection failed");
    else
        snprintf(out, outsz, "Not connected");
}

static void
draw_connection_card(struct playos_shell *s, float u, float x, float y,
                     float w, float h)
{
    float pad = 24.0f * u;
    float state_scale = xmb_font_scale(22.0f, u);
    float state_px = (float)render_font_size(state_scale);
    float info_scale = xmb_font_scale(15.0f, u);
    float mono_scale = xmb_font_scale(13.0f, u);
    float mono_px = (float)render_font_size(mono_scale);
    float radius = 16.0f * u;
    char line[160];
    char ip[64];

    render_draw_rect_rounded(x, y, w, h, radius,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.72f);
    render_draw_rect_rounded_lines(x, y, w, h, radius, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.85f);

    network_state_line(s, line, sizeof(line));
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, line,
                                  x + pad, y + 16.0f * u, state_scale,
                                  w - 2.0f * pad, XMB_ON_SURF_R,
                                  XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    if (net_scanning(s)) {
        const char *scanning = "Scanning...";
        float tw = render_text_width_face(RENDER_FONT_MONO, scanning,
                                          mono_scale);
        render_draw_text_face(RENDER_FONT_MONO, scanning,
                              x + w - pad - tw,
                              y + 16.0f * u + (state_px - mono_px) * 0.5f,
                              mono_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                              XMB_PRIMARY_B, 0.95f);
    } else if (!net_have_scanned(s)) {
        const char *hint = "Press Y to scan";
        float tw = render_text_width_face(RENDER_FONT_MONO, hint,
                                          mono_scale);
        render_draw_text_face(RENDER_FONT_MONO, hint,
                              x + w - pad - tw,
                              y + 16.0f * u + (state_px - mono_px) * 0.5f,
                              mono_scale, XMB_OUTLINE_R, XMB_OUTLINE_G,
                              XMB_OUTLINE_B, 0.90f);
    }

    snprintf(ip, sizeof(ip), "IP %s", net_ip(s)[0] ? net_ip(s) : "--");
    render_draw_text_face(RENDER_FONT_MONO, ip, x + pad,
                          y + 52.0f * u, info_scale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (net_lan_ip(s)[0]) {
        const char *lan = net_lan_ip(s);
        char lan_line[96];
        float tw;

        snprintf(lan_line, sizeof(lan_line), "LAN %s", lan);
        tw = render_text_width_face(RENDER_FONT_MONO, lan_line, info_scale);
        render_draw_text_face(RENDER_FONT_MONO, lan_line,
                              x + w - pad - tw, y + 52.0f * u,
                              info_scale, XMB_ON_SURF_VAR_R,
                              XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    }

    if (net_message(s)[0]) {
        float mr = net_message_is_error(s) ? 1.00f : XMB_ON_SURF_VAR_R;
        float mg = net_message_is_error(s) ? 0.62f : XMB_ON_SURF_VAR_G;
        float mb = net_message_is_error(s) ? 0.45f : XMB_ON_SURF_VAR_B;
        render_draw_text_face_clipped(RENDER_FONT_BODY, net_message(s),
                                      x + pad, y + 82.0f * u,
                                      xmb_font_scale(14.0f, u),
                                      w - 2.0f * pad, mr, mg, mb, 0.95f);
    }
}

static void
draw_ap_bars(float x, float cy, float u, int dbm)
{
    int bars = bars_for_dbm(dbm);
    float bw = 4.0f * u;
    float gap = 3.5f * u;
    float max_h = 22.0f * u;

    for (int b = 0; b < 4; b++) {
        float bh = max_h * (float)(b + 1) / 4.0f;
        float bx = x + (float)b * (bw + gap);
        float alpha = b < bars ? 0.95f : 0.35f;
        float r = b < bars ? XMB_PRIMARY_R : XMB_OUTLINE_VAR_R;
        float g = b < bars ? XMB_PRIMARY_G : XMB_OUTLINE_VAR_G;
        float bl = b < bars ? XMB_PRIMARY_B : XMB_OUTLINE_VAR_B;

        render_draw_rect(bx, cy - max_h * 0.5f + (max_h - bh), bw, bh,
                         r, g, bl, alpha);
    }
}

static void
draw_list_row(struct playos_shell *s, float u, float x, float y, float w,
              float h, int row, int ap_count, int focused)
{
    float radius = 12.0f * u;
    float pad = 20.0f * u;
    float label_scale = xmb_font_scale(17.0f, u);
    float meta_scale = xmb_font_scale(13.0f, u);
    char label[128];
    char meta[64] = {0};

    if (focused) {
        xmb_draw_glow(x + w * 0.5f, y + h * 0.5f, h * 0.75f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.28f);
        render_draw_rect_rounded(x, y, w, h, radius,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.88f);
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

    if (row < ap_count) {
        struct net_ap_view ap;
        float lx;
        float meta_w = 0.0f;

        net_ap_get(s, row, &ap);
        draw_ap_bars(x + pad, y + h * 0.5f, u, ap.dbm);
        lx = x + pad + 36.0f * u;

        snprintf(meta, sizeof(meta), "%s%s", ap.security,
                 ap.saved ? "  saved" : "");
        meta_w = render_text_width_face(RENDER_FONT_BODY_MEDIUM, meta,
                                        meta_scale);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, meta,
                              x + w - pad - meta_w,
                              y + (h - (float)render_font_size(meta_scale))
                                  * 0.5f,
                              meta_scale, XMB_OUTLINE_R, XMB_OUTLINE_G,
                              XMB_OUTLINE_B, 0.95f);
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, ap.ssid,
                                      lx,
                                      y + (h - (float)render_font_size(
                                          label_scale)) * 0.5f,
                                      label_scale,
                                      x + w - pad - meta_w - 16.0f * u - lx,
                                      focused ? XMB_ON_SURF_R
                                              : XMB_ON_SURF_VAR_R,
                                      focused ? XMB_ON_SURF_G
                                              : XMB_ON_SURF_VAR_G,
                                      focused ? XMB_ON_SURF_B
                                              : XMB_ON_SURF_VAR_B,
                                      1.0f);
        return;
    }

    if (row == ap_count) {
        snprintf(label, sizeof(label), "Rescan");
        if (net_scanning(s))
            snprintf(meta, sizeof(meta), "scanning");
    } else if (row == ap_count + 1) {
        snprintf(label, sizeof(label), "Disconnect");
    } else if (net_forget_pending(s)) {
        snprintf(label, sizeof(label), "Forget? A again");
    } else {
        snprintf(label, sizeof(label), "Forget %.32s", net_ssid(s));
    }

    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, label,
                                  x + pad,
                                  y + (h - (float)render_font_size(
                                      label_scale)) * 0.5f,
                                  label_scale, w - 2.0f * pad - 120.0f * u,
                                  focused ? XMB_ON_SURF_R
                                          : XMB_ON_SURF_VAR_R,
                                  focused ? XMB_ON_SURF_G
                                          : XMB_ON_SURF_VAR_G,
                                  focused ? XMB_ON_SURF_B
                                          : XMB_ON_SURF_VAR_B,
                                  1.0f);
    if (meta[0]) {
        float mw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, meta,
                                          meta_scale);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, meta,
                              x + w - pad - mw,
                              y + (h - (float)render_font_size(meta_scale))
                                  * 0.5f,
                              meta_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                              XMB_PRIMARY_B, 0.95f);
    }
}

static void
draw_passphrase_card(struct playos_shell *s, float u, float x, float y,
                     float w, float h)
{
    float pad = 24.0f * u;
    float label_scale = xmb_font_scale(15.0f, u);
    float pass_scale = xmb_font_scale(26.0f, u);
    float mono_scale = xmb_font_scale(13.0f, u);
    char title[96];

    render_draw_rect_rounded(x, y, w, h, 16.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.78f);
    render_draw_rect_rounded_lines(x, y, w, h, 16.0f * u, 1.0f * u,
                                   XMB_OUTLINE_R, XMB_OUTLINE_G,
                                   XMB_OUTLINE_B, 0.85f);

    snprintf(title, sizeof(title), "Passphrase for %.48s",
             s->network.pass_ap.ssid[0] ? s->network.pass_ap.ssid : "network");
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, title, x + pad,
                          y + 20.0f * u, label_scale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    render_draw_text_face(RENDER_FONT_MONO, net_pass_masked(s), x + pad,
                          y + 52.0f * u, pass_scale,
                          XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, "Use the on-screen keyboard",
                          x + pad, y + 102.0f * u, label_scale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    render_draw_text_face(RENDER_FONT_MONO, "Done commits   B cancels",
                          x + pad, y + 126.0f * u, mono_scale,
                          XMB_OUTLINE_R, XMB_OUTLINE_G, XMB_OUTLINE_B, 0.90f);
}

void
screen_network_view_draw(struct playos_shell *s)
{
    static const struct xmb_hint_item hints[4] = {
        { "A", "Select", 0, 1 },
        { "B", "Back", 0, 0 },
        { "Y", "Rescan", 0, 0 },
        { "X", "Disconnect", 0, 0 },
    };
    struct shell_network_state *n = &s->network;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;
    float safe_x, safe_y, main_top, title_px, card_top, card_h;
    float list_top, list_bottom;
    int apc, rows, visible, row_top, row_last;

    if (w <= 0 || h <= 0)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    title_px = (float)render_font_size(xmb_font_scale(42.0f, u));

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, 2);

    main_top = safe_y + 62.0f * u;
    render_draw_text_face(RENDER_FONT_DISPLAY, "Network", safe_x,
                          main_top, xmb_font_scale(42.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, "Wi-Fi & connection",
                          safe_x, main_top + title_px + 6.0f * u,
                          xmb_font_scale(15.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    card_top = main_top + title_px + 34.0f * u;
    card_h = 118.0f * u;
    draw_connection_card(s, u, safe_x, card_top, w - 2.0f * safe_x, card_h);

    list_top = card_top + card_h + 24.0f * u;
    list_bottom = h - XMB_SAFE_Y * u - XMB_HINT_CIRCLE * u - 12.0f * u;

    if (net_kb_open(s)) {
        float ph = 154.0f * u;
        if (list_top + ph > list_bottom)
            ph = list_bottom - list_top;
        draw_passphrase_card(s, u, safe_x, list_top,
                             w - 2.0f * safe_x, ph);
        return;
    }

    apc = net_ap_count(s);
    rows = network_row_count(s);
    visible = network_visible_rows(s, u);
    n->visible = visible;
    if (n->view_cursor < 0)
        n->view_cursor = 0;
    if (n->view_cursor >= rows)
        n->view_cursor = rows > 0 ? rows - 1 : 0;
    if (n->view_top < 0)
        n->view_top = 0;
    if (n->view_top > rows - visible) {
        n->view_top = rows - visible;
        if (n->view_top < 0)
            n->view_top = 0;
    }
    if (n->view_cursor < n->view_top)
        n->view_top = n->view_cursor;
    if (n->view_cursor >= n->view_top + visible)
        n->view_top = n->view_cursor - visible + 1;

    row_top = n->view_top;
    row_last = row_top + visible;
    if (row_last > rows)
        row_last = rows;

    for (int r = row_top; r < row_last; r++) {
        float ry = list_top
                 + (float)(r - row_top) * NET_VIEW_PITCH * u;
        draw_list_row(s, u, safe_x, ry, w - 2.0f * safe_x,
                      NET_VIEW_ROW_H * u, r, apc,
                      r == n->view_cursor);
    }

    xmb_draw_hint_row(s, u, hints, 4);
}

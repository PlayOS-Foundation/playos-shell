/**
 * screen_network_view.c — OpenXMB Network screen (S71; Stitch parity S78)
 *
 * Presentation only: the Wi-Fi scan/status/connect/OSK model lives in
 * screen_network.c and its state in s->network (shell_network_state).
 * Layout follows the Stitch "Network" screen: header + filter tabs + active
 * connection spotlight + four service cards; the Wi-Fi tab keeps the live AP
 * list/actions, while Downloads and Cloud & Remote are clearly marked
 * placeholders until their backends exist.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define NET_WIFI_ROW_H    52.0f
#define NET_WIFI_ROW_GAP   8.0f
#define NET_WIFI_PITCH   (NET_WIFI_ROW_H + NET_WIFI_ROW_GAP)
#define NET_WIFI_HEAD_H   34.0f
#define NET_WIFI_LEFT_FRAC 0.52f
#define NET_CARD_H_OVERVIEW 160.0f

#define NET_TAB_OVERVIEW  0
#define NET_TAB_WIFI      1
#define NET_TAB_DOWNLOADS 2
#define NET_TAB_CLOUD     3
#define NET_TAB_COUNT     4
#define NET_CARD_COUNT    4

#define NET_HEADER_Y_OFF     54.0f
#define NET_SPOT_Y_OFF       112.0f
#define NET_SPOT_H_OVERVIEW  230.0f

static int
network_row_count(struct playos_shell *s)
{
    return net_ap_count(s) + 2 + (net_current_saved(s) ? 1 : 0);
}

static int
network_visible_rows(const struct playos_shell *s, float u)
{
    float h = (float)s->output_height;
    float content_y = XMB_SAFE_Y * u + NET_SPOT_Y_OFF * u;
    float panel_y = content_y + (NET_WIFI_HEAD_H + 8.0f) * u;
    float footer_top = h - XMB_SAFE_Y * u - 12.0f * u;
    float avail = footer_top - panel_y - 24.0f * u;
    int rows = avail > 0.0f ? (int)(avail / (NET_WIFI_PITCH * u)) : 1;

    if (rows < 1)
        rows = 1;
    if (rows > 8)
        rows = 8;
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

static const char *
network_status_short(struct playos_shell *s)
{
    const char *st = net_state(s);

    if (st && strcmp(st, "connected") == 0)
        return "Connected";
    if (st && strcmp(st, "connecting") == 0)
        return "Connecting";
    if (st && strcmp(st, "failed") == 0)
        return "Failed";
    return "Offline";
}

static int
network_is_connected(struct playos_shell *s)
{
    const char *st = net_state(s);
    return st && strcmp(st, "connected") == 0;
}

void
screen_network_view_enter(struct playos_shell *s)
{
    net_enter(s);
    s->network.view_tab = NET_TAB_OVERVIEW;
    s->network.view_card = 0;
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

    if (n->view_tab < 0 || n->view_tab >= NET_TAB_COUNT)
        n->view_tab = NET_TAB_OVERVIEW;
    if (n->view_card < 0 || n->view_card >= NET_CARD_COUNT)
        n->view_card = 0;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        if (n->view_tab != NET_TAB_OVERVIEW) {
            n->view_tab = NET_TAB_OVERVIEW;
            shell_ui_tone_play(s, SHELL_TONE_BACK);
        } else {
            shell_switch_screen(s, SCREEN_HOME);
        }
        return;
    }

    if (n->view_tab != NET_TAB_WIFI) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            shell_topbar_focus_enter(s);
            return;
        }
        if (n->view_tab == NET_TAB_OVERVIEW) {
            if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
                n->view_card = (n->view_card + NET_CARD_COUNT - 1)
                             % NET_CARD_COUNT;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
                n->view_card = (n->view_card + 1) % NET_CARD_COUNT;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                if (n->view_card == 0) {
                    n->view_tab = NET_TAB_WIFI;
                    n->view_cursor = 0;
                    n->view_top = 0;
                    return;
                }
                if (n->view_card == 1) {
                    n->view_tab = NET_TAB_DOWNLOADS;
                    return;
                }
                if (n->view_card == 2) {
                    n->view_tab = NET_TAB_CLOUD;
                    return;
                }
                shell_toast_push(s, "Remote Play is not available yet", 2.5);
                return;
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (n->view_tab == NET_TAB_CLOUD) {
                shell_toast_push(s, "Cloud & Remote is coming soon", 2.5);
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            }
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            net_rescan(s);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            net_disconnect(s);
            return;
        }
        return;
    }

    rows = network_row_count(s);
    apc = net_ap_count(s);
    if (n->view_cursor < 0)
        n->view_cursor = 0;
    if (n->view_cursor >= rows)
        n->view_cursor = rows > 0 ? rows - 1 : 0;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (n->view_cursor > 0) {
            n->view_cursor--;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else {
            shell_topbar_focus_enter(s);
            return;
        }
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

static int
network_current_ap(struct playos_shell *s, struct net_ap_view *out)
{
    const char *ssid = net_ssid(s);
    int count = net_ap_count(s);

    if (!ssid || !ssid[0])
        return 0;
    for (int i = 0; i < count; i++) {
        struct net_ap_view ap;

        net_ap_get(s, i, &ap);
        if (strcmp(ap.ssid, ssid) == 0) {
            if (out)
                *out = ap;
            return 1;
        }
    }
    return 0;
}

static float
network_footer_top(const struct playos_shell *s, float u, float safe_y)
{
    return (float)s->output_height - safe_y - 12.0f * u;
}

static void
draw_wifi_pill(float x, float y, float h, const char *text, float scale,
               float u, int filled, int accent)
{
    float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, text, scale);
    float px = (float)render_font_size(scale);
    float pw = tw + 22.0f * u;

    if (filled) {
        render_draw_rect_rounded(x, y, pw, h, h * 0.5f,
                                 XMB_PRIMARY_R, XMB_PRIMARY_G,
                                 XMB_PRIMARY_B, 0.95f);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, text,
                              x + 11.0f * u, y + (h - px) * 0.5f, scale,
                              XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                              1.0f);
    } else {
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, text,
                              x + 11.0f * u, y + (h - px) * 0.5f, scale,
                              accent ? XMB_PRIMARY_R : XMB_ON_SURF_R,
                              accent ? XMB_PRIMARY_G : XMB_ON_SURF_G,
                              accent ? XMB_PRIMARY_B : XMB_ON_SURF_B,
                              0.98f);
    }
}

static void
draw_list_row(struct playos_shell *s, float u, float x, float y, float w,
              float h, int row, int ap_count, int focused)
{
    float radius = 12.0f * u;
    float pad = 16.0f * u;
    float title_scale = xmb_font_scale(15.0f, u);
    float meta_scale = xmb_font_scale(11.5f, u);
    float title_px = (float)render_font_size(title_scale);
    float meta_px = (float)render_font_size(meta_scale);
    char title[128];
    char meta[96] = {0};
    char pill[32] = {0};
    float pill_h = 24.0f * u;
    float pill_x, pill_w = 0.0f;
    float text_x;
    float text_w;
    int connected = 0;
    int is_ap = row < ap_count;

    if (focused) {
        xmb_draw_glow(x + w * 0.5f, y + h * 0.5f, h * 0.72f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.24f);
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
    }

    if (is_ap) {
        const char *ssid = net_ssid(s);
        struct net_ap_view ap;

        net_ap_get(s, row, &ap);
        connected = ssid && ssid[0] && strcmp(ap.ssid, ssid) == 0
                 && network_is_connected(s);
        draw_ap_bars(x + pad, y + h * 0.5f, u, ap.dbm);
        text_x = x + pad + 34.0f * u;
        snprintf(title, sizeof(title), "%s", ap.ssid);
        snprintf(meta, sizeof(meta), "%s%s%s",
                 ap.security[0] ? ap.security : "Open",
                 ap.saved ? "  •  Saved" : "",
                 connected ? "  •  Connected" : "");
        snprintf(pill, sizeof(pill), "%s", connected ? "Connected" : "Connect");
    } else {
        if (row == ap_count) {
            snprintf(title, sizeof(title), "Rescan");
            snprintf(meta, sizeof(meta), "Scan for nearby networks");
            snprintf(pill, sizeof(pill), "Y");
        } else if (row == ap_count + 1) {
            snprintf(title, sizeof(title), "Disconnect");
            snprintf(meta, sizeof(meta), "Drop the active connection");
            snprintf(pill, sizeof(pill), "X");
        } else if (net_forget_pending(s)) {
            snprintf(title, sizeof(title), "Forget?");
            snprintf(meta, sizeof(meta), "Confirmation required");
            snprintf(pill, sizeof(pill), "A");
        } else {
            snprintf(title, sizeof(title), "Forget %.40s", net_ssid(s));
            snprintf(meta, sizeof(meta), "Remove the stored profile");
            snprintf(pill, sizeof(pill), "A");
        }
        text_x = x + pad;
    }

    if (pill[0]) {
        float pscale = is_ap ? xmb_font_scale(11.0f, u) : meta_scale;

        pill_w = render_text_width_face(RENDER_FONT_BODY_MEDIUM, pill,
                                        pscale) + 22.0f * u;
        pill_x = x + w - pad - pill_w;
        draw_wifi_pill(pill_x, y + (h - pill_h) * 0.5f, pill_h, pill,
                       pscale, u, focused && !connected && is_ap,
                       connected || focused);
    }
    text_w = (pill_w > 0.0f ? pill_x - 12.0f * u : x + w - pad) - text_x;
    if (text_w < 40.0f * u)
        text_w = 40.0f * u;

    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, title,
                                  text_x,
                                  y + (h * 0.5f) - title_px - 2.0f * u,
                                  title_scale, text_w,
                                  focused ? XMB_ON_SURF_R : XMB_ON_SURF_R,
                                  focused ? XMB_ON_SURF_G : XMB_ON_SURF_G,
                                  focused ? XMB_ON_SURF_B : XMB_ON_SURF_B,
                                  1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, meta,
                                  text_x, y + (h * 0.5f) + 2.0f * u,
                                  meta_scale, text_w,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.92f);
    (void)meta_px;
}

static void
draw_wifi_left_panel(struct playos_shell *s, float u, float x, float y,
                     float w, float footer_top, float heading_scale)
{
    struct net_ap_view ap;
    int have_ap = network_current_ap(s, &ap);
    int connected = network_is_connected(s);
    float pad = 18.0f * u;
    float card_y = y + NET_WIFI_HEAD_H * u;
    float card_h = 196.0f * u;
    float adapter_y = card_y + card_h + 14.0f * u;
    float adapter_h = 68.0f * u;
    float title_scale = xmb_font_scale(18.0f, u);
    float sub_scale = xmb_font_scale(11.5f, u);
    float mono_scale = xmb_font_scale(11.0f, u);
    float label_scale = xmb_font_scale(10.0f, u);
    float icon_d = 44.0f * u;
    const char *ssid = net_ssid(s);
    char line[96];
    char ip[48], lan[48], status[32];
    float grid_y, cell_gap = 8.0f * u, cell_w;

    if (adapter_y + adapter_h > footer_top)
        adapter_h = footer_top - adapter_y;
    if (card_h > footer_top - card_y - 14.0f * u - adapter_h)
        card_h = footer_top - card_y - 14.0f * u - adapter_h;
    if (card_h < 120.0f * u)
        card_h = 120.0f * u;

    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, "Current Connection",
                          x, y, heading_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    if (have_ap && ap.security[0]) {
        float sw = render_text_width_face(RENDER_FONT_MONO, ap.security,
                                          mono_scale);
        render_draw_text_face(RENDER_FONT_MONO, ap.security,
                              x + w - sw, y + 3.0f * u, mono_scale,
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                              0.95f);
    }

    /* This panel is informational, never a cursor target on the Wi-Fi tab:
     * keep the bright focus outline for the selected row in the right-hand
     * list so only the current selection reads as focused. */
    render_draw_rect_rounded(x, card_y, w, card_h, 16.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.78f);
    render_draw_rect_rounded_lines(x, card_y, w, card_h, 16.0f * u,
                                   1.0f * u, XMB_OUTLINE_VAR_R,
                                   XMB_OUTLINE_VAR_G, XMB_OUTLINE_VAR_B,
                                   0.85f);

    shell_icons_draw_icon(s, SHELL_ICON_NETWORK,
                          x + pad + (icon_d - 22.0f * u) * 0.5f,
                          card_y + pad + (icon_d - 22.0f * u) * 0.5f,
                          22.0f * u, XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                          0.98f);

    snprintf(line, sizeof(line), "%s",
             connected && ssid && ssid[0] ? ssid : "No network");
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, line,
                                  x + pad + icon_d + 14.0f * u,
                                  card_y + pad + 4.0f * u, title_scale,
                                  w - pad * 2.0f - icon_d - 14.0f * u - 64.0f * u,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                                  1.0f);
    if (have_ap && connected) {
        char dbm[24];
        float dw;

        snprintf(dbm, sizeof(dbm), "%d dBm", ap.dbm);
        dw = render_text_width_face(RENDER_FONT_MONO, dbm, mono_scale);
        render_draw_text_face(RENDER_FONT_MONO, dbm,
                              x + w - pad - dw, card_y + pad + 8.0f * u,
                              mono_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                              XMB_PRIMARY_B, 0.95f);
    }
    snprintf(line, sizeof(line), "%s%s%s",
             connected ? "Connected" : network_status_short(s),
             (connected && net_ip(s)[0]) ? "  •  " : "",
             connected ? net_ip(s) : "");
    render_draw_text_face_clipped(RENDER_FONT_BODY, line,
                                  x + pad + icon_d + 14.0f * u,
                                  card_y + pad + 32.0f * u, sub_scale,
                                  w - pad * 2.0f - icon_d - 14.0f * u,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);

    grid_y = card_y + pad + icon_d + 18.0f * u;
    cell_w = (w - pad * 2.0f - cell_gap * 2.0f) / 3.0f;
    snprintf(ip, sizeof(ip), "%s",
             net_ip(s)[0] ? net_ip(s) : "Not set");
    snprintf(lan, sizeof(lan), "%s",
             net_lan_ip(s)[0] ? net_lan_ip(s) : "Not set");
    snprintf(status, sizeof(status), "%s", network_status_short(s));
    for (int i = 0; i < 3; i++) {
        const char *labels[3] = { "IP Address", "LAN Address", "Status" };
        const char *values[3] = { ip, lan, status };
        float cx = x + pad + (float)i * (cell_w + cell_gap);

        render_draw_text_face_clipped(RENDER_FONT_BODY, labels[i],
                                      cx + 10.0f * u,
                                      grid_y + 8.0f * u, label_scale,
                                      cell_w - 20.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.92f);
        render_draw_text_face_clipped(RENDER_FONT_MONO, values[i],
                                      cx + 10.0f * u,
                                      grid_y + 26.0f * u, mono_scale,
                                      cell_w - 20.0f * u,
                                      i == 2 ? XMB_PRIMARY_R : XMB_ON_SURF_R,
                                      i == 2 ? XMB_PRIMARY_G : XMB_ON_SURF_G,
                                      i == 2 ? XMB_PRIMARY_B : XMB_ON_SURF_B,
                                      0.98f);
    }

    if (adapter_h >= 48.0f * u) {
        char sub[96];
        char pill[32];
        float pscale = xmb_font_scale(11.0f, u);
        float sub_scale2 = xmb_font_scale(11.5f, u);

        render_draw_rect_rounded(x, adapter_y, w, adapter_h, 16.0f * u,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.72f);
        render_draw_rect_rounded_lines(x, adapter_y, w, adapter_h,
                                       16.0f * u, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.80f);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, "Wi-Fi Radio",
                              x + pad, adapter_y + 14.0f * u,
                              xmb_font_scale(15.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              1.0f);
        if (net_scanning(s)) {
            snprintf(sub, sizeof(sub), "Scanning for nearby networks...");
            snprintf(pill, sizeof(pill), "Scanning");
        } else if (net_have_scanned(s)) {
            snprintf(sub, sizeof(sub), "Ready  •  %d networks found",
                     net_ap_count(s));
            snprintf(pill, sizeof(pill), "Enabled");
        } else {
            snprintf(sub, sizeof(sub), "Ready");
            snprintf(pill, sizeof(pill), "Enabled");
        }
        render_draw_text_face_clipped(RENDER_FONT_BODY, sub,
                                      x + pad, adapter_y + 38.0f * u,
                                      sub_scale2, w - pad * 2.0f - 80.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.92f);
        {
            float pw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, pill,
                                              pscale) + 22.0f * u;
            draw_wifi_pill(x + w - pad - pw,
                           adapter_y + (adapter_h - 24.0f * u) * 0.5f,
                           24.0f * u, pill, pscale, u, 0, 1);
        }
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
                             XMB_SURF_CONT_B, 0.96f);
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
    (void)mono_scale;
}

struct net_spotlight {
    char tag[160];
    char title[64];
    char desc[256];
    char button[48];
    char meta[96];
    const char *labels[3];
    char values[3][96];
};

static void
network_spotlight_data(struct playos_shell *s, int card,
                       struct net_spotlight *d)
{
    const char *ssid = net_ssid(s);
    const char *ip = net_ip(s);
    const char *lan = net_lan_ip(s);

    memset(d, 0, sizeof(*d));
    if (card == 0) {
        if (network_is_connected(s)) {
            snprintf(d->tag, sizeof(d->tag), "Connected  •  %s",
                     ssid && ssid[0] ? ssid : "Wi-Fi");
            snprintf(d->title, sizeof(d->title), "WI-FI ONLINE");
            snprintf(d->desc, sizeof(d->desc),
                     "Low-latency wireless link active%s.",
                     ssid && ssid[0] ? "" : " to the network");
        } else if (strcmp(network_status_short(s), "Connecting") == 0) {
            snprintf(d->tag, sizeof(d->tag), "Connecting  •  %s",
                     ssid && ssid[0] ? ssid : "Wi-Fi");
            snprintf(d->title, sizeof(d->title), "CONNECTING...");
            snprintf(d->desc, sizeof(d->desc),
                     "Negotiating a secure connection. Please wait.");
        } else {
            snprintf(d->tag, sizeof(d->tag), "%s",
                     strcmp(network_status_short(s), "Failed") == 0
                         ? "Connection failed" : "Not connected");
            snprintf(d->title, sizeof(d->title), "WI-FI OFFLINE");
            snprintf(d->desc, sizeof(d->desc),
                     "No Wi-Fi connection. Open Wi-Fi to choose a network.");
        }
        snprintf(d->button, sizeof(d->button), "Manage Wi-Fi");
        if (ip && ip[0])
            snprintf(d->meta, sizeof(d->meta), "IP %s", ip);
        else
            snprintf(d->meta, sizeof(d->meta), "No IP address");
        d->labels[0] = "Connection";
        d->labels[1] = "IP Address";
        d->labels[2] = "LAN Address";
        snprintf(d->values[0], sizeof(d->values[0]), "%s",
                 network_status_short(s));
        snprintf(d->values[1], sizeof(d->values[1]), "%s",
                 (ip && ip[0]) ? ip : "Not set");
        snprintf(d->values[2], sizeof(d->values[2]), "%s",
                 (lan && lan[0]) ? lan : "Not set");
    } else if (card == 1) {
        int active = shell_downloads_active_count(&s->downloads);
        int recent = shell_downloads_recent_count(&s->downloads);

        snprintf(d->tag, sizeof(d->tag), "%s  •  Downloads",
                 active > 0 ? "Downloading" : (recent > 0 ? "Completed" : "Idle"));
        snprintf(d->title, sizeof(d->title), "DOWNLOADS & UPDATES");
        if (active > 0)
            snprintf(d->desc, sizeof(d->desc),
                     "A download is in progress. Open Downloads to see live progress.");
        else if (recent > 0)
            snprintf(d->desc, sizeof(d->desc),
                     "Recently completed downloads and updates are listed here.");
        else
            snprintf(d->desc, sizeof(d->desc),
                     "Updates you download and future game downloads will appear here.");
        snprintf(d->button, sizeof(d->button), "Open Downloads");
        snprintf(d->meta, sizeof(d->meta), "%d active", active);
        d->labels[0] = "Status";
        d->labels[1] = "Active";
        d->labels[2] = "Completed";
        snprintf(d->values[0], sizeof(d->values[0]), "%s",
                 active > 0 ? "Downloading" : (recent > 0 ? "Ready" : "Idle"));
        snprintf(d->values[1], sizeof(d->values[1]), "%d", active);
        snprintf(d->values[2], sizeof(d->values[2]), "%d", recent);
    } else if (card == 2) {
        snprintf(d->tag, sizeof(d->tag), "Coming soon  •  Cloud Saves");
        snprintf(d->title, sizeof(d->title), "CLOUD SAVES");
        snprintf(d->desc, sizeof(d->desc),
                 "Cloud storage is not configured. Local saves continue to work normally.");
        snprintf(d->button, sizeof(d->button), "Coming soon");
        snprintf(d->meta, sizeof(d->meta), "Not configured");
        d->labels[0] = "Status";
        d->labels[1] = "Backend";
        d->labels[2] = "Last sync";
        snprintf(d->values[0], sizeof(d->values[0]), "Coming soon");
        snprintf(d->values[1], sizeof(d->values[1]), "Not configured");
        snprintf(d->values[2], sizeof(d->values[2]), "None");
    } else {
        snprintf(d->tag, sizeof(d->tag), "Coming soon  •  Remote Play");
        snprintf(d->title, sizeof(d->title), "REMOTE PLAY");
        snprintf(d->desc, sizeof(d->desc),
                 "Remote streaming is not available yet. This placeholder will connect to paired hosts later.");
        snprintf(d->button, sizeof(d->button), "Coming soon");
        snprintf(d->meta, sizeof(d->meta), "No hosts paired");
        d->labels[0] = "Status";
        d->labels[1] = "Hosts";
        d->labels[2] = "Streaming";
        snprintf(d->values[0], sizeof(d->values[0]), "Coming soon");
        snprintf(d->values[1], sizeof(d->values[1]), "None");
        snprintf(d->values[2], sizeof(d->values[2]), "Not available");
    }
}

static const char *
network_title_for_tab(int tab)
{
    if (tab == NET_TAB_WIFI)
        return "Wi-Fi";
    if (tab == NET_TAB_DOWNLOADS)
        return "Downloads";
    if (tab == NET_TAB_CLOUD)
        return "Cloud & Remote";
    return "Network";
}

static const char *
network_pill_for_tab(struct playos_shell *s, int tab)
{
    if (tab == NET_TAB_DOWNLOADS) {
        int active = shell_downloads_active_count(&s->downloads);
        int recent = shell_downloads_recent_count(&s->downloads);
        static char pill[32];

        if (active > 0)
            snprintf(pill, sizeof(pill), "%d active", active);
        else if (recent > 0)
            snprintf(pill, sizeof(pill), "%d completed", recent);
        else
            snprintf(pill, sizeof(pill), "Queue empty");
        return pill;
    }
    if (tab == NET_TAB_CLOUD)
        return "Not configured";
    return network_status_short(s);
}

static void
network_draw_header(struct playos_shell *s, float u, float safe_x, float safe_y)
{
    float w = (float)s->output_width;
    const char *title = network_title_for_tab(s->network.view_tab);
    float title_y = safe_y + NET_HEADER_Y_OFF * u;
    float title_scale = xmb_font_scale(34.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float pill_h = 25.0f * u;
    float pill_y = title_y + (title_px - pill_h) * 0.5f;
    float tscale = xmb_font_scale(11.0f, u);
    float tpx = (float)render_font_size(tscale);
    char status_pill[48];
    float sp_w, sp_x;
    float dot_r = 3.0f * u;

    render_draw_text_face(RENDER_FONT_DISPLAY, title, safe_x, title_y,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);

    snprintf(status_pill, sizeof(status_pill), "%s",
             network_pill_for_tab(s, s->network.view_tab));
    sp_w = render_text_width_face(RENDER_FONT_MONO, status_pill, tscale)
           + 40.0f * u;
    sp_x = w - safe_x - sp_w;
    {
        int live = (s->network.view_tab <= NET_TAB_WIFI)
                && network_is_connected(s);
        render_draw_circle(sp_x + 14.0f * u, pill_y + pill_h * 0.5f, dot_r,
                           live ? XMB_FOCUS_R : XMB_OUTLINE_R,
                           live ? XMB_FOCUS_G : XMB_OUTLINE_G,
                           live ? XMB_FOCUS_B : XMB_OUTLINE_B, 0.95f);
    }
    render_draw_text_face(RENDER_FONT_MONO, status_pill,
                          sp_x + 26.0f * u,
                          pill_y + (pill_h - tpx) * 0.5f, tscale,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                          0.98f);
}

static void
network_draw_spotlight(struct playos_shell *s, float u, float x, float y,
                       float w, float h, int card)
{
    struct net_spotlight d;
    float pad = 22.0f * u;
    float right_w = w * 0.34f;
    float left_w = w - right_w - pad * 3.0f;
    float tag_scale = xmb_font_scale(10.5f, u);
    float title_scale = xmb_font_scale(26.0f, u);
    float desc_scale = xmb_font_scale(13.0f, u);
    float btn_scale = xmb_font_scale(11.5f, u);
    float btn_px = (float)render_font_size(btn_scale);
    float btn_h = 25.0f * u;
    float btn_w;
    float btn_x = x + pad;
    float btn_y = y + h - pad - btn_h;
    float row_h = 30.0f * u;
    float row_gap = 6.0f * u;
    float rx, ry;
    float tag_x = x + pad;
    float title_y, desc_y;

    (void)s;
    network_spotlight_data(s, card, &d);

    render_draw_rect_rounded(x, y, w, h, 18.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.78f);
    render_draw_rect_rounded_lines(x, y, w, h, 18.0f * u, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.85f);

    render_draw_circle(tag_x + 4.0f * u, y + pad + 7.0f * u,
                       3.0f * u, XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                       0.95f);
    render_draw_text_face(RENDER_FONT_MONO, d.tag,
                          tag_x + 13.0f * u, y + pad, tag_scale,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                          0.98f);

    title_y = y + pad + 20.0f * u;
    desc_y = title_y + 32.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY, d.title,
                                  x + pad, title_y, title_scale, left_w,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, d.desc,
                                  x + pad, desc_y, desc_scale, left_w,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);

    btn_w = render_text_width_face(RENDER_FONT_BODY_MEDIUM, d.button,
                                   btn_scale) + 24.0f * u;
    if (card == 0) {
        render_draw_rect_rounded(btn_x, btn_y, btn_w, btn_h,
                                 btn_h * 0.5f,
                                 XMB_PRIMARY_R, XMB_PRIMARY_G,
                                 XMB_PRIMARY_B, 0.95f);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, d.button,
                              btn_x + 12.0f * u,
                              btn_y + (btn_h - btn_px) * 0.5f,
                              btn_scale, XMB_BG_DEEP_R, XMB_BG_DEEP_G,
                              XMB_BG_DEEP_B, 1.0f);
    } else {
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, d.button,
                              btn_x + 12.0f * u,
                              btn_y + (btn_h - btn_px) * 0.5f,
                              btn_scale, XMB_ON_SURF_VAR_R,
                              XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    }
    render_draw_text_face(RENDER_FONT_MONO, d.meta,
                          btn_x + btn_w + 14.0f * u,
                          btn_y + (btn_h - btn_px) * 0.5f,
                          btn_scale, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.92f);

    rx = x + w - pad - right_w;
    ry = y + (h - (row_h * 3.0f + row_gap * 2.0f)) * 0.5f;
    for (int i = 0; i < 3; i++) {
        float row_y = ry + (float)i * (row_h + row_gap);
        float val_w = render_text_width_face(RENDER_FONT_MONO, d.values[i],
                                             btn_scale);
        render_draw_text_face(RENDER_FONT_BODY, d.labels[i],
                              rx + 12.0f * u,
                              row_y + (row_h - btn_px) * 0.5f,
                              xmb_font_scale(10.5f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        render_draw_text_face(RENDER_FONT_MONO, d.values[i],
                              rx + right_w - 12.0f * u - val_w,
                              row_y + (row_h - btn_px) * 0.5f,
                              btn_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
    }
}

static void
network_draw_card_icon(struct playos_shell *s, int kind, float cx, float cy,
                       float size, float r, float g, float b, float a)
{
    if (kind == 0) {
        shell_icons_draw_icon(s, SHELL_ICON_NETWORK,
                              cx - size * 0.5f, cy - size * 0.5f,
                              size, r, g, b, a);
    } else if (kind == 1) {
        float h = size * 0.30f;
        float w = size * 0.22f;
        render_draw_line(cx, cy - h, cx, cy + h * 0.55f, 2.2f * (size / 24.0f),
                         r, g, b, a);
        render_draw_line(cx - w, cy + h * 0.10f, cx, cy + h * 0.55f,
                         2.2f * (size / 24.0f), r, g, b, a);
        render_draw_line(cx + w, cy + h * 0.10f, cx, cy + h * 0.55f,
                         2.2f * (size / 24.0f), r, g, b, a);
    } else if (kind == 2) {
        render_draw_circle_lines(cx, cy, size * 0.30f, r, g, b, a);
        render_draw_line(cx - size * 0.12f, cy, cx + size * 0.10f,
                         cy + size * 0.12f, 2.0f * (size / 24.0f),
                         r, g, b, a);
    } else {
        render_draw_rect_rounded_lines(cx - size * 0.36f, cy - size * 0.26f,
                                       size * 0.72f, size * 0.52f,
                                       size * 0.10f, 1.8f * (size / 24.0f),
                                       r, g, b, a);
        render_draw_triangle(cx - size * 0.10f, cy - size * 0.14f,
                             cx + size * 0.16f, cy,
                             cx - size * 0.10f, cy + size * 0.14f,
                             r, g, b, a);
    }
}

static void
network_draw_service_card(struct playos_shell *s, float u, float x, float y,
                          float cw, float ch, int idx, int focused)
{
    struct net_spotlight d;
    const char *title;
    char subtitle[96];
    char badge[48];
    float radius = 16.0f * u;
    float pad = 18.0f * u;
    float icon_d = 38.0f * u;
    float icon_cx = x + pad + icon_d * 0.5f;
    float icon_cy = y + pad + icon_d * 0.5f;
    float title_scale = xmb_font_scale(15.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_scale = xmb_font_scale(11.0f, u);
    float sub_px = (float)render_font_size(sub_scale);
    float badge_scale = xmb_font_scale(10.0f, u);
    float badge_px = (float)render_font_size(badge_scale);

    (void)d;
    if (idx == 0) {
        const char *ssid = net_ssid(s);
        title = "Wi-Fi & Ethernet";
        if (network_is_connected(s)) {
            snprintf(subtitle, sizeof(subtitle), "%s  •  Connected",
                     ssid && ssid[0] ? ssid : "Wi-Fi");
            snprintf(badge, sizeof(badge), "Online");
        } else {
            snprintf(subtitle, sizeof(subtitle), "%s",
                     network_status_short(s));
            snprintf(badge, sizeof(badge), "Offline");
        }
    } else if (idx == 1) {
        const struct shell_download_item *act = NULL;
        int active = shell_downloads_active_count(&s->downloads);
        int recent = shell_downloads_recent_count(&s->downloads);

        title = "Downloads";
        if (active > 0) {
            act = shell_downloads_active_at(&s->downloads, 0);
            if (act)
                snprintf(subtitle, sizeof(subtitle), "%.48s  •  %d%%",
                         act->title, act->percent);
            else
                snprintf(subtitle, sizeof(subtitle), "%d active", active);
            snprintf(badge, sizeof(badge), "%d active", active);
        } else if (recent > 0) {
            snprintf(subtitle, sizeof(subtitle), "Recently completed");
            snprintf(badge, sizeof(badge), "%d completed", recent);
        } else {
            snprintf(subtitle, sizeof(subtitle), "No downloads");
            snprintf(badge, sizeof(badge), "Idle");
        }
    } else if (idx == 2) {
        title = "Cloud Saves";
        snprintf(subtitle, sizeof(subtitle), "Not configured");
        snprintf(badge, sizeof(badge), "Soon");
    } else {
        title = "Remote Play";
        snprintf(subtitle, sizeof(subtitle), "Not available");
        snprintf(badge, sizeof(badge), "Soon");
    }

    if (focused) {
        xmb_draw_glow(x + cw * 0.5f, y + ch * 0.5f, ch * 0.68f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.24f);
        render_draw_rect_rounded(x, y, cw, ch, radius,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.88f);
        render_draw_rect_rounded_lines(x, y, cw, ch, radius, 2.0f * u,
                                       XMB_FOCUS_R, XMB_FOCUS_G,
                                       XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_rect_rounded(x, y, cw, ch, radius,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.72f);
        render_draw_rect_rounded_lines(x, y, cw, ch, radius, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.82f);
    }

    network_draw_card_icon(s, idx, icon_cx, icon_cy, 20.0f * u,
                           focused ? XMB_FOCUS_R : XMB_PRIMARY_R,
                           focused ? XMB_FOCUS_G : XMB_PRIMARY_G,
                           focused ? XMB_FOCUS_B : XMB_PRIMARY_B, 0.95f);

    {
        float bw = render_text_width_face(RENDER_FONT_MONO, badge,
                                          badge_scale);
        render_draw_text_face(RENDER_FONT_MONO, badge,
                              x + cw - pad - bw,
                              y + pad + (icon_d - badge_px) * 0.5f,
                              badge_scale,
                              focused ? XMB_PRIMARY_R : XMB_OUTLINE_R,
                              focused ? XMB_PRIMARY_G : XMB_OUTLINE_G,
                              focused ? XMB_PRIMARY_B : XMB_OUTLINE_B,
                              0.95f);
    }
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, title,
                          x + pad, y + ch - pad - title_px - sub_px - 4.0f * u,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, subtitle,
                                  x + pad, y + ch - pad - sub_px,
                                  sub_scale, cw - 2.0f * pad,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.92f);
}

static void
network_draw_tab_card(struct playos_shell *s, float u, float x, float y,
                      float w, float h, int icon_kind, const char *title,
                      const char *badge, const char *body,
                      const char *l0, const char *v0,
                      const char *l1, const char *v1)
{
    float pad = 20.0f * u;
    float icon_d = 40.0f * u;
    float title_scale = xmb_font_scale(16.0f, u);
    float body_scale = xmb_font_scale(12.5f, u);
    float label_scale = xmb_font_scale(10.0f, u);
    float mono_scale = xmb_font_scale(11.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float body_px = (float)render_font_size(body_scale);
    float row_h = 30.0f * u;
    float row_gap = 6.0f * u;

    float card_bottom = y + h;
    render_draw_rect_rounded(x, y, w, h, 16.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.75f);
    render_draw_rect_rounded_lines(x, y, w, h, 16.0f * u, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.82f);

    {
        float natural = pad + icon_d + 12.0f * u + title_px + 8.0f * u
                      + body_px + pad;
        float oy = y;
        if (l0 && l1)
            natural += 14.0f * u + row_h * 2.0f + row_gap;
        if (h > natural)
            oy = y + (h - natural) * 0.5f;
        y = oy;
    }
    network_draw_card_icon(s, icon_kind, x + pad + icon_d * 0.5f,
                           y + pad + icon_d * 0.5f, 20.0f * u,
                           XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                           0.95f);

    if (badge && badge[0]) {
        float bscale = xmb_font_scale(10.0f, u);
        float bw = render_text_width_face(RENDER_FONT_MONO, badge, bscale);
        float bpx = (float)render_font_size(bscale);

        render_draw_text_face(RENDER_FONT_MONO, badge,
                              x + w - pad - bw,
                              y + pad + (icon_d - bpx) * 0.5f, bscale,
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                              0.95f);
    }
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, title,
                          x + pad, y + pad + icon_d + 12.0f * u,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, body,
                                  x + pad,
                                  y + pad + icon_d + 12.0f * u + title_px
                                      + 8.0f * u,
                                  body_scale, w - 2.0f * pad,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.92f);
    (void)body_px;

    if (l0 && l1) {
        float ry = y + pad + icon_d + 12.0f * u + title_px + 8.0f * u
                 + body_px + 14.0f * u;
        const char *labels[2] = { l0, l1 };
        const char *values[2] = { v0, v1 };

        if (ry + row_h * 2.0f + row_gap + pad > card_bottom)
            return;
        for (int i = 0; i < 2; i++) {
            float cy = ry + (float)i * (row_h + row_gap);
            float vw;

            render_draw_text_face(RENDER_FONT_BODY, labels[i],
                                  x + pad + 10.0f * u,
                                  cy + (row_h - (float)render_font_size(
                                      label_scale)) * 0.5f,
                                  label_scale, XMB_ON_SURF_VAR_R,
                                  XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B,
                                  0.92f);
            vw = render_text_width_face(RENDER_FONT_MONO, values[i],
                                        mono_scale);
            render_draw_text_face(RENDER_FONT_MONO, values[i],
                                  x + w - pad - 10.0f * u - vw,
                                  cy + (row_h - (float)render_font_size(
                                      mono_scale)) * 0.5f,
                                  mono_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.95f);
        }
    }
}

static void
network_format_bytes(long long bytes, char *out, size_t out_sz)
{
    if (bytes <= 0) {
        snprintf(out, out_sz, "0 B");
    } else if (bytes >= 1024LL * 1024LL * 1024LL) {
        snprintf(out, out_sz, "%.1f GB",
                 (double)bytes / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024LL * 1024LL) {
        snprintf(out, out_sz, "%.1f MB",
                 (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024LL) {
        snprintf(out, out_sz, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, out_sz, "%lld B", bytes);
    }
}

static void
network_draw_download_progress(float x, float y, float w, float h,
                               int percent)
{
    float frac;

    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    frac = (float)percent / 100.0f;
    render_draw_rect_rounded(x, y, w, h, h * 0.5f,
                             XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                             XMB_OUTLINE_VAR_B, 0.30f);
    if (frac > 0.0f) {
        float fw = w * frac;
        if (fw < h)
            fw = h;
        if (fw > w)
            fw = w;
        render_draw_rect_rounded(x, y, fw, h, h * 0.5f,
                                 XMB_FOCUS_R, XMB_FOCUS_G,
                                 XMB_FOCUS_B, 0.95f);
    }
}

static void
network_draw_download_row(struct playos_shell *s, float u,
                          float x, float y, float w, float h,
                          const struct shell_download_item *it)
{
    float pad = 16.0f * u;
    float icon_d = 34.0f * u;
    float title_scale = xmb_font_scale(13.5f, u);
    float sub_scale = xmb_font_scale(10.5f, u);
    float badge_scale = xmb_font_scale(10.0f, u);
    char subtitle[256];
    char badge[32];
    char size[32];
    bool failed = false;

    if (!it)
        return;
    render_draw_rect_rounded(x, y, w, h, 14.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.72f);
    render_draw_rect_rounded_lines(x, y, w, h, 14.0f * u, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.82f);
    network_draw_card_icon(s, 1, x + pad + icon_d * 0.5f,
                           y + pad + icon_d * 0.5f, 16.0f * u,
                           XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                           0.95f);

    if (it->state == SHELL_DOWNLOAD_ACTIVE) {
        network_format_bytes(it->size_bytes, size, sizeof(size));
        if (it->step[0]) {
            snprintf(subtitle, sizeof(subtitle), "%s  •  %s",
                     it->subtitle[0] ? it->subtitle : it->title,
                     it->step);
        } else if (it->size_bytes > 0) {
            snprintf(subtitle, sizeof(subtitle), "%s  •  %s",
                     it->subtitle[0] ? it->subtitle : it->title,
                     size);
        } else {
            snprintf(subtitle, sizeof(subtitle), "%s",
                     it->subtitle[0] ? it->subtitle : it->title);
        }
        snprintf(badge, sizeof(badge), "%d%%", it->percent);
    } else if (it->state == SHELL_DOWNLOAD_FAILED) {
        snprintf(subtitle, sizeof(subtitle), "Failed  •  %s",
                 it->error[0] ? it->error : "Download error");
        snprintf(badge, sizeof(badge), "Failed");
        failed = true;
    } else {
        network_format_bytes(it->size_bytes, size, sizeof(size));
        if (it->size_bytes > 0)
            snprintf(subtitle, sizeof(subtitle), "%s  •  %s",
                     it->subtitle[0] ? it->subtitle : it->title,
                     size);
        else
            snprintf(subtitle, sizeof(subtitle), "%s",
                     it->subtitle[0] ? it->subtitle : it->title);
        snprintf(badge, sizeof(badge), "Completed");
    }

    {
        float bw = render_text_width_face(RENDER_FONT_MONO, badge,
                                          badge_scale);
        float bpx = (float)render_font_size(badge_scale);
        if (failed) {
            render_draw_text_face(RENDER_FONT_MONO, badge,
                                  x + w - pad - bw,
                                  y + pad + 2.0f * u, badge_scale,
                                  0.95f, 0.42f, 0.38f, 1.0f);
        } else if (it->state == SHELL_DOWNLOAD_ACTIVE) {
            render_draw_text_face(RENDER_FONT_MONO, badge,
                                  x + w - pad - bw,
                                  y + pad + 2.0f * u, badge_scale,
                                  XMB_FOCUS_R, XMB_FOCUS_G,
                                  XMB_FOCUS_B, 1.0f);
        } else {
            render_draw_text_face(RENDER_FONT_MONO, badge,
                                  x + w - pad - bw,
                                  y + pad + 2.0f * u, badge_scale,
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.95f);
        }
        (void)bpx;
    }
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, it->title,
                          x + pad + icon_d + 12.0f * u,
                          y + pad - 2.0f * u, title_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                          1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, subtitle,
                                  x + pad + icon_d + 12.0f * u,
                                  y + pad + (float)render_font_size(title_scale)
                                      + 2.0f * u,
                                  sub_scale, w - pad * 2.0f - icon_d
                                      - 12.0f * u - 84.0f * u,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.92f);
    if (it->state == SHELL_DOWNLOAD_ACTIVE) {
        float bar_h = 6.0f * u;
        float bar_x = x + pad + icon_d + 12.0f * u;
        float bar_w = w - pad * 2.0f - icon_d - 12.0f * u;
        if (bar_w > 0.0f)
            network_draw_download_progress(bar_x, y + h - pad - bar_h,
                                           bar_w, bar_h, it->percent);
    }
}

void
screen_network_view_draw(struct playos_shell *s)
{
    struct shell_network_state *n = &s->network;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y, spot_y, content_w, footer_top;
    int tab;

    if (w <= 0 || h <= 0)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    content_w = w - 2.0f * safe_x;
    spot_y = safe_y + NET_SPOT_Y_OFF * u;
    footer_top = network_footer_top(s, u, safe_y);
    tab = n->view_tab;
    if (tab < 0 || tab >= NET_TAB_COUNT)
        tab = NET_TAB_OVERVIEW;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));
    network_draw_header(s, u, safe_x, safe_y);

    if (tab == NET_TAB_OVERVIEW) {
        float spot_h = NET_SPOT_H_OVERVIEW * u;
        float gap = 16.0f * u;
        float vgap = 18.0f * u;
        float avail = footer_top - spot_y;
        float cards_h, cards_y;
        float cw = (content_w - gap * 3.0f) / 4.0f;
        static const struct xmb_hint_item hints[4] = {
            { "L1/R1", "Switch Tab", 1, 0 },
            { "A", "Select", 0, 1 },
            { "B", "Back", 0, 0 },
            { "Y", "Refresh", 0, 0 }
        };
        int card = n->view_card;

        if (card < 0 || card >= NET_CARD_COUNT)
            card = 0;
        if (avail > vgap + 120.0f * u) {
            spot_h = (avail - vgap) * 0.54f;
            cards_h = avail - vgap - spot_h;
            if (spot_h < NET_SPOT_H_OVERVIEW * u)
                spot_h = NET_SPOT_H_OVERVIEW * u;
            if (cards_h < 120.0f * u)
                cards_h = 120.0f * u;
        } else {
            cards_h = NET_CARD_H_OVERVIEW * u;
        }
        cards_y = spot_y + spot_h + vgap;
        if (cards_y + cards_h > footer_top)
            cards_h = footer_top - cards_y;
        network_draw_spotlight(s, u, safe_x, spot_y, content_w, spot_h, card);
        if (cards_h > 60.0f * u) {
            for (int i = 0; i < NET_CARD_COUNT; i++) {
                network_draw_service_card(s, u,
                    safe_x + (float)i * (cw + gap), cards_y, cw, cards_h,
                    i, i == card && !s->topbar_focus);
            }
        }
        xmb_draw_hint_row(s, u, hints, 4);
        return;
    }

    if (tab == NET_TAB_WIFI) {
        float gap = 20.0f * u;
        float left_w = (content_w - gap) * NET_WIFI_LEFT_FRAC;
        float right_x = safe_x + left_w + gap;
        float right_w = content_w - left_w - gap;
        float heading_scale = xmb_font_scale(18.0f, u);
        float panel_y = spot_y + (NET_WIFI_HEAD_H + 8.0f) * u;
        float panel_h = footer_top - panel_y;
        float pad = 10.0f * u;
        static const struct xmb_hint_item hints[5] = {
            { "L1/R1", "Switch Tab", 1, 0 },
            { "A", "Connect", 0, 1 },
            { "B", "Back", 0, 0 },
            { "Y", "Scan", 0, 0 },
            { "X", "Disconnect", 0, 0 }
        };
        int apc, rows, visible, row_top, row_last;

        draw_wifi_left_panel(s, u, safe_x, spot_y, left_w, footer_top,
                             heading_scale);

        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              "Available Networks", right_x, spot_y,
                              heading_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
        {
            const char *scan_label = net_scanning(s) ? "Scanning" : "Y Scan";
            float pscale = xmb_font_scale(11.0f, u);
            float pw = render_text_width_face(RENDER_FONT_BODY_MEDIUM,
                                              scan_label, pscale)
                     + 22.0f * u;

            draw_wifi_pill(right_x + right_w - pw, spot_y, 26.0f * u,
                           scan_label, pscale, u, 0, 1);
        }

        if (panel_h < 80.0f * u) {
            xmb_draw_hint_row(s, u, hints, 5);
            return;
        }
        render_draw_rect_rounded(right_x, panel_y, right_w, panel_h,
                                 16.0f * u, XMB_SURF_CONT_R,
                                 XMB_SURF_CONT_G, XMB_SURF_CONT_B, 0.72f);
        render_draw_rect_rounded_lines(right_x, panel_y, right_w, panel_h,
                                       16.0f * u, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.82f);

        if (net_kb_open(s)) {
            float ph = 154.0f * u;
            if (panel_y + ph > footer_top)
                ph = footer_top - panel_y;
            draw_passphrase_card(s, u, safe_x, panel_y, content_w, ph);
            xmb_draw_hint_row(s, u, hints, 5);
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
            float ry = panel_y + pad
                     + (float)(r - row_top) * NET_WIFI_PITCH * u;

            draw_list_row(s, u, right_x + pad, ry,
                          right_w - 2.0f * pad, NET_WIFI_ROW_H * u,
                          r, apc, r == n->view_cursor && !s->topbar_focus);
        }
        xmb_draw_hint_row(s, u, hints, 5);
        return;
    }

    if (tab == NET_TAB_DOWNLOADS) {
        float heading_scale = xmb_font_scale(18.0f, u);
        float card_y = spot_y + (NET_WIFI_HEAD_H + 6.0f) * u;
        float active_area_h = 236.0f * u;
        float active_row_h = 84.0f * u;
        float active_gap = 6.0f * u;
        float second_head_y = card_y + active_area_h + 20.0f * u;
        float second_y = second_head_y + (NET_WIFI_HEAD_H + 4.0f) * u;
        float recent_row_h = 56.0f * u;
        float recent_gap = 6.0f * u;
        char note[64];
        int active_n = shell_downloads_active_count(&s->downloads);
        int recent_n = shell_downloads_recent_count(&s->downloads);
        static const struct xmb_hint_item hints[2] = {
            { "L1/R1", "Switch Tab", 1, 0 },
            { "B", "Back", 0, 0 }
        };

        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, "Active Queue",
                              safe_x, spot_y, heading_scale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              1.0f);
        snprintf(note, sizeof(note), "%d active", active_n);
        {
            float nw = render_text_width_face(RENDER_FONT_MONO, note,
                                              xmb_font_scale(11.0f, u));
            render_draw_text_face(RENDER_FONT_MONO, note,
                                  safe_x + content_w - nw,
                                  spot_y + 4.0f * u,
                                  xmb_font_scale(11.0f, u),
                                  XMB_OUTLINE_R, XMB_OUTLINE_G,
                                  XMB_OUTLINE_B, 0.92f);
        }

        if (active_n <= 0) {
            network_draw_tab_card(s, u, safe_x, card_y, content_w,
                                  active_area_h, 1,
                                  "No active downloads",
                                  "Idle",
                                  "Downloads started from System or the Store appear here while they run.",
                                  "Status", "Idle",
                                  "Transfers", "None");
        } else {
            int max_rows = (int)((active_area_h + active_gap) /
                                 (active_row_h + active_gap));
            int shown = active_n;
            if (max_rows < 1)
                max_rows = 1;
            if (shown > max_rows)
                shown = max_rows;
            for (int i = 0; i < shown; i++) {
                const struct shell_download_item *it =
                    shell_downloads_active_at(&s->downloads, i);
                if (!it)
                    break;
                network_draw_download_row(s, u, safe_x,
                                          card_y + (float)i *
                                              (active_row_h + active_gap),
                                          content_w, active_row_h, it);
            }
        }

        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              "Recently Completed", safe_x, second_head_y,
                              heading_scale, XMB_ON_SURF_R,
                              XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        snprintf(note, sizeof(note), "%d item%s", recent_n,
                 recent_n == 1 ? "" : "s");
        {
            float nw = render_text_width_face(RENDER_FONT_MONO, note,
                                              xmb_font_scale(11.0f, u));
            render_draw_text_face(RENDER_FONT_MONO, note,
                                  safe_x + content_w - nw,
                                  second_head_y + 4.0f * u,
                                  xmb_font_scale(11.0f, u),
                                  XMB_OUTLINE_R, XMB_OUTLINE_G,
                                  XMB_OUTLINE_B, 0.92f);
        }

        if (footer_top - second_y > 90.0f * u) {
            if (recent_n <= 0) {
                float eh = footer_top - second_y;
                if (eh > 150.0f * u)
                    eh = 150.0f * u;
                network_draw_tab_card(s, u, safe_x, second_y, content_w,
                                      eh, 2, "Nothing completed yet",
                                      "None",
                                      "Finished downloads and updates will appear here.",
                                      "Completed", "None",
                                      "History", "None");
            } else {
                float avail = footer_top - second_y;
                int max_rows = (int)((avail + recent_gap) /
                                     (recent_row_h + recent_gap));
                int shown = recent_n;
                if (max_rows < 1)
                    max_rows = 1;
                if (shown > max_rows)
                    shown = max_rows;
                for (int i = 0; i < shown; i++) {
                    const struct shell_download_item *it =
                        shell_downloads_recent_at(&s->downloads, i);
                    if (!it)
                        break;
                    network_draw_download_row(s, u, safe_x,
                                              second_y + (float)i *
                                                  (recent_row_h + recent_gap),
                                              content_w, recent_row_h, it);
                }
            }
        }
        xmb_draw_hint_row(s, u, hints, 2);
        return;
    }

    {
        float gap = 20.0f * u;
        float cw = (content_w - gap) * 0.5f;
        float card_h = footer_top - spot_y;
        static const struct xmb_hint_item hints[3] = {
            { "L1/R1", "Switch Tab", 1, 0 },
            { "A", "Select", 0, 1 },
            { "B", "Back", 0, 0 }
        };

        network_draw_tab_card(s, u, safe_x, spot_y, cw, card_h, 2,
                              "Cloud Saves", "Soon",
                              "Cloud storage is not configured. Local saves continue to work normally.",
                              "Status", "Coming soon",
                              "Last sync", "Never");
        network_draw_tab_card(s, u, safe_x + cw + gap, spot_y, cw, card_h, 3,
                              "Remote Play", "Soon",
                              "Remote streaming is not available yet. Paired hosts will appear here later.",
                              "Status", "Coming soon",
                              "Hosts", "None");
        xmb_draw_hint_row(s, u, hints, 3);
    }
}

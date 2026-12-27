/**
 * screen_store_detail.c — PlayOS Store item detail/actions (Sprint 119)
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "store_model.h"
#include "store_ui.h"
#include "shell_icons.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>

static void
detail_action_rect(const struct playos_shell *s, float *x, float *y,
                   float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    float content_w = sw - 2.0f * XMB_SAFE_X * u;
    *x = XMB_SAFE_X * u;
    *y = (float)s->output_height - (XMB_SAFE_Y + 118.0f) * u;
    *w = content_w * 0.56f;
    *h = 54.0f * u;
}

static void
detail_uninstall_rect(const struct playos_shell *s, float *x, float *y,
                      float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    float content_w = sw - 2.0f * XMB_SAFE_X * u;
    float ax, ay, aw, ah;
    detail_action_rect(s, &ax, &ay, &aw, &ah);
    *x = ax + aw + 18.0f * u;
    *y = ay;
    *w = content_w - aw - 18.0f * u;
    *h = ah;
}

void
screen_store_detail_enter(struct playos_shell *s)
{
    struct shell_store_detail_state *d = &s->store_detail;
    d->confirm_uninstall = 0;
    d->message[0] = '\0';
    d->message_error = 0;
    if (s->store.item_count == 0)
        shell_store_load_items(s);
}

bool
screen_store_detail_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_store_detail_busy(const struct playos_shell *s)
{
    return shell_store_busy(s) != 0;
}

void
screen_store_detail_update(struct playos_shell *s)
{
    struct shell_store_detail_state *d = &s->store_detail;
    const PlayOSStoreItem *item = NULL;
    const struct shell_download_item *q;
    float bx, by, bw, bh;
    int idx;

    idx = store_model_find_item(s->store.items, s->store.item_count,
                                d->app_id);
    if (idx >= 0)
        item = &s->store.items[idx];
    q = store_model_queue_item(&s->downloads, d->app_id);

    if (d->confirm_uninstall) {
        float u = (float)s->output_height / 720.0f;
        float sw = (float)s->output_width;
        float sh = (float)s->output_height;
        float mx = sw * 0.24f, my = sh * 0.30f;
        float mw = sw * 0.52f, mh = sh * 0.34f;
        float b1 = my + mh - 76.0f * u;
        float half = mw * 0.5f;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            d->confirm_uninstall = 0;
            shell_ui_tone_play(s, SHELL_TONE_BACK);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            d->confirm_uninstall = 0;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            if (shell_store_start_uninstall(s, d->app_id) == 0) {
                snprintf(d->message, sizeof(d->message), "Uninstalling...");
                d->message_error = 0;
                d->message_at = s->elapsed_time;
            } else {
                snprintf(d->message, sizeof(d->message),
                         "Could not start uninstall");
                d->message_error = 1;
                d->message_at = s->elapsed_time;
            }
            return;
        }
        if (shell_input_touch_tap(s, mx + 24.0f * u, b1, half - 36.0f * u,
                                  46.0f * u)) {
            shell_store_start_uninstall(s, d->app_id);
            d->confirm_uninstall = 0;
            return;
        }
        if (shell_input_touch_tap(s, mx + half + 12.0f * u, b1,
                                  half - 36.0f * u, 46.0f * u)) {
            d->confirm_uninstall = 0;
            return;
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_STORE);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        shell_store_detail_primary(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        if (!item || item->installed == 0) {
            shell_toast_push(s, "Game is not installed", 2.2);
        } else if (s->store.op_active) {
            shell_toast_push(s, "Another store operation is in progress", 2.4);
        } else {
            d->confirm_uninstall = 1;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        }
        return;
    }

    detail_action_rect(s, &bx, &by, &bw, &bh);
    if (shell_input_touch_tap(s, bx, by, bw, bh)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        shell_store_detail_primary(s);
        return;
    }
    detail_uninstall_rect(s, &bx, &by, &bw, &bh);
    if (shell_input_touch_tap(s, bx, by, bw, bh)) {
        if (item && item->installed > 0 && !s->store.op_active) {
            d->confirm_uninstall = 1;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        }
        return;
    }
    (void)q;
}

static void
detail_draw_button(float x, float y, float w, float h, float u,
                   const char *badge, const char *label, int focused,
                   float r, float g, float b)
{
    float bs = xmb_font_scale(12.0f, u);
    float ls = xmb_font_scale(16.0f, u);
    float px = (float)render_font_size(ls);
    store_ui_panel(x, y, w, h, 16.0f * u, u, focused);
    store_ui_badge(x + 16.0f * u, y + (h - 24.0f * u) * 0.5f,
                   badge, u, r, g, b, 1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, label,
                                  x + 58.0f * u,
                                  y + (h - px) * 0.5f, ls,
                                  w - 74.0f * u,
                                  focused ? XMB_FOCUS_R : XMB_ON_SURF_R,
                                  focused ? XMB_FOCUS_G : XMB_ON_SURF_G,
                                  focused ? XMB_FOCUS_B : XMB_ON_SURF_B,
                                  1.0f);
    (void)bs;
}

void
screen_store_detail_draw(struct playos_shell *s)
{
    struct shell_store_detail_state *d = &s->store_detail;
    const PlayOSStoreItem *item = NULL;
    const struct shell_download_item *q;
    struct store_item_view view;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    float pad;
    int idx;
    char line[256], sz[32];

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    pad = 22.0f * u;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    idx = store_model_find_item(s->store.items, s->store.item_count,
                                d->app_id);
    if (idx >= 0)
        item = &s->store.items[idx];
    q = store_model_queue_item(&s->downloads, d->app_id);
    store_model_item_view(item, q, d->store_id, &view);
    if (!view.app_id[0]) {
        snprintf(view.app_id, sizeof(view.app_id), "%s", d->app_id);
        snprintf(view.name, sizeof(view.name), "%s", d->app_id);
    }

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    render_draw_text_face(RENDER_FONT_DISPLAY, "Store Detail",
                          safe_x, safe_y + 76.0f * u,
                          xmb_font_scale(34.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    {
        float card_y = (XMB_SAFE_Y + 150.0f) * u;
        float card_h = h - card_y - (XMB_SAFE_Y + 142.0f) * u;
        float card_w = w - 2.0f * safe_x;
        float icon = 132.0f * u;
        float tx;
        float br, bg, bb;

        store_ui_panel(safe_x, card_y, card_w, card_h, 22.0f * u, u, 0);
        render_draw_rect_rounded(safe_x + pad, card_y + pad, icon, icon,
                                 18.0f * u, XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                                 XMB_SURF_LOW_B, 0.92f);
        if (!shell_icons_draw_lucide("package", safe_x + pad + icon * 0.22f,
                                     card_y + pad + icon * 0.22f,
                                     icon * 0.56f, XMB_PRIMARY_R,
                                     XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f))
            shell_icons_draw_lucide("store", safe_x + pad + icon * 0.22f,
                                    card_y + pad + icon * 0.22f,
                                    icon * 0.56f, XMB_PRIMARY_R,
                                    XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
        tx = safe_x + pad + icon + 22.0f * u;
        render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                      view.name, tx, card_y + pad + 2.0f * u,
                                      xmb_font_scale(28.0f, u),
                                      card_w - (tx - safe_x) - pad - 180.0f * u,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B, 1.0f);
        snprintf(line, sizeof(line), "%s  •  %s  •  source %s",
                 view.version,
                 (store_model_format_size(view.size, sz, sizeof(sz)), sz),
                 view.source[0] ? view.source : "store");
        render_draw_text_face_clipped(RENDER_FONT_BODY, line, tx,
                                      card_y + pad + 42.0f * u,
                                      xmb_font_scale(14.0f, u),
                                      card_w - (tx - safe_x) - pad - 180.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        if (view.installed_version[0]) {
            snprintf(line, sizeof(line), "Installed version %s",
                     view.installed_version);
            render_draw_text_face_clipped(RENDER_FONT_MONO, line, tx,
                                          card_y + pad + 68.0f * u,
                                          xmb_font_scale(11.0f, u),
                                          card_w - (tx - safe_x) - pad - 180.0f * u,
                                          XMB_PRIMARY_R, XMB_PRIMARY_G,
                                          XMB_PRIMARY_B, 0.95f);
        }
        /* Status badge on the right. */
        {
            int status = view.status;
            if (status == STORE_STATUS_UPDATE_AVAILABLE) {
                br = 0.98f; bg = 0.78f; bb = 0.35f;
            } else if (status == STORE_STATUS_FAILED) {
                br = 1.0f; bg = 0.42f; bb = 0.42f;
            } else if (status == STORE_STATUS_INSTALLED) {
                br = XMB_GLOW_CYAN_R; bg = XMB_GLOW_CYAN_G; bb = XMB_GLOW_CYAN_B;
            } else {
                br = XMB_PRIMARY_R; bg = XMB_PRIMARY_G; bb = XMB_PRIMARY_B;
            }
            store_ui_badge(safe_x + card_w - pad - 140.0f * u,
                           card_y + pad, view.status_label, u,
                           br, bg, bb, 1.0f);
        }
        /* Description. */
        store_ui_draw_wrapped(view.description[0] ? view.description
                                                  : "No description provided.",
                              safe_x + pad,
                              card_y + pad + icon + 22.0f * u,
                              card_w - pad * 2.0f,
                              24.0f * u, xmb_font_scale(14.0f, u), 5,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        /* Queue progress/error. */
        if (q && (q->state == SHELL_DOWNLOAD_ACTIVE ||
                  q->state == SHELL_DOWNLOAD_QUEUED)) {
            float py = card_y + card_h - 66.0f * u;
            snprintf(line, sizeof(line), "%s  %d%%",
                     strcmp(q->step, "install") == 0 ? "Installing"
                     : strcmp(q->step, "queued") == 0 ? "Queued"
                                                      : "Downloading",
                     q->percent);
            render_draw_text_face(RENDER_FONT_MONO, line,
                                  safe_x + pad, py,
                                  xmb_font_scale(11.0f, u),
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.95f);
            store_ui_progress(safe_x + pad, py + 22.0f * u,
                              card_w - pad * 2.0f, 8.0f * u,
                              q->percent, u);
        } else if (q && q->state == SHELL_DOWNLOAD_FAILED && q->error[0]) {
            render_draw_text_face_clipped(RENDER_FONT_MONO,
                store_model_error_text(q->error),
                safe_x + pad, card_y + card_h - 62.0f * u,
                xmb_font_scale(11.0f, u), card_w - pad * 2.0f,
                1.0f, 0.50f, 0.50f, 0.95f);
        }
    }

    {
        int action = store_model_primary_action(item, q);
        const char *label = store_model_action_label(action);
        float bx, by, bw, bh;
        detail_action_rect(s, &bx, &by, &bw, &bh);
        detail_draw_button(bx, by, bw, bh, u, "A", label, 1,
                           XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B);
        if (item && item->installed > 0) {
            detail_uninstall_rect(s, &bx, &by, &bw, &bh);
            detail_draw_button(bx, by, bw, bh, u, "X", "Uninstall",
                               !s->store.op_active,
                               1.0f, 0.45f, 0.45f);
        }
    }
    if (d->message[0]) {
        render_draw_text_face_clipped(RENDER_FONT_BODY, d->message,
                                      safe_x, h - safe_y - 54.0f * u,
                                      xmb_font_scale(12.0f, u),
                                      w - 2.0f * safe_x,
                                      d->message_error ? 1.0f : XMB_PRIMARY_R,
                                      d->message_error ? 0.5f : XMB_PRIMARY_G,
                                      d->message_error ? 0.5f : XMB_PRIMARY_B,
                                      0.95f);
    }
    store_ui_hints(s, u, h - safe_y - 26.0f * u,
                   item && item->installed > 0
                       ? "A Select   B Back   X Uninstall"
                       : "A Select / Install   B Back");

    if (d->confirm_uninstall) {
        float mx = w * 0.24f, my = h * 0.30f;
        float mw = w * 0.52f, mh = h * 0.34f;
        float b1 = my + mh - 76.0f * u;
        float half = mw * 0.5f;
        store_ui_scrim(w, h);
        store_ui_panel(mx, my, mw, mh, 22.0f * u, u, 0);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              "Uninstall game?",
                              mx + 28.0f * u, my + 26.0f * u,
                              xmb_font_scale(24.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        snprintf(line, sizeof(line),
                 "Remove %s from /data/games? Saves and cache are kept.",
                 view.name);
        store_ui_draw_wrapped(line, mx + 28.0f * u, my + 72.0f * u,
                              mw - 56.0f * u, 24.0f * u,
                              xmb_font_scale(14.0f, u), 3,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        detail_draw_button(mx + 24.0f * u, b1, half - 36.0f * u,
                           46.0f * u, u, "A", "Uninstall", 1,
                           1.0f, 0.45f, 0.45f);
        detail_draw_button(mx + half + 12.0f * u, b1,
                           half - 36.0f * u, 46.0f * u, u, "B", "Cancel", 0,
                           XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B);
    }
}

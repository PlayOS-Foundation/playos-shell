/**
 * screen_store.c — OpenXMB PlayOS Store catalog screen (Sprint 119)
 *
 * Real Store catalog over the S24 playos_store_* API: source pill (Left/Right
 * switches configured sources), catalog list with status badges/progress,
 * loading/empty/error states, A detail, X downloads, Y sources, B Home.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "store_model.h"
#include "shell_strings.h"
#include "store_ui.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>

#define STORE_ROW_H 92.0f
#define STORE_ROW_GAP 10.0f
#define STORE_LIST_TOP 206.0f
#define STORE_PILL_Y 146.0f
#define STORE_PILL_H 52.0f

static int
store_visible_rows(const struct playos_shell *s)
{
    float u = (float)s->output_height / 720.0f;
    float h = (float)s->output_height;
    float list_y = (XMB_SAFE_Y + STORE_LIST_TOP) * u;
    float footer = h - XMB_SAFE_Y * u - 40.0f * u;
    float pitch = (STORE_ROW_H + STORE_ROW_GAP) * u;
    int rows;
    if (footer <= list_y)
        return 1;
    rows = (int)((footer - list_y + STORE_ROW_GAP * u) / pitch);
    if (rows < 1)
        rows = 1;
    if (rows > 6)
        rows = 6;
    return rows;
}

static void
store_pill_rect(const struct playos_shell *s, float *x, float *y,
                float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *y = (XMB_SAFE_Y + STORE_PILL_Y) * u;
    *w = (sw - 2.0f * XMB_SAFE_X * u) * 0.55f;
    *h = STORE_PILL_H * u;
}

static void
store_row_rect(const struct playos_shell *s, int slot, float *x, float *y,
               float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *y = (XMB_SAFE_Y + STORE_LIST_TOP) * u +
         (float)slot * (STORE_ROW_H + STORE_ROW_GAP) * u;
    *w = sw - 2.0f * XMB_SAFE_X * u;
    *h = STORE_ROW_H * u;
}

static void
store_clamp_scroll(struct playos_shell *s)
{
    struct shell_store_state *st = &s->store;
    int vis = store_visible_rows(s);
    if (st->item_count <= 0) {
        st->cursor = 0;
        st->top = 0;
        return;
    }
    if (st->cursor < 0)
        st->cursor = 0;
    if (st->cursor >= st->item_count)
        st->cursor = st->item_count - 1;
    if (st->cursor < st->top)
        st->top = st->cursor;
    if (st->cursor >= st->top + vis)
        st->top = st->cursor - vis + 1;
    if (st->top > st->item_count - vis)
        st->top = st->item_count - vis;
    if (st->top < 0)
        st->top = 0;
}

static void
store_cycle_source(struct playos_shell *s, int delta)
{
    struct shell_store_state *st = &s->store;
    if (st->source_count <= 0)
        return;
    if (st->source_count == 1) {
        shell_set_toast(s, shell_str(SHELL_STR_STORE_ONLY_ONE_SOURCE));
        return;
    }
    st->active_source = store_model_cycle_source(st->active_source, delta,
                                                 st->source_count);
    shell_store_select_source(s, st->active_source, 1);
    shell_ui_tone_play(s, SHELL_TONE_MOVE);
}

void
screen_store_enter(struct playos_shell *s)
{
    struct shell_store_state *st = &s->store;
    screen_library_load(s, false);
    shell_store_enter(s);
    store_clamp_scroll(s);
    if (st->item_count > 0)
        st->focus = 1;
    else if (st->focus == 0 || st->source_count > 0)
        st->focus = 0;
}

bool
screen_store_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_store_busy(const struct playos_shell *s)
{
    return shell_store_busy(s) != 0;
}

void
screen_store_update(struct playos_shell *s)
{
    struct shell_store_state *st = &s->store;
    float px, py, pw, ph;

    store_clamp_scroll(s);

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        shell_store_sources_state_reset(&s->store_sources);
        shell_switch_screen(s, SCREEN_STORE_SOURCES);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        shell_store_open_downloads(s, SCREEN_STORE);
        return;
    }
    if (st->source_count <= 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            shell_store_sources_state_reset(&s->store_sources);
            shell_switch_screen(s, SCREEN_STORE_SOURCES);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
            shell_topbar_focus_enter(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        store_cycle_source(s, -1);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        store_cycle_source(s, 1);
        return;
    }

    if (st->focus == 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            store_cycle_source(s, -1);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            store_cycle_source(s, 1);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            shell_topbar_focus_enter(s);
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            if (st->item_count > 0) {
                st->focus = 1;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (st->op_active) {
                shell_set_toast(s, shell_str(SHELL_STR_STORE_OP_IN_PROGRESS));
            } else if (st->item_count == 0 || st->error_code[0]) {
                shell_store_retry(s);
            } else {
                st->focus = 1;
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            }
        }
    } else {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (st->cursor > 0) {
                st->cursor--;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            } else {
                st->focus = 0;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            if (st->item_count > 0 &&
                st->cursor + 1 < st->item_count) {
                st->cursor++;
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (st->item_count > 0) {
                const PlayOSStoreItem *it = &st->items[st->cursor];
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                shell_store_open_detail(s, it->app_id);
                return;
            }
            if (st->error_code[0])
                shell_store_retry(s);
            else if (st->source_count <= 0) {
                shell_store_sources_state_reset(&s->store_sources);
                shell_switch_screen(s, SCREEN_STORE_SOURCES);
            }
        }
    }
    store_clamp_scroll(s);

    /* Touch: tap the source pill or a row. */
    store_pill_rect(s, &px, &py, &pw, &ph);
    if (shell_input_touch_tap(s, px, py, pw, ph)) {
        if (st->source_count > 1)
            store_cycle_source(s, 1);
        else if (st->item_count == 0 || st->error_code[0])
            shell_store_retry(s);
        else {
            st->focus = 1;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        }
        return;
    }
    {
        int vis = store_visible_rows(s);
        for (int slot = 0; slot < vis; slot++) {
            int idx = st->top + slot;
            if (idx >= st->item_count)
                break;
            store_row_rect(s, slot, &px, &py, &pw, &ph);
            if (shell_input_touch_tap(s, px, py, pw, ph)) {
                st->cursor = idx;
                st->focus = 1;
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                shell_store_open_detail(s, st->items[idx].app_id);
                return;
            }
        }
    }
}

static void
store_status_color(int status, float *r, float *g, float *b)
{
    switch (status) {
    case STORE_STATUS_INSTALLED:
        *r = XMB_GLOW_CYAN_R; *g = XMB_GLOW_CYAN_G; *b = XMB_GLOW_CYAN_B;
        break;
    case STORE_STATUS_UPDATE_AVAILABLE:
        *r = 0.98f; *g = 0.78f; *b = 0.35f;
        break;
    case STORE_STATUS_FAILED:
        *r = 1.0f; *g = 0.42f; *b = 0.42f;
        break;
    case STORE_STATUS_DOWNLOADING:
    case STORE_STATUS_INSTALLING:
    case STORE_STATUS_QUEUED:
        *r = XMB_PRIMARY_R; *g = XMB_PRIMARY_G; *b = XMB_PRIMARY_B;
        break;
    default:
        *r = XMB_ON_SURF_VAR_R; *g = XMB_ON_SURF_VAR_G;
        *b = XMB_ON_SURF_VAR_B;
        break;
    }
}

static void
store_draw_item_row(struct playos_shell *s, float u, int slot, int idx)
{
    const PlayOSStoreItem *it = &s->store.items[idx];
    const struct shell_download_item *q =
        store_model_queue_item(&s->downloads, it->app_id);
    struct store_item_view view;
    float x, y, w, h;
    float pad = 18.0f * u;
    float icon = 56.0f * u;
    float title_scale = xmb_font_scale(18.0f, u);
    float sub_scale = xmb_font_scale(12.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float br, bg, bb;
    char sub[256], size[32];

    store_model_item_view(it, q, "", &view);
    store_row_rect(s, slot, &x, &y, &w, &h);
    int focused = (idx == s->store.cursor && s->store.focus == 1 &&
                   !s->topbar_focus);
    store_ui_panel(x, y, w, h, 18.0f * u, u, focused);

    /* Icon tile. */
    {
        const PlayOSStoreSource *src = shell_store_active_source(s);
        const char *sid = src ? src->store_id : "";
        render_draw_rect_rounded(x + pad, y + (h - icon) * 0.5f, icon, icon,
                                 14.0f * u, XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                                 XMB_SURF_LOW_B, 0.9f);
        store_ui_draw_icon(s, sid, it->app_id, it->version,
                           x + pad, y + (h - icon) * 0.5f, icon, 1.0f);
    }

    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, view.name,
                                  x + pad + icon + 16.0f * u,
                                  y + 14.0f * u, title_scale,
                                  w - pad * 2.0f - icon - 16.0f * u - 190.0f * u,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
    store_model_format_size(view.size, size, sizeof(size));
    snprintf(sub, sizeof(sub), "%s  •  %s%s%s", view.version, size,
             view.installed_version[0] ? shell_str(SHELL_STR_STORE_INSTALLED_SUFFIX) : "",
             view.installed_version[0] ? view.installed_version : "");
    render_draw_text_face_clipped(RENDER_FONT_BODY, sub,
                                  x + pad + icon + 16.0f * u,
                                  y + 18.0f * u + title_px,
                                  sub_scale,
                                  w - pad * 2.0f - icon - 16.0f * u - 190.0f * u,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
    if (view.description[0]) {
        render_draw_text_face_clipped(RENDER_FONT_BODY, view.description,
                                      x + pad + icon + 16.0f * u,
                                      y + 18.0f * u + title_px +
                                          (float)render_font_size(sub_scale) +
                                          4.0f * u,
                                      sub_scale,
                                      w - pad * 2.0f - icon - 16.0f * u - 190.0f * u,
                                      XMB_OUTLINE_R, XMB_OUTLINE_G,
                                      XMB_OUTLINE_B, 0.90f);
    }
    store_status_color(view.status, &br, &bg, &bb);
    store_ui_badge(x + w - pad - 150.0f * u, y + 18.0f * u,
                   view.status_label, u, br, bg, bb, 1.0f);
    if (view.status == STORE_STATUS_DOWNLOADING ||
        view.status == STORE_STATUS_INSTALLING) {
        store_ui_progress(x + w - pad - 170.0f * u,
                          y + h - 28.0f * u, 150.0f * u, 8.0f * u,
                          view.percent, u);
    } else if (view.status == STORE_STATUS_FAILED && view.error[0]) {
        render_draw_text_face_clipped(RENDER_FONT_MONO,
            store_model_error_text(view.error),
            x + w - pad - 190.0f * u, y + 52.0f * u,
            xmb_font_scale(9.0f, u), 182.0f * u,
            1.0f, 0.5f, 0.5f, 0.95f);
    }
}

void
screen_store_draw(struct playos_shell *s)
{
    struct shell_store_state *st = &s->store;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    const PlayOSStoreSource *src = shell_store_active_source(s);
    char line[256];

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_STORE_TITLE),
                          safe_x, safe_y + 76.0f * u,
                          xmb_font_scale(34.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY,
                          shell_str(SHELL_STR_STORE_SUBTITLE),
                          safe_x, safe_y + 76.0f * u + 46.0f * u,
                          xmb_font_scale(14.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (st->loading || st->op_active) {
        const char *msg = (st->op == SHELL_STORE_OP_REFRESH ||
                           st->op == SHELL_STORE_OP_NONE)
                              ? shell_str(SHELL_STR_STORE_REFRESHING) : "";
        if (msg[0]) {
            float tw = render_text_width_face(RENDER_FONT_MONO, msg,
                                              xmb_font_scale(11.0f, u));
            render_draw_text_face(RENDER_FONT_MONO, msg,
                                  w - safe_x - tw,
                                  safe_y + 82.0f * u,
                                  xmb_font_scale(11.0f, u),
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.95f);
        }
    }

    /* Source pill. */
    {
        float px, py, pw, ph;
        store_pill_rect(s, &px, &py, &pw, &ph);
        int focused = (st->focus == 0 && !s->topbar_focus);
        store_ui_panel(px, py, pw, ph, ph * 0.5f, u, focused);
        if (src) {
            snprintf(line, sizeof(line), shell_str(SHELL_STR_STORE_SOURCE_LINE_FMT),
                     src->name, src->store_id);
        } else {
            snprintf(line, sizeof(line), "%s",
                     shell_str(SHELL_STR_STORE_NO_SOURCES_HINT));
        }
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, line,
                                      px + 22.0f * u,
                                      py + (ph - (float)render_font_size(
                                          xmb_font_scale(14.0f, u))) * 0.5f,
                                      xmb_font_scale(14.0f, u), pw - 44.0f * u,
                                      focused ? XMB_FOCUS_R : XMB_PRIMARY_R,
                                      focused ? XMB_FOCUS_G : XMB_PRIMARY_G,
                                      focused ? XMB_FOCUS_B : XMB_PRIMARY_B,
                                      1.0f);
    }

    /* Error banner when cached items are shown. */
    if (st->error_code[0] && st->item_count > 0) {
        char banner[200];
        snprintf(banner, sizeof(banner),
                 shell_str(SHELL_STR_STORE_REFRESH_FAILED_FMT),
                 store_model_error_text(st->error_code));
        render_draw_text_face_clipped(RENDER_FONT_MONO, banner,
                                      safe_x, (XMB_SAFE_Y + STORE_PILL_Y +
                                               STORE_PILL_H + 12.0f) * u,
                                      xmb_font_scale(10.0f, u),
                                      w - 2.0f * safe_x,
                                      1.0f, 0.55f, 0.55f, 0.95f);
    }

    if (st->source_count <= 0) {
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_STORE_NO_SOURCES_TITLE),
                              safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 20.0f) * u,
                              xmb_font_scale(22.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_STORE_NO_SOURCES_DETAIL),
                              safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 60.0f) * u,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    } else if (st->item_count == 0) {
        char big[128];
        if (st->loading || st->op_active) {
            snprintf(big, sizeof(big), "%s",
                     shell_str(SHELL_STR_STORE_LOADING));
            render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, big,
                                  safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 20.0f) * u,
                                  xmb_font_scale(22.0f, u),
                                  XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        } else if (st->error_code[0]) {
            snprintf(big, sizeof(big), "%s",
                     shell_str(SHELL_STR_STORE_LOAD_FAILED));
            render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, big,
                                  safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 20.0f) * u,
                                  xmb_font_scale(22.0f, u),
                                  XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
            render_draw_text_face_clipped(RENDER_FONT_BODY,
                store_model_error_text(st->error_code), safe_x,
                (XMB_SAFE_Y + STORE_LIST_TOP + 62.0f) * u,
                xmb_font_scale(14.0f, u), w - 2.0f * safe_x,
                XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
            render_draw_text_face(RENDER_FONT_MONO,
                                  shell_str(SHELL_STR_STORE_FOOTER_RETRY),
                                  safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 102.0f) * u,
                                  xmb_font_scale(12.0f, u),
                                  XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
        } else {
            snprintf(big, sizeof(big), "%s",
                     shell_str(SHELL_STR_STORE_EMPTY_CATALOG));
            render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, big,
                                  safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 20.0f) * u,
                                  xmb_font_scale(22.0f, u),
                                  XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
            render_draw_text_face(RENDER_FONT_BODY,
                                  shell_str(SHELL_STR_STORE_FOOTER_REFRESH),
                                  safe_x, (XMB_SAFE_Y + STORE_LIST_TOP + 62.0f) * u,
                                  xmb_font_scale(14.0f, u),
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
        }
    } else {
        int vis = store_visible_rows(s);
        for (int slot = 0; slot < vis; slot++) {
            int idx = st->top + slot;
            if (idx >= st->item_count)
                break;
            store_draw_item_row(s, u, slot, idx);
        }
    }

    store_ui_hints(s, u, h - safe_y - 26.0f * u,
                   shell_str(SHELL_STR_STORE_FOOTER_LIST));
}

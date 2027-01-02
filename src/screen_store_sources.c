/**
 * screen_store_sources.c — PlayOS Store sources management (Sprint 119)
 *
 * Lists configured store sources through playos_store_list_sources, selects +
 * refreshes (A), adds a store via four OSK fields (Store ID, Name, Catalog URL,
 * Public key; X), removes with confirmation (Y), B returns to Store.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell_paths.h"
#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "store_backend.h"
#include "store_model.h"
#include "store_ui.h"
#include "shell_icons.h"
#include "raylib.h"
#include "playos/playos_logging.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SRC_ROW_H 92.0f
#define SRC_ROW_GAP 10.0f
#define SRC_LIST_TOP 154.0f

static const char *const k_field_names[4] = {
    "Store ID", "Store name", "Catalog URL", "Public key"
};
static const char *const k_field_prompts[4] = {
    "Enter store ID (letters/digits/._-)",
    "Enter store display name",
    "Enter catalog URL (https://...)",
    "Enter Ed25519 public key (base64 or 64-hex)"
};

static int
sources_visible_rows(const struct playos_shell *s)
{
    float u = (float)s->output_height / 720.0f;
    float h = (float)s->output_height;
    float top = (XMB_SAFE_Y + SRC_LIST_TOP) * u;
    float bottom = h - (XMB_SAFE_Y + 132.0f) * u;
    float pitch = (SRC_ROW_H + SRC_ROW_GAP) * u;
    int rows;
    if (bottom <= top)
        return 1;
    rows = (int)((bottom - top + SRC_ROW_GAP * u) / pitch);
    if (rows < 1) rows = 1;
    if (rows > 5) rows = 5;
    return rows;
}

static void
sources_row_rect(const struct playos_shell *s, int slot, float *x, float *y,
                 float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *y = (XMB_SAFE_Y + SRC_LIST_TOP) * u +
         (float)slot * (SRC_ROW_H + SRC_ROW_GAP) * u;
    *w = sw - 2.0f * XMB_SAFE_X * u;
    *h = SRC_ROW_H * u;
}

static void
sources_add_rect(const struct playos_shell *s, float *x, float *y,
                 float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *w = sw - 2.0f * XMB_SAFE_X * u;
    *h = 52.0f * u;
    *y = (float)s->output_height - (XMB_SAFE_Y + 118.0f) * u;
}

static void
sources_clamp(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    int vis = sources_visible_rows(s);
    int count = s->store.source_count;

    if (count <= 0) {
        st->cursor = 0;
        st->top = 0;
        return;
    }
    if (st->cursor < 0) st->cursor = 0;
    if (st->cursor >= count) st->cursor = count - 1;
    if (st->cursor < st->top) st->top = st->cursor;
    if (st->cursor >= st->top + vis) st->top = st->cursor - vis + 1;
    if (st->top > count - vis) st->top = count - vis;
    if (st->top < 0) st->top = 0;
}

static char *
sources_field_buf(struct shell_store_sources_state *st, int field,
                  size_t *sz)
{
    switch (field) {
    case 0: *sz = sizeof(st->add_id); return st->add_id;
    case 1: *sz = sizeof(st->add_name); return st->add_name;
    case 2: *sz = sizeof(st->add_url); return st->add_url;
    default: *sz = sizeof(st->add_key); return st->add_key;
    }
}

static int
sources_start_osk(struct playos_shell *s, int field)
{
    struct shell_store_sources_state *st = &s->store_sources;
    PlayOSTextRequest req;

    if (field < 0 || field > 3)
        return -1;
    memset(&req, 0, sizeof(req));
    req.prompt = k_field_prompts[field];
    req.max_len = (field == 2) ? 255u : (field == 1 ? 120u
                                       : (field == 3 ? 64u : 48u));
    req.masked = 0;
    st->add_field = field;
    st->osk_req = (playos_input_request_text(&req) == 0);
    if (!st->osk_req) {
        snprintf(st->message, sizeof(st->message),
                 "On-screen keyboard unavailable");
        st->message_error = 1;
        st->message_at = s->elapsed_time;
        st->add_active = 0;
        return -1;
    }
    return 0;
}

static void
sources_begin_add(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;

    memset(st->add_id, 0, sizeof(st->add_id));
    memset(st->add_name, 0, sizeof(st->add_name));
    memset(st->add_url, 0, sizeof(st->add_url));
    memset(st->add_key, 0, sizeof(st->add_key));
    st->message[0] = '\0';
    st->message_error = 0;
    st->add_active = 1;
    st->add_field = 0;
    sources_start_osk(s, 0);
}

static void
sources_finish_add(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    PlayOSStoreSource src;
    int allow_http, rc;
    const char *err = NULL;

    {
        char allow_path[512];
        if (shell_data_path(allow_path, sizeof(allow_path),
                            "config/allow-http-store") == 0)
            allow_http = access(allow_path, F_OK) == 0;
        else
            allow_http = 0;
    }
    if (!store_model_valid_store_id(st->add_id))
        err = "Invalid store ID (letters/digits/._-)";
    else if (!st->add_name[0])
        err = "Store name cannot be empty";
    else if (!store_model_valid_catalog_url(st->add_url, allow_http))
        err = allow_http ? "Catalog URL must be http(s)://"
                         : "Catalog URL must start with https://";
    else if (!store_model_valid_public_key(st->add_key))
        err = "Public key must be base64 or 64-hex Ed25519";
    if (err) {
        snprintf(st->message, sizeof(st->message), "%s", err);
        st->message_error = 1;
        st->message_at = s->elapsed_time;
        st->add_active = 0;
        return;
    }
    memset(&src, 0, sizeof(src));
    snprintf(src.store_id, sizeof(src.store_id), "%s", st->add_id);
    snprintf(src.name, sizeof(src.name), "%s", st->add_name);
    snprintf(src.catalog_url, sizeof(src.catalog_url), "%s", st->add_url);
    snprintf(src.public_key, sizeof(src.public_key), "%s", st->add_key);
    rc = shell_store_add_source_api(s, &src);
    if (rc == 0) {
        snprintf(st->message, sizeof(st->message), "Store added and refreshing");
        st->message_error = 0;
        st->message_at = s->elapsed_time;
        shell_toast_push(s, shell_str(SHELL_STR_STORE_ADDED), 2.4);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else if (rc == -EEXIST) {
        snprintf(st->message, sizeof(st->message),
                 "Store ID already exists");
        st->message_error = 1;
        st->message_at = s->elapsed_time;
    } else {
        snprintf(st->message, sizeof(st->message),
                 "Invalid store details (check ID/URL/key)");
        st->message_error = 1;
        st->message_at = s->elapsed_time;
        PLAYOS_LOG_W("store", "add source failed rc=%d", rc);
    }
    st->add_active = 0;
}

static void
sources_handle_osk(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    PlayOSTextEvent ev;

    if (!st->osk_req)
        return;
    while (playos_input_poll_text(&ev)) {
        size_t sz = 0;
        char *buf = sources_field_buf(st, st->add_field, &sz);
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(buf, sz, "%.*s", (int)sz - 1, ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            snprintf(buf, sz, "%.*s", (int)sz - 1, ev.text);
            st->osk_req = 0;
            if (st->add_field < 3) {
                sources_start_osk(s, st->add_field + 1);
            } else {
                sources_finish_add(s);
            }
            return;
        } else {
            st->osk_req = 0;
            st->add_active = 0;
            snprintf(st->message, sizeof(st->message), "Add store cancelled");
            st->message_error = 0;
            st->message_at = s->elapsed_time;
            return;
        }
    }
}

void
screen_store_sources_enter(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    st->modal = 0;
    st->modal_id[0] = '\0';
    st->add_active = 0;
    st->osk_req = 0;
    st->message[0] = '\0';
    shell_store_load_sources(s);
    if (s->store.active_source >= 0 &&
        s->store.active_source < s->store.source_count)
        st->cursor = s->store.active_source;
    sources_clamp(s);
}

bool
screen_store_sources_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_store_sources_busy(const struct playos_shell *s)
{
    return s && (s->store_sources.osk_req || s->store.loading ||
                 s->store.op_active);
}

void
screen_store_sources_update(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    float bx, by, bw, bh;
    int count = s->store.source_count;

    if (st->add_active) {
        sources_handle_osk(s);
        return;
    }
    if (st->modal) {
        float u = (float)s->output_height / 720.0f;
        float w = (float)s->output_width;
        float h = (float)s->output_height;
        float mx = w * 0.24f, my = h * 0.30f;
        float mw = w * 0.52f, mh = h * 0.34f;
        float b1 = my + mh - 76.0f * u;
        float half = mw * 0.5f;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            st->modal = 0;
            shell_ui_tone_play(s, SHELL_TONE_BACK);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) ||
            shell_input_touch_tap(s, mx + 24.0f * u, b1,
                                  half - 36.0f * u, 46.0f * u)) {
            int rc = shell_store_remove_source_api(s, st->modal_id);
            st->modal = 0;
            if (rc == 0) {
                snprintf(st->message, sizeof(st->message), "Store removed");
                st->message_error = 0;
                st->message_at = s->elapsed_time;
                shell_toast_push(s, shell_str(SHELL_STR_STORE_REMOVED), 2.2);
            } else {
                snprintf(st->message, sizeof(st->message),
                         "Could not remove store");
                st->message_error = 1;
                st->message_at = s->elapsed_time;
            }
            sources_clamp(s);
            return;
        }
        if (shell_input_touch_tap(s, mx + half + 12.0f * u, b1,
                                  half - 36.0f * u, 46.0f * u)) {
            st->modal = 0;
            return;
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_STORE);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        sources_begin_add(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        if (count > 0) {
            const PlayOSStoreSource *src = &s->store.sources[st->cursor];
            st->modal = 1;
            snprintf(st->modal_id, sizeof(st->modal_id), "%s", src->store_id);
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        }
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (st->cursor > 0) {
            st->cursor--;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else {
            shell_topbar_focus_enter(s);
            return;
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (count > 0 && st->cursor + 1 < count) {
            st->cursor++;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        if (count > 0) {
            const PlayOSStoreSource *src = &s->store.sources[st->cursor];
            s->store.active_source = st->cursor;
            s->store.cursor = 0;
            s->store.top = 0;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_store_select_source(s, st->cursor, 1);
            snprintf(st->message, sizeof(st->message), "Refreshing %s",
                     src->name);
            st->message_error = 0;
            st->message_at = s->elapsed_time;
        }
    }
    sources_clamp(s);

    sources_add_rect(s, &bx, &by, &bw, &bh);
    if (shell_input_touch_tap(s, bx, by, bw, bh)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        sources_begin_add(s);
        return;
    }
    {
        int vis = sources_visible_rows(s);
        for (int slot = 0; slot < vis; slot++) {
            int idx = st->top + slot;
            if (idx >= count)
                break;
            sources_row_rect(s, slot, &bx, &by, &bw, &bh);
            if (shell_input_touch_tap(s, bx, by, bw, bh)) {
                st->cursor = idx;
                s->store.active_source = idx;
                shell_store_select_source(s, idx, 1);
                snprintf(st->message, sizeof(st->message), "Refreshing %s",
                         s->store.sources[idx].name);
                st->message_error = 0;
                st->message_at = s->elapsed_time;
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                return;
            }
        }
    }
}

void
screen_store_sources_draw(struct playos_shell *s)
{
    struct shell_store_sources_state *st = &s->store_sources;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    int count = s->store.source_count;
    int vis;
    char line[1024];

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_STORE_SOURCES),
                          safe_x, safe_y + 76.0f * u,
                          xmb_font_scale(34.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    snprintf(line, sizeof(line), "%d configured store%s%s",
             count, count == 1 ? "" : "s",
             s->store.loading ? "  •  Refreshing..." : "");
    render_draw_text_face(RENDER_FONT_BODY, line, safe_x,
                          safe_y + 76.0f * u + 46.0f * u,
                          xmb_font_scale(14.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    vis = sources_visible_rows(s);
    if (count == 0) {
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_STORE_NO_SOURCES_TITLE),
                              safe_x, (XMB_SAFE_Y + SRC_LIST_TOP + 20.0f) * u,
                              xmb_font_scale(22.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_PRESS_X_TO_ADD_A_STORE_SOURCE),
                              safe_x, (XMB_SAFE_Y + SRC_LIST_TOP + 62.0f) * u,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }
    for (int slot = 0; slot < vis; slot++) {
        int idx = st->top + slot;
        const PlayOSStoreSource *src;
        float x, y, rw, rh;
        float pad = 18.0f * u;
        int focused;

        if (idx >= count)
            break;
        src = &s->store.sources[idx];
        sources_row_rect(s, slot, &x, &y, &rw, &rh);
        focused = (idx == st->cursor && !s->topbar_focus);
        store_ui_panel(x, y, rw, rh, 18.0f * u, u, focused);
        if (idx == s->store.active_source) {
            render_draw_circle(x + pad + 6.0f * u, y + rh * 0.5f,
                               7.0f * u, XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                               XMB_GLOW_CYAN_B, 1.0f);
        } else {
            render_draw_circle_lines(x + pad + 6.0f * u, y + rh * 0.5f,
                                     6.0f * u,
                                     XMB_OUTLINE_R, XMB_OUTLINE_G,
                                     XMB_OUTLINE_B, 0.8f);
        }
        snprintf(line, sizeof(line), "%s  (%s)%s",
                 src->name, src->store_id,
                 idx == s->store.active_source ? "  •  Active" : "");
        render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, line,
                                      x + pad + 26.0f * u, y + 14.0f * u,
                                      xmb_font_scale(18.0f, u),
                                      rw - pad * 2.0f - 26.0f * u,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY, src->catalog_url,
                                      x + pad + 26.0f * u, y + 42.0f * u,
                                      xmb_font_scale(12.0f, u),
                                      rw - pad * 2.0f - 26.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        snprintf(line, sizeof(line), "key %s", src->public_key);
        render_draw_text_face_clipped(RENDER_FONT_MONO, line,
                                      x + pad + 26.0f * u, y + 66.0f * u,
                                      xmb_font_scale(10.0f, u),
                                      rw - pad * 2.0f - 26.0f * u,
                                      XMB_PRIMARY_R, XMB_PRIMARY_G,
                                      XMB_PRIMARY_B, 0.95f);
    }

    {
        float bx, by, bw, bh;
        sources_add_rect(s, &bx, &by, &bw, &bh);
        store_ui_panel(bx, by, bw, bh, 16.0f * u, u, 0);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM,
                              shell_str(SHELL_STR_X_ADD_STORE_ID_NAME_CATALOG_URL_PUBLIC_KEY),
                              bx + 20.0f * u,
                              by + (bh - (float)render_font_size(
                                  xmb_font_scale(14.0f, u))) * 0.5f,
                              xmb_font_scale(14.0f, u),
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
    }
    if (st->message[0]) {
        render_draw_text_face_clipped(RENDER_FONT_BODY, st->message,
                                      safe_x, h - safe_y - 62.0f * u,
                                      xmb_font_scale(12.0f, u),
                                      w - 2.0f * safe_x,
                                      st->message_error ? 1.0f : XMB_PRIMARY_R,
                                      st->message_error ? 0.5f : XMB_PRIMARY_G,
                                      st->message_error ? 0.5f : XMB_PRIMARY_B,
                                      0.95f);
    }
    store_ui_hints(s, u, h - safe_y - 26.0f * u,
                   shell_str(SHELL_STR_A_SELECT_REFRESH_B_BACK_X_ADD_STORE_Y_REMOVE));

    if (st->add_active) {
        size_t sz = 0;
        char *buf = sources_field_buf(st, st->add_field, &sz);
        float mx = w * 0.2f, my = h * 0.28f;
        float mw = w * 0.6f, mh = h * 0.42f;
        store_ui_scrim(w, h);
        store_ui_panel(mx, my, mw, mh, 22.0f * u, u, 0);
        snprintf(line, sizeof(line), "Add Store — %s (%d/4)",
                 k_field_names[st->add_field], st->add_field + 1);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, line,
                              mx + 28.0f * u, my + 26.0f * u,
                              xmb_font_scale(24.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY, k_field_prompts[st->add_field],
                                      mx + 28.0f * u, my + 72.0f * u,
                                      xmb_font_scale(14.0f, u),
                                      mw - 56.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        store_ui_panel(mx + 28.0f * u, my + 112.0f * u,
                       mw - 56.0f * u, 46.0f * u, 12.0f * u, u, 1);
        render_draw_text_face_clipped(RENDER_FONT_MONO, buf[0] ? buf : shell_str(SHELL_STR_TYPING),
                                      mx + 46.0f * u, my + 126.0f * u,
                                      xmb_font_scale(12.0f, u),
                                      mw - 92.0f * u,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B, 1.0f);
        snprintf(line, sizeof(line),
                 "ID: %s   Name: %s   URL: %s",
                 st->add_id, st->add_name, st->add_url);
        render_draw_text_face_clipped(RENDER_FONT_MONO, line,
                                      mx + 28.0f * u, my + 178.0f * u,
                                      xmb_font_scale(10.0f, u),
                                      mw - 56.0f * u,
                                      XMB_OUTLINE_R, XMB_OUTLINE_G,
                                      XMB_OUTLINE_B, 0.9f);
    }

    if (st->modal) {
        float mx = w * 0.24f, my = h * 0.30f;
        float mw = w * 0.52f, mh = h * 0.34f;
        float b1 = my + mh - 76.0f * u;
        float half = mw * 0.5f;
        int last = (count <= 1);
        store_ui_scrim(w, h);
        store_ui_panel(mx, my, mw, mh, 22.0f * u, u, 0);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              last ? shell_str(SHELL_STR_REMOVE_LAST_STORE_SOURCE)
                                   : shell_str(SHELL_STR_REMOVE_STORE_SOURCE),
                              mx + 28.0f * u, my + 26.0f * u,
                              xmb_font_scale(24.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        snprintf(line, sizeof(line),
                 "Remove \"%s\"? Its registered catalog cache stays on disk; the Store will have no sources left.",
                 st->modal_id);
        store_ui_draw_wrapped(last ? "This is the only configured source. Removing it leaves the Store empty until you add another."
                                   : line,
                              mx + 28.0f * u, my + 72.0f * u,
                              mw - 56.0f * u, 24.0f * u,
                              xmb_font_scale(14.0f, u), 3,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_A_REMOVE_B_CANCEL),
                              mx + 28.0f * u, b1 + 12.0f * u,
                              xmb_font_scale(12.0f, u),
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
        (void)half;
    }
}

/**
 * screen_store_downloads.c — PlayOS Store download queue screen (Sprint 119)
 *
 * Shared global shell_downloads_* queue; game items use the single-worker
 * QUEUED/ACTIVE semantics, System update items keep Pause/Resume/Stop/Remove.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "store_model.h"
#include "downloads_ui.h"
#include "store_ui.h"
#include "shell_icons.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>

#define SDL_ROW_H 96.0f
#define SDL_ROW_GAP 10.0f
#define SDL_LIST_TOP 152.0f

static int
dl_visible_rows(const struct playos_shell *s)
{
    float u = (float)s->output_height / 720.0f;
    float h = (float)s->output_height;
    float top = (XMB_SAFE_Y + SDL_LIST_TOP) * u;
    float bottom = h - (XMB_SAFE_Y + 150.0f) * u;
    float pitch = (SDL_ROW_H + SDL_ROW_GAP) * u;
    int rows;
    if (bottom <= top)
        return 1;
    rows = (int)((bottom - top + SDL_ROW_GAP * u) / pitch);
    if (rows < 1) rows = 1;
    if (rows > 5) rows = 5;
    return rows;
}

static void
dl_row_rect(const struct playos_shell *s, int slot, float *x, float *y,
            float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *y = (XMB_SAFE_Y + SDL_LIST_TOP) * u +
         (float)slot * (SDL_ROW_H + SDL_ROW_GAP) * u;
    *w = sw - 2.0f * XMB_SAFE_X * u;
    *h = SDL_ROW_H * u;
}

static void
dl_actions_rect(const struct playos_shell *s, float *x, float *y,
                float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    *x = XMB_SAFE_X * u;
    *w = sw - 2.0f * XMB_SAFE_X * u;
    *h = 52.0f * u;
    *y = (float)s->output_height - (XMB_SAFE_Y + 112.0f) * u;
}

static void
dl_clamp(struct playos_shell *s)
{
    struct shell_store_downloads_state *st = &s->store_downloads;
    int total = shell_downloads_count(&s->downloads);
    int vis = dl_visible_rows(s);
    if (total <= 0) {
        st->cursor = 0;
        st->top = 0;
        st->actions = 0;
        return;
    }
    if (st->cursor < 0) st->cursor = 0;
    if (st->cursor >= total) st->cursor = total - 1;
    if (st->cursor < st->top) st->top = st->cursor;
    if (st->cursor >= st->top + vis) st->top = st->cursor - vis + 1;
    if (st->top > total - vis) st->top = total - vis;
    if (st->top < 0) st->top = 0;
}

static int
dl_item_actions(const struct shell_download_item *it,
                enum shell_dl_action *ids, const char **labels)
{
    return shell_dl_action_list(it, ids, labels, 4);
}

static void
dl_action_chip_rect(const struct playos_shell *s, int index, int count,
                    float *x, float *y, float *w, float *h)
{
    float u = (float)s->output_height / 720.0f;
    float sw = (float)s->output_width;
    float ax, ay, aw, ah;
    float gap = 10.0f * u;
    dl_actions_rect(s, &ax, &ay, &aw, &ah);
    if (count < 1) count = 1;
    *w = (aw - gap * (float)(count - 1)) / (float)count;
    *x = ax + (float)index * (*w + gap);
    *y = ay;
    *h = ah;
    (void)sw;
}

void
screen_store_downloads_enter(struct playos_shell *s)
{
    struct shell_store_downloads_state *st = &s->store_downloads;
    st->actions = 0;
    st->action = 0;
    dl_clamp(s);
}

bool
screen_store_downloads_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_store_downloads_busy(const struct playos_shell *s)
{
    return shell_store_busy(s) != 0 ||
           shell_downloads_active_count(&s->downloads) > 0;
}

void
screen_store_downloads_update(struct playos_shell *s)
{
    struct shell_store_downloads_state *st = &s->store_downloads;
    int total = shell_downloads_count(&s->downloads);

    dl_clamp(s);
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        st->actions = 0;
        shell_switch_screen(s, (enum playos_screen)st->origin);
        return;
    }

    if (st->actions) {
        const struct shell_download_item *it =
            shell_downloads_at(&s->downloads, st->cursor);
        enum shell_dl_action ids[4];
        const char *labels[4];
        int n = dl_item_actions(it, ids, labels);
        if (!it || n <= 0) {
            st->actions = 0;
            return;
        }
        if (st->action < 0 || st->action >= n)
            st->action = 0;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            st->action = (st->action + n - 1) % n;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            st->action = (st->action + 1) % n;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_dl_apply_action(s, it, ids[st->action]);
            st->actions = 0;
        }
        for (int i = 0; i < n; i++) {
            float x, y, w, h;
            dl_action_chip_rect(s, i, n, &x, &y, &w, &h);
            if (shell_input_touch_tap(s, x, y, w, h)) {
                shell_dl_apply_action(s, it, ids[i]);
                st->actions = 0;
                return;
            }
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
        if (total > 0 && st->cursor + 1 < total) {
            st->cursor++;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) ||
        shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        const struct shell_download_item *it =
            shell_downloads_at(&s->downloads, st->cursor);
        enum shell_dl_action ids[4];
        const char *labels[4];
        if (it && dl_item_actions(it, ids, labels) > 0) {
            st->actions = 1;
            st->action = 0;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        } else if (it) {
            shell_toast_push(s, shell_str(SHELL_STR_DOWNLOAD_IS_IN_PROGRESS), 2.2);
        }
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        int removed = shell_downloads_clear_completed(&s->downloads);
        if (removed > 0) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Cleared %d completed",
                     removed);
            shell_toast_push(s, msg, 2.2);
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            dl_clamp(s);
        }
        return;
    }

    {
        int vis = dl_visible_rows(s);
        for (int slot = 0; slot < vis; slot++) {
            int idx = st->top + slot;
            float x, y, w, h;
            if (idx >= total)
                break;
            dl_row_rect(s, slot, &x, &y, &w, &h);
            if (shell_input_touch_tap(s, x, y, w, h)) {
                if (st->cursor == idx) {
                    const struct shell_download_item *it =
                        shell_downloads_at(&s->downloads, idx);
                    enum shell_dl_action ids[4];
                    const char *labels[4];
                    if (it && dl_item_actions(it, ids, labels) > 0) {
                        st->actions = 1;
                        st->action = 0;
                    }
                } else {
                    st->cursor = idx;
                    shell_ui_tone_play(s, SHELL_TONE_MOVE);
                }
                return;
            }
        }
    }
}

static void
dl_draw_status(const struct shell_download_item *it, float x, float y,
               float w, float u)
{
    char line[256];
    const char *err = it->error;
    float scale = xmb_font_scale(11.0f, u);
    int is_game = !(strcmp(it->kind, "update") == 0 ||
                    strcmp(it->id, "update") == 0);

    if (is_game && err[0])
        err = store_model_error_text(err);
    switch (it->state) {
    case SHELL_DOWNLOAD_ACTIVE:
        snprintf(line, sizeof(line), "%s  %d%%",
                 strcmp(it->step, "install") == 0 ? "Installing"
                                                  : "Downloading",
                 it->percent);
        break;
    case SHELL_DOWNLOAD_QUEUED:
        snprintf(line, sizeof(line), "Queued");
        break;
    case SHELL_DOWNLOAD_PAUSED:
        snprintf(line, sizeof(line), "Paused (interrupted)");
        break;
    case SHELL_DOWNLOAD_COMPLETED:
        snprintf(line, sizeof(line), "Installed");
        break;
    case SHELL_DOWNLOAD_FAILED:
        snprintf(line, sizeof(line), "Failed: %s",
                 err[0] ? err : "error");
        break;
    case SHELL_DOWNLOAD_STOPPED:
        snprintf(line, sizeof(line), "Stopped");
        break;
    default:
        snprintf(line, sizeof(line), "Idle");
        break;
    }
    render_draw_text_face_clipped(RENDER_FONT_MONO, line, x, y,
                                  scale, w,
                                  it->state == SHELL_DOWNLOAD_FAILED
                                      ? 1.0f : XMB_PRIMARY_R,
                                  it->state == SHELL_DOWNLOAD_FAILED
                                      ? 0.5f : XMB_PRIMARY_G,
                                  it->state == SHELL_DOWNLOAD_FAILED
                                      ? 0.5f : XMB_PRIMARY_B,
                                  0.95f);
}

void
screen_store_downloads_draw(struct playos_shell *s)
{
    struct shell_store_downloads_state *st = &s->store_downloads;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    int total = shell_downloads_count(&s->downloads);
    int vis;
    char line[200];

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_DOWNLOADS),
                          safe_x, safe_y + 76.0f * u,
                          xmb_font_scale(34.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    snprintf(line, sizeof(line), "%d item%s  •  global queue",
             total, total == 1 ? "" : "s");
    render_draw_text_face(RENDER_FONT_BODY, line, safe_x,
                          safe_y + 76.0f * u + 46.0f * u,
                          xmb_font_scale(14.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    vis = dl_visible_rows(s);
    if (total <= 0) {
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_NO_DOWNLOADS),
                              safe_x, (XMB_SAFE_Y + SDL_LIST_TOP + 20.0f) * u,
                              xmb_font_scale(22.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_GAMES_YOU_DOWNLOAD_OR_UPDATE_FROM_THE_STORE_APPE),
                              safe_x, (XMB_SAFE_Y + SDL_LIST_TOP + 62.0f) * u,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }
    for (int slot = 0; slot < vis; slot++) {
        int idx = st->top + slot;
        const struct shell_download_item *it;
        float x, y, rw, rh, pad = 18.0f * u;
        int focused;
        char sz[32];
        if (idx >= total)
            break;
        it = shell_downloads_at(&s->downloads, idx);
        if (!it)
            continue;
        dl_row_rect(s, slot, &x, &y, &rw, &rh);
        focused = (idx == st->cursor && !s->topbar_focus);
        store_ui_panel(x, y, rw, rh, 18.0f * u, u, focused);
        render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                      it->title[0] ? it->title : it->id,
                                      x + pad, y + 12.0f * u,
                                      xmb_font_scale(18.0f, u),
                                      rw - pad * 2.0f - 180.0f * u,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B, 1.0f);
        store_model_format_size((uint64_t)(it->size_bytes > 0
                                           ? it->size_bytes : 0),
                                sz, sizeof(sz));
        snprintf(line, sizeof(line), "%s  •  %s", it->subtitle, sz);
        render_draw_text_face_clipped(RENDER_FONT_BODY, line,
                                      x + pad, y + 40.0f * u,
                                      xmb_font_scale(12.0f, u),
                                      rw - pad * 2.0f - 180.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        dl_draw_status(it, x + pad, y + 66.0f * u,
                       rw - pad * 2.0f - 180.0f * u, u);
        if (it->state == SHELL_DOWNLOAD_ACTIVE) {
            store_ui_progress(x + rw - pad - 156.0f * u,
                              y + rh * 0.5f - 4.0f * u,
                              140.0f * u, 8.0f * u, it->percent, u);
        } else {
            const char *kind = strcmp(it->kind, "update") == 0
                                   ? "SYSTEM" : "STORE";
            store_ui_badge(x + rw - pad - 110.0f * u,
                           y + 18.0f * u, kind, u,
                           XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.9f);
        }
    }

    if (st->actions && total > 0) {
        const struct shell_download_item *it =
            shell_downloads_at(&s->downloads, st->cursor);
        enum shell_dl_action ids[4];
        const char *labels[4];
        int n = dl_item_actions(it, ids, labels);
        if (n > 0) {
            float ay = (float)s->output_height -
                       (XMB_SAFE_Y + 112.0f) * u;
            snprintf(line, sizeof(line), "Actions — %s",
                     it ? (it->title[0] ? it->title : it->id) : "");
            render_draw_text_face_clipped(RENDER_FONT_MONO, line,
                                          safe_x, ay - 24.0f * u,
                                          xmb_font_scale(10.0f, u),
                                          w - 2.0f * safe_x,
                                          XMB_OUTLINE_R, XMB_OUTLINE_G,
                                          XMB_OUTLINE_B, 0.9f);
            for (int i = 0; i < n; i++) {
                float x, y, cw, ch;
                int sel = (i == st->action);
                dl_action_chip_rect(s, i, n, &x, &y, &cw, &ch);
                store_ui_panel(x, y, cw, ch, 16.0f * u, u, sel);
                render_draw_text_face(RENDER_FONT_BODY_MEDIUM, labels[i],
                                      x + 18.0f * u,
                                      y + (ch - (float)render_font_size(
                                          xmb_font_scale(14.0f, u))) * 0.5f,
                                      xmb_font_scale(14.0f, u),
                                      sel ? XMB_FOCUS_R : XMB_ON_SURF_R,
                                      sel ? XMB_FOCUS_G : XMB_ON_SURF_G,
                                      sel ? XMB_FOCUS_B : XMB_ON_SURF_B,
                                      1.0f);
            }
        }
    }
    store_ui_hints(s, u, h - safe_y - 26.0f * u,
                   shell_str(SHELL_STR_A_ACTIONS_B_BACK_X_CLEAR_COMPLETED));
}

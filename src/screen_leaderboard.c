/**
 * screen_leaderboard.c — per-game PlayOSUniverse Leaderboards (Sprint 113)
 *
 * OpenXMB screen: manifest boards, top-N + personal rank when linked/online,
 * local best when offline/unlinked, board selector (Left/Right), refresh on
 * the shared worker, and a link CTA to SCREEN_ACCOUNT. Never blocks the
 * render thread; local data renders immediately on enter.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "cloud_data.h"
#include "cloud_models.h"
#include "cloud_worker.h"

#include "playos/playos_account.h"
#include "playos/playos_cloud.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *lb_profile(const struct playos_shell *s)
{
    return (s && s->profile_id[0]) ? s->profile_id : "default";
}

static int lb_linked(const struct playos_shell *s)
{
    int st = PLAYOS_ACCOUNT_STATE_UNLINKED;
    char name[64];
    if (!s->profile_signed_in || strcmp(lb_profile(s), "guest") == 0)
        return 0;
    if (playos_account_link_state(lb_profile(s), &st, name,
                                  sizeof(name)) != 0)
        return 0;
    return st == PLAYOS_ACCOUNT_STATE_LINKED;
}

static void lb_set_status(struct shell_leaderboard_state *l, int linked,
                          int offline, int refreshing, int error)
{
    l->linked = linked;
    l->offline = offline;
    l->refreshing = refreshing;
    l->error = error;
    cloud_status_label(linked, offline, refreshing, error,
                       l->status, sizeof(l->status));
}

static const struct cloud_local_board *
lb_local_for(const struct shell_leaderboard_state *l, const char *board_id)
{
    for (int i = 0; i < l->nlocal; i++)
        if (strcmp(l->local[i].id, board_id) == 0) return &l->local[i];
    return NULL;
}

static void lb_queue_refresh(struct playos_shell *s)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    if (l->game_index < 0 || l->game_index >= s->game_count) {
        lb_set_status(l, 0, 0, 0, 0);
        return;
    }
    l->linked = lb_linked(s);
    l->have_view = 0;
    if (!l->linked) {
        lb_set_status(l, 0, 0, 0, 0);
        return;
    }
    if (l->nboards <= 0 || l->board_index < 0 ||
        l->board_index >= l->nboards) {
        lb_set_status(l, 1, 0, 0, 0);
        return;
    }
    struct cloud_worker *w = shell_cloud_worker(s);
    if (!w) {
        lb_set_status(l, 1, 1, 0, 1);
        return;
    }
    const char *gid = s->game_ids[l->game_index];
    const char *bid = l->boards[l->board_index].id;
    struct cloud_request req;
    memset(&req, 0, sizeof(req));
    req.generation = ++s->cloud_generation;
    snprintf(req.profile, sizeof(req.profile), "%s", lb_profile(s));
    snprintf(req.service, sizeof(req.service), "leaderboards");
    snprintf(req.title, sizeof(req.title), "%s", gid);
    snprintf(req.path, sizeof(req.path),
             "/api/v1/leaderboards/%s/%s?limit=%d&around=1",
             gid, bid, CLOUD_MAX_ROWS);
    l->generation = req.generation;
    if (cloud_worker_submit(w, &req) == 0)
        lb_set_status(l, 1, 0, 1, 0);
    else
        lb_set_status(l, 1, 1, 0, 1);
}

static void lb_load(struct playos_shell *s)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    l->nboards = 0;
    l->nlocal = 0;
    l->board_index = 0;
    l->cursor = 0;
    l->scroll = 0;
    l->have_view = 0;
    l->message[0] = '\0';
    memset(&l->view, 0, sizeof(l->view));
    if (l->game_index < 0 || l->game_index >= s->game_count) return;

    struct cloud_game_data data;
    const char *gid = s->game_ids[l->game_index];
    if (cloud_data_load_game(lb_profile(s), gid, &data) != 0) {
        strcpy(l->message, "Could not read game data");
        return;
    }
    l->nboards = data.manifest.nboards;
    memcpy(l->boards, data.manifest.boards, sizeof(l->boards));
    l->nlocal = data.nboards;
    memcpy(l->local, data.boards, sizeof(l->local));
    lb_queue_refresh(s);
}

void
screen_leaderboard_enter(struct playos_shell *s)
{
    shell_leaderboard_state_reset(&s->leaderboard);
    s->leaderboard.game_index = s->selected_game_index;
    s->leaderboard.generation = ++s->cloud_generation;
    lb_load(s);
}

bool
screen_leaderboard_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_leaderboard_busy(const struct playos_shell *s)
{
    return s && s->leaderboard.refreshing;
}

static void
lb_poll_result(struct playos_shell *s)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    struct cloud_worker *w = shell_cloud_worker(s);
    struct cloud_result res;
    if (!w) return;
    if (!cloud_worker_poll(w, &res))
        return;
    if (res.generation != l->generation) {
        free(res.json);
        return;
    }
    if (res.rc == 0 && res.json) {
        struct cloud_leader_view view;
        memset(&view, 0, sizeof(view));
        if (l->nboards > 0 && l->board_index < l->nboards)
            snprintf(view.board_id, sizeof(view.board_id), "%s",
                     l->boards[l->board_index].id);
        (void)cloud_parse_leaderboard_response(res.json, &view);
        l->view = view;
        l->have_view = 1;
        lb_set_status(l, 1, 0, 0, 0);
    } else {
        lb_set_status(l, l->linked, 1, 0, 1);
    }
    free(res.json);
}

static void
lb_switch_board(struct playos_shell *s, int delta)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    if (l->nboards <= 1) return;
    l->board_index = (l->board_index + delta + l->nboards) % l->nboards;
    l->cursor = 0;
    l->scroll = 0;
    l->have_view = 0;
    memset(&l->view, 0, sizeof(l->view));
    lb_queue_refresh(s);
    shell_ui_tone_play(s, SHELL_TONE_MOVE);
}

void
screen_leaderboard_update(struct playos_shell *s)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    if (s->is_suspended) return;
    lb_poll_result(s);

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        if (s->previous_screen == SCREEN_GAME_DETAIL)
            shell_switch_screen(s, SCREEN_GAME_DETAIL);
        else
            shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        lb_switch_board(s, -1);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        lb_switch_board(s, 1);
        return;
    }
    int rows = l->have_view ? l->view.nrows : 0;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (l->cursor > 0) l->cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (l->cursor + 1 < rows) l->cursor++;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        lb_queue_refresh(s);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        if (!l->linked) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_switch_screen(s, SCREEN_ACCOUNT);
        }
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static void
lb_panel(float x, float y, float w, float h, float u, int focused)
{
    float radius = 16.0f * u;
    render_draw_rect_rounded(x, y, w, h, radius,
                             focused ? XMB_SURF_CONT_R : XMB_SURF_LOW_R,
                             focused ? XMB_SURF_CONT_G : XMB_SURF_LOW_G,
                             focused ? XMB_SURF_CONT_B : XMB_SURF_LOW_B,
                             focused ? 0.90f : 0.78f);
    render_draw_rect_rounded_lines(x, y, w, h, radius, 1.0f * u,
                                   focused ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                   focused ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                   focused ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                   focused ? 0.95f : 0.72f);
    if (focused)
        xmb_draw_selection_backfill(x + 2.0f * u, y + 2.0f * u,
                                    w - 4.0f * u, h - 4.0f * u, radius, u);
}

static void
lb_key_label(const char *key, const char *label, float x, float y, float u)
{
    float ks = xmb_font_scale(12.0f, u);
    float ls = xmb_font_scale(13.0f, u);
    float kw = render_text_width_face(RENDER_FONT_MONO, key, ks);
    render_draw_rect_rounded(x, y - 2.0f * u, kw + 14.0f * u,
                             (float)render_font_size(ks) + 8.0f * u,
                             ((float)render_font_size(ks) + 8.0f * u) * 0.5f,
                             XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.16f);
    render_draw_text_face(RENDER_FONT_MONO, key, x + 7.0f * u, y, ks,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.98f);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          x + kw + 22.0f * u, y, ls,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
}

void
screen_leaderboard_draw(struct playos_shell *s)
{
    struct shell_leaderboard_state *l = &s->leaderboard;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    if (w <= 0 || h <= 0) return;
    float u = h / 720.0f;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);

    const char *gname = "(no game)";
    if (l->game_index >= 0 && l->game_index < s->game_count)
        gname = s->game_names[l->game_index][0]
              ? s->game_names[l->game_index] : s->game_ids[l->game_index];

    float header_y = safe_y + 66.0f * u;
    float title_scale = xmb_font_scale(34.0f, u);
    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_LEADERBOARDS), safe_x,
                          header_y, title_scale, XMB_ON_SURF_R,
                          XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    float px = (float)render_font_size(title_scale);
    render_draw_text_face(RENDER_FONT_BODY, gname, safe_x,
                          header_y + px + 4.0f * u,
                          xmb_font_scale(14.0f, u), XMB_ON_SURF_VAR_R,
                          XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.92f);

    float badge_s = xmb_font_scale(12.0f, u);
    float badge_w = render_text_width_face(RENDER_FONT_MONO, l->status, badge_s);
    render_draw_text_face(RENDER_FONT_MONO, l->status, w - safe_x - badge_w,
                          header_y + (px - (float)render_font_size(badge_s)) * 0.72f,
                          badge_s,
                          l->error ? XMB_ON_SURF_VAR_R : XMB_PRIMARY_R,
                          l->error ? XMB_ON_SURF_VAR_G : XMB_PRIMARY_G,
                          l->error ? XMB_ON_SURF_VAR_B : XMB_PRIMARY_B, 0.95f);

    float content_top = header_y + px + 34.0f * u;
    float avail_h = h - safe_y - 54.0f * u - content_top;
    if (avail_h < 200.0f * u) avail_h = 200.0f * u;

    if (l->nboards == 0) {
        lb_panel(safe_x, content_top, w - 2.0f * safe_x, 120.0f * u, u, 0);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_NO_LEADERBOARDS),
                              safe_x + 22.0f * u, content_top + 24.0f * u,
                              xmb_font_scale(20.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY,
                              l->message[0] ? l->message
                              : shell_str(SHELL_STR_THIS_GAME_DOES_NOT_DEFINE_ANY_LEADERBOARDS),
                              safe_x + 22.0f * u, content_top + 64.0f * u,
                              xmb_font_scale(13.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.9f);
    } else {
        const struct cloud_board_def *board =
            &l->boards[l->board_index >= 0 && l->board_index < l->nboards
                       ? l->board_index : 0];
        char selector[192];
        snprintf(selector, sizeof(selector), "< %s >", board->name);
        float fs = xmb_font_scale(20.0f, u);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, selector,
                              safe_x, content_top, fs, XMB_FOCUS_R,
                              XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
        char sub[192];
        snprintf(sub, sizeof(sub), "%s  -  %s wins%s%s%.0s",
                 board->score_type[0] ? board->score_type : "score",
                 board->lower ? "lower" : "higher",
                 board->unit[0] ? "  -  " : "",
                 board->unit[0] ? board->unit : "",
                 "");
        float ss = xmb_font_scale(13.0f, u);
        float sw = render_text_width_face(RENDER_FONT_MONO, sub, ss);
        render_draw_text_face(RENDER_FONT_MONO, sub, w - safe_x - sw,
                              content_top + 6.0f * u, ss,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.88f);

        float top = content_top + 42.0f * u;
        float h_avail = avail_h - 42.0f * u;
        float gap = 18.0f * u;
        float left_w = (w - 2.0f * safe_x) * 0.58f;
        float right_w = (w - 2.0f * safe_x) - left_w - gap;

        if (l->have_view) {
            float row_h = 46.0f * u;
            float pitch = row_h + 6.0f * u;
            int visible = (int)(h_avail / pitch);
            if (visible < 1) visible = 1;
            if (l->cursor >= l->view.nrows)
                l->cursor = l->view.nrows > 0 ? l->view.nrows - 1 : 0;
            if (l->cursor < l->scroll) l->scroll = l->cursor;
            if (l->cursor >= l->scroll + visible)
                l->scroll = l->cursor - visible + 1;

            if (l->view.nrows == 0) {
                lb_panel(safe_x, top, left_w, 100.0f * u, u, 0);
                render_draw_text_face(RENDER_FONT_BODY,
                                      shell_str(SHELL_STR_NO_SCORES_YET_BE_THE_FIRST),
                                      safe_x + 20.0f * u, top + 38.0f * u,
                                      xmb_font_scale(14.0f, u),
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
            }
            for (int i = 0; i < visible && l->scroll + i < l->view.nrows; i++) {
                int idx = l->scroll + i;
                const struct cloud_leader_row *r = &l->view.rows[idx];
                float y = top + (float)i * pitch;
                int focused = idx == l->cursor;
                lb_panel(safe_x, y, left_w, row_h, u, focused || r->is_me);
                float pad = 16.0f * u;
                float cy = y + row_h * 0.5f;
                char rank[24];
                snprintf(rank, sizeof(rank), "#%d", r->rank);
                render_draw_text_face(RENDER_FONT_MONO, rank,
                                      safe_x + pad, cy - 8.0f * u,
                                      xmb_font_scale(14.0f, u),
                                      r->is_me ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R,
                                      r->is_me ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G,
                                      r->is_me ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B,
                                      0.95f);
                render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM,
                                              r->player,
                                              safe_x + pad + 52.0f * u,
                                              cy - 8.0f * u,
                                              xmb_font_scale(15.0f, u),
                                              left_w - pad * 3.0f - 170.0f * u,
                                              XMB_ON_SURF_R, XMB_ON_SURF_G,
                                              XMB_ON_SURF_B, 1.0f);
                char score[64];
                cloud_format_score(r->score, board, score, sizeof(score));
                float scs = xmb_font_scale(14.0f, u);
                float scw = render_text_width_face(RENDER_FONT_MONO, score, scs);
                render_draw_text_face(RENDER_FONT_MONO, score,
                                      safe_x + left_w - pad - scw,
                                      cy - 8.0f * u, scs,
                                      r->is_me ? XMB_PRIMARY_R : XMB_ON_SURF_R,
                                      r->is_me ? XMB_PRIMARY_G : XMB_ON_SURF_G,
                                      r->is_me ? XMB_PRIMARY_B : XMB_ON_SURF_B,
                                      0.98f);
            }
        } else {
            /* Local/unlinked/offline state: show local best card. */
            lb_panel(safe_x, top, left_w, 140.0f * u, u, 1);
            float pad = 22.0f * u;
            const char *label = !l->linked ? "Local best - account not linked"
                                           : "Local best - waiting for cloud";
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                                  safe_x + pad, top + 24.0f * u,
                                  xmb_font_scale(14.0f, u),
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.92f);
            const struct cloud_local_board *lb =
                lb_local_for(l, board->id);
            if (lb && lb->has_best) {
                char sb[64];
                cloud_format_score(lb->best, board, sb, sizeof(sb));
                render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, sb,
                                      safe_x + pad, top + 58.0f * u,
                                      xmb_font_scale(34.0f, u),
                                      XMB_PRIMARY_R, XMB_PRIMARY_G,
                                      XMB_PRIMARY_B, 1.0f);
                if (lb->pending)
                    render_draw_text_face(RENDER_FONT_MONO,
                                          shell_str(SHELL_STR_PENDING_SYNC),
                                          safe_x + pad, top + 108.0f * u,
                                          xmb_font_scale(12.0f, u),
                                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.85f);
            } else {
                render_draw_text_face(RENDER_FONT_BODY,
                                      shell_str(SHELL_STR_NO_LOCAL_SCORE_RECORDED_YET),
                                      safe_x + pad, top + 66.0f * u,
                                      xmb_font_scale(13.0f, u),
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.85f);
            }
        }

        /* Right panel: board / personal rank summary. */
        lb_panel(safe_x + left_w + gap, top, right_w, h_avail, u, 0);
        float rp = 22.0f * u;
        float ry = top + rp;
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, board->name,
                              safe_x + left_w + gap + rp, ry,
                              xmb_font_scale(20.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        ry += 32.0f * u;
        if (board->description[0]) {
            render_draw_text_face_clipped(RENDER_FONT_BODY, board->description,
                                          safe_x + left_w + gap + rp, ry,
                                          xmb_font_scale(13.0f, u),
                                          right_w - rp * 2.0f,
                                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.92f);
            ry += 42.0f * u;
        }
        if (l->have_view && l->view.has_me) {
            char me[96], sc[64];
            cloud_format_score(l->view.me_score, board, sc, sizeof(sc));
            snprintf(me, sizeof(me), "Your rank: #%d", l->view.me_rank);
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM, me,
                                  safe_x + left_w + gap + rp, ry,
                                  xmb_font_scale(16.0f, u),
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.98f);
            ry += 24.0f * u;
            render_draw_text_face(RENDER_FONT_MONO, sc,
                                  safe_x + left_w + gap + rp, ry,
                                  xmb_font_scale(24.0f, u),
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
            ry += 40.0f * u;
        }
        if (l->have_view) {
            char tot[64];
            snprintf(tot, sizeof(tot), "%d players", l->view.total);
            render_draw_text_face(RENDER_FONT_MONO, tot,
                                  safe_x + left_w + gap + rp, ry,
                                  xmb_font_scale(12.0f, u),
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.85f);
        }
        if (!l->linked) {
            render_draw_text_face(RENDER_FONT_BODY,
                                  shell_str(SHELL_STR_LINK_YOUR_ACCOUNT_TO_SYNC_SCORES_AND_SEE_THE_GLO),
                                  safe_x + left_w + gap + rp,
                                  top + h_avail - 78.0f * u,
                                  xmb_font_scale(12.5f, u),
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.85f);
        }
    }

    float fy = h - safe_y - 6.0f * u;
    float fx = safe_x;
    lb_key_label("A", "Details", fx, fy, u);
    fx += 132.0f * u;
    lb_key_label("B", "Back", fx, fy, u);
    fx += 98.0f * u;
    lb_key_label("X", "Refresh", fx, fy, u);
    fx += 130.0f * u;
    if (!l->linked)
        lb_key_label("Y", "Link account", fx, fy, u);
    fx += 200.0f * u;
    lb_key_label("< >", "Board", fx, fy, u);
}

/**
 * screen_trophies.c — PlayOSUniverse Trophies (Sprint 113)
 *
 * OpenXMB trophies screen: per-game definitions with unlocked/locked/hidden
 * masking, progress and points from local saves files immediately; cloud
 * refresh runs on the shared worker and merges on a later frame. Unlinked and
 * offline states stay usable with a link CTA to SCREEN_ACCOUNT.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "cloud_data.h"
#include "cloud_models.h"
#include "cloud_seen.h"
#include "cloud_worker.h"

#include "playos/playos_account.h"
#include "playos/playos_cloud.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *trophy_profile(const struct playos_shell *s)
{
    return (s && s->profile_id[0]) ? s->profile_id : "default";
}

static int trophy_linked(const struct playos_shell *s)
{
    int st = PLAYOS_ACCOUNT_STATE_UNLINKED;
    char name[64];
    if (!s->profile_signed_in || strcmp(trophy_profile(s), "guest") == 0)
        return 0;
    if (playos_account_link_state(trophy_profile(s), &st, name,
                                  sizeof(name)) != 0)
        return 0;
    return st == PLAYOS_ACCOUNT_STATE_LINKED;
}

static const char *trophy_game_id(const struct playos_shell *s)
{
    int idx = s->trophies.scope_game;
    if (idx < 0 || idx >= s->game_count) return NULL;
    return s->game_ids[idx];
}

static void trophy_set_status(struct shell_trophy_state *t, int linked,
                              int offline, int refreshing, int error)
{
    t->linked = linked;
    t->offline = offline;
    t->refreshing = refreshing;
    t->error = error;
    cloud_status_label(linked, offline, refreshing, error,
                       t->status, sizeof(t->status));
}

static void trophy_load_summaries(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    struct cloud_game_summary sums[64];
    int n = cloud_data_load_summaries(trophy_profile(s),
                                      (const char (*)[128])s->game_ids,
                                      s->game_count, sums, 64);
    t->summary_count = 0;
    t->unlocked_count = 0;
    t->points_total = 0;
    t->points_earned = 0;
    for (int i = 0; i < s->game_count && t->summary_count < 64; i++) {
        struct cloud_game_data data;
        if (cloud_data_load_game(trophy_profile(s), s->game_ids[i], &data) != 0)
            continue;
        if (data.summary.total == 0 && data.summary.boards == 0)
            continue;
        int k = t->summary_count++;
        snprintf(t->summary_names[k], sizeof(t->summary_names[k]), "%s",
                 s->game_names[i][0] ? s->game_names[i] : s->game_ids[i]);
        t->summaries[k] = data.summary;
        t->unlocked_count += data.summary.unlocked;
        t->points_total += data.summary.total; /* count proxy; detail per game */
    }
    (void)n;
}

static void trophy_apply_unlock_markers(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    const char *gid = trophy_game_id(s);
    t->new_count = 0;
    if (!gid) return;
    struct cloud_seen_state seen;
    (void)cloud_seen_load(trophy_profile(s), &seen);
    struct cloud_trophy_model m;
    memset(&m, 0, sizeof(m));
    m.count = t->count;
    memcpy(m.items, t->items, sizeof(m.items));
    char fresh[64][CLOUD_SEEN_ID_LEN];
    int n = cloud_new_unlocks(&m, (const char (*)[96])seen.ids, seen.count,
                              fresh, 64);
    for (int i = 0; i < n && t->new_count < 64; i++) {
        snprintf(t->new_ids[t->new_count++], 65, "%.64s", fresh[i]);
        cloud_seen_add(&seen, fresh[i]);
        const struct cloud_ach_item *it = cloud_find_trophy(&m, fresh[i]);
        char name[96] = {0}, desc[128] = {0};
        cloud_mask_text(it, name, sizeof(name), desc, sizeof(desc));
        char msg[160];
        snprintf(msg, sizeof(msg), "Trophy unlocked: %s", name);
        shell_toast_push(s, msg, 3.0);
    }
    if (n > 0)
        (void)cloud_seen_save(trophy_profile(s), &seen);
}

static void trophy_queue_refresh(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    const char *gid = trophy_game_id(s);
    t->linked = trophy_linked(s);
    if (!gid) {
        trophy_set_status(t, t->linked, 0, 0, 0);
        return;
    }
    if (!t->linked) {
        trophy_set_status(t, 0, 0, 0, 0);
        return;
    }
    struct cloud_worker *w = shell_cloud_worker(s);
    if (!w) {
        trophy_set_status(t, 1, 1, 0, 1);
        return;
    }
    struct cloud_request req;
    memset(&req, 0, sizeof(req));
    req.generation = ++s->cloud_generation;
    snprintf(req.profile, sizeof(req.profile), "%s", trophy_profile(s));
    snprintf(req.service, sizeof(req.service), "achievements");
    snprintf(req.title, sizeof(req.title), "%s", gid);
    snprintf(req.path, sizeof(req.path), "/api/v1/achievements/%s", gid);
    t->generation = req.generation;
    if (cloud_worker_submit(w, &req) == 0)
        trophy_set_status(t, 1, 0, 1, 0);
    else
        trophy_set_status(t, 1, 1, 0, 1);
}

static void trophy_load_scope(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    t->count = 0;
    t->cursor = 0;
    t->scroll = 0;
    t->unlocked_count = 0;
    t->points_total = 0;
    t->points_earned = 0;
    t->summary_count = 0;
    t->new_count = 0;
    t->message[0] = '\0';
    if (t->scope_game < 0) {
        trophy_load_summaries(s);
        t->linked = trophy_linked(s);
        trophy_set_status(t, t->linked, 0, 0, 0);
        return;
    }
    if (t->scope_game >= s->game_count) {
        t->scope_game = -1;
        trophy_load_summaries(s);
        return;
    }
    struct cloud_game_data data;
    const char *gid = s->game_ids[t->scope_game];
    if (cloud_data_load_game(trophy_profile(s), gid, &data) != 0) {
        strcpy(t->message, "Could not read game data");
        trophy_set_status(t, 0, 1, 0, 0);
        return;
    }
    t->count = data.trophies.count;
    memcpy(t->items, data.trophies.items, sizeof(t->items));
    t->unlocked_count = data.trophies.unlocked_count;
    t->points_total = data.trophies.points_total;
    t->points_earned = data.trophies.points_earned;
    trophy_apply_unlock_markers(s);
    trophy_queue_refresh(s);
}

void
screen_trophies_enter(struct playos_shell *s)
{
    shell_trophy_state_reset(&s->trophies);
    struct shell_trophy_state *t = &s->trophies;

    if (s->previous_screen == SCREEN_GAME_DETAIL) {
        t->scope_game = s->selected_game_index;
    } else if (s->trophies_scope_valid) {
        t->scope_game = s->trophies_scope_request;
        s->trophies_scope_valid = 0;
    } else {
        t->scope_game = -1;
    }
    if (t->scope_game >= s->game_count)
        t->scope_game = -1;

    /* A fresh enter never reuses an earlier request's generation. */
    t->generation = ++s->cloud_generation;

    if (t->scope_game < 0 && s->game_count > 0) {
        /* Default to the first game that actually defines achievements. */
        for (int i = 0; i < s->game_count; i++) {
            struct cloud_game_data data;
            if (cloud_data_load_game(trophy_profile(s), s->game_ids[i], &data) == 0 &&
                data.manifest.nach > 0) {
                t->scope_game = i;
                break;
            }
        }
    }
    trophy_load_scope(s);
}

bool
screen_trophies_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_trophies_busy(const struct playos_shell *s)
{
    return s && s->trophies.refreshing;
}

static void
trophy_change_scope(struct playos_shell *s, int delta)
{
    struct shell_trophy_state *t = &s->trophies;
    int count = s->game_count + 1; /* -1 (all) + games */
    int pos = t->scope_game + 1;   /* 0 = all */
    if (count <= 0) return;
    pos = (pos + delta + count) % count;
    t->scope_game = pos - 1;
    trophy_load_scope(s);
    shell_ui_tone_play(s, SHELL_TONE_MOVE);
}

static void
trophy_poll_result(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    struct cloud_worker *w = shell_cloud_worker(s);
    struct cloud_result res;
    if (!w) return;
    if (!cloud_worker_poll(w, &res))
        return;
    if (res.generation != t->generation) {
        free(res.json);
        return;
    }
    if (res.rc == 0 && res.json) {
        struct cloud_trophy_model m;
        memset(&m, 0, sizeof(m));
        m.count = t->count;
        memcpy(m.items, t->items, sizeof(m.items));
        m.unlocked_count = t->unlocked_count;
        m.points_total = t->points_total;
        m.points_earned = t->points_earned;
        (void)cloud_parse_achievement_list(res.json, &m);
        t->count = m.count;
        memcpy(t->items, m.items, sizeof(t->items));
        t->unlocked_count = m.unlocked_count;
        t->points_total = m.points_total;
        t->points_earned = m.points_earned;
        trophy_set_status(t, 1, 0, 0, 0);
    } else {
        trophy_set_status(t, t->linked, 1, 0, 1);
    }
    free(res.json);
}

void
screen_trophies_update(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    if (s->is_suspended) return;
    trophy_poll_result(s);

    int items = t->scope_game < 0 ? t->summary_count : t->count;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        if (s->previous_screen == SCREEN_GAME_DETAIL)
            shell_switch_screen(s, SCREEN_GAME_DETAIL);
        else
            shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        trophy_change_scope(s, -1);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        trophy_change_scope(s, 1);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (t->cursor > 0) t->cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (t->cursor + 1 < items) t->cursor++;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        if (t->scope_game < 0 && t->cursor >= 0 && t->cursor < t->summary_count) {
            int idx = 0;
            /* Map summary row back to the game index. */
            for (int i = 0; i < s->game_count && idx <= t->cursor; i++) {
                struct cloud_game_data d;
                if (cloud_data_load_game(trophy_profile(s), s->game_ids[i], &d) != 0)
                    continue;
                if (d.summary.total == 0 && d.summary.boards == 0) continue;
                if (idx == t->cursor) {
                    t->scope_game = i;
                    trophy_load_scope(s);
                    return;
                }
                idx++;
            }
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        trophy_queue_refresh(s);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        if (!t->linked) {
            s->trophies_scope_request = t->scope_game;
            s->trophies_scope_valid = 1;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_switch_screen(s, SCREEN_ACCOUNT);
        }
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static void
trophy_panel(float x, float y, float w, float h, float u, int focused)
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
trophy_key_label(const char *key, const char *label, float x, float y, float u)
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

static int trophy_is_new(const struct shell_trophy_state *t, const char *id)
{
    for (int i = 0; i < t->new_count; i++)
        if (strcmp(t->new_ids[i], id) == 0) return 1;
    return 0;
}

static void trophy_draw_item_row(struct playos_shell *s, float u,
                                 float x, float y, float w, float row_h,
                                 const struct cloud_ach_item *it, int focused)
{
    char name[128], desc[256];
    cloud_mask_text(it, name, sizeof(name), desc, sizeof(desc));
    trophy_panel(x, y, w, row_h, u, focused);

    float pad = 16.0f * u;
    float cy = y + row_h * 0.5f;
    float dot_r = 9.0f * u;
    int unlocked = it->unlocked;
    float dr = unlocked ? 0.35f : XMB_OUTLINE_R;
    float dg = unlocked ? 0.85f : XMB_OUTLINE_G;
    float db = unlocked ? 0.65f : XMB_OUTLINE_B;
    if (focused)
        xmb_draw_glow(x + pad + dot_r, cy, dot_r * 2.4f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.28f);
    render_draw_circle(x + pad + dot_r, cy, dot_r, dr, dg, db, 0.95f);
    render_draw_circle_lines(x + pad + dot_r, cy, dot_r,
                             XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                             unlocked ? 0.95f : 0.45f);

    float nx = x + pad + dot_r * 2.0f + 14.0f * u;
    float nscale = xmb_font_scale(17.0f, u);
    float dscale = xmb_font_scale(12.0f, u);
    float npx = (float)render_font_size(nscale);
    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, name, nx,
                                  cy - npx * 0.92f, nscale,
                                  w * 0.50f - pad,
                                  focused ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                                  focused ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                                  focused ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                                  1.0f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, desc, nx, cy + 2.0f * u,
                                  dscale, w * 0.50f - pad,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.82f);

    /* progress bar for target achievements */
    if (it->def.target > 0 && !it->unlocked) {
        float bx = nx + w * 0.50f - pad;
        float bw = w * 0.16f;
        float bh = 5.0f * u;
        double frac = cloud_progress_fraction(it);
        render_draw_rect_rounded(bx, cy - bh * 0.5f, bw, bh, bh * 0.5f,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.85f);
        if (frac > 0.0)
            render_draw_rect_rounded(bx, cy - bh * 0.5f, (float)(bw * frac),
                                     bh, bh * 0.5f, XMB_PRIMARY_R,
                                     XMB_PRIMARY_G, XMB_PRIMARY_B, 0.98f);
    }

    if (it->def.points > 0) {
        char pts[32];
        snprintf(pts, sizeof(pts), "%d pts", it->def.points);
        float ps = xmb_font_scale(12.0f, u);
        float pw = render_text_width_face(RENDER_FONT_MONO, pts, ps);
        render_draw_text_face(RENDER_FONT_MONO, pts, x + w - pad - pw, cy - 8.0f * u,
                              ps, unlocked ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R,
                              unlocked ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G,
                              unlocked ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B,
                              0.92f);
    }
    if (trophy_is_new(&s->trophies, it->def.id)) {
        float bs = xmb_font_scale(10.5f, u);
        float bw = render_text_width_face(RENDER_FONT_MONO, "NEW", bs);
        float bx = x + w - pad - bw;
        render_draw_rect_rounded(bx - 8.0f * u, cy - 2.0f * u,
                                 bw + 16.0f * u,
                                 (float)render_font_size(bs) + 8.0f * u,
                                 ((float)render_font_size(bs) + 8.0f * u) * 0.5f,
                                 XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                 XMB_GLOW_CYAN_B, 0.24f);
        render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_NEW), bx, cy, bs,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    }
}

static void trophy_draw_detail(struct playos_shell *s, float u, float x,
                               float y, float w, float h)
{
    struct shell_trophy_state *t = &s->trophies;
    float pad = 22.0f * u;
    float yc = y + pad;
    trophy_panel(x, y, w, h, u, 0);

    if (t->scope_game < 0) {
        float ts = xmb_font_scale(20.0f, u);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, shell_str(SHELL_STR_ALL_GAMES),
                              x + pad, yc, ts, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
        yc += (float)render_font_size(ts) + 10.0f * u;
        char line[160];
        snprintf(line, sizeof(line), "%d games with trophies or leaderboards",
                 t->summary_count);
        render_draw_text_face(RENDER_FONT_BODY, line, x + pad, yc,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        yc += 28.0f * u;
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_USE_LEFT_RIGHT_TO_PICK_A_GAME_OR_A_TO_OPEN_THE_S),
                              x + pad, yc, xmb_font_scale(12.5f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.85f);
        return;
    }

    if (t->count == 0) {
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, shell_str(SHELL_STR_NO_TROPHIES),
                              x + pad, yc, xmb_font_scale(20.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        yc += 34.0f * u;
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_THIS_GAME_DOES_NOT_DEFINE_ANY_ACHIEVEMENTS),
                              x + pad, yc, xmb_font_scale(13.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.9f);
        return;
    }
    if (t->cursor < 0) t->cursor = 0;
    if (t->cursor >= t->count) t->cursor = t->count - 1;
    const struct cloud_ach_item *it = &t->items[t->cursor];
    char name[128], desc[256];
    cloud_mask_text(it, name, sizeof(name), desc, sizeof(desc));

    float ts = xmb_font_scale(24.0f, u);
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, name,
                                  x + pad, yc, ts, w - pad * 2.0f,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
    yc += (float)render_font_size(ts) + 10.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_BODY, desc, x + pad, yc,
                                  xmb_font_scale(14.0f, u), w - pad * 2.0f,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
    yc += 54.0f * u;

    char badges[128];
    if (it->unlocked)
        snprintf(badges, sizeof(badges), "Unlocked%s",
                 it->def.points > 0 ? " - points earned" : "");
    else if (it->def.hidden)
        snprintf(badges, sizeof(badges), "Hidden - unlock to reveal");
    else
        snprintf(badges, sizeof(badges), "Locked");
    render_draw_text_face(RENDER_FONT_MONO, badges, x + pad, yc,
                          xmb_font_scale(12.5f, u),
                          it->unlocked ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R,
                          it->unlocked ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G,
                          it->unlocked ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B,
                          0.95f);
    yc += 26.0f * u;

    if (it->def.target > 0 && !it->unlocked) {
        char pr[96];
        double frac = cloud_progress_fraction(it);
        snprintf(pr, sizeof(pr), "Progress: %.0f / %.0f (%.0f%%)",
                 it->progress, it->def.target, frac * 100.0);
        render_draw_text_face(RENDER_FONT_BODY, pr, x + pad, yc,
                              xmb_font_scale(13.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.92f);
        yc += 22.0f * u;
        float bw = w - pad * 2.0f;
        float bh = 8.0f * u;
        render_draw_rect_rounded(x + pad, yc, bw, bh, bh * 0.5f,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.85f);
        if (frac > 0.0)
            render_draw_rect_rounded(x + pad, yc, (float)(bw * frac), bh,
                                     bh * 0.5f, XMB_PRIMARY_R, XMB_PRIMARY_G,
                                     XMB_PRIMARY_B, 0.98f);
        yc += 24.0f * u;
    }
    if (it->def.points > 0) {
        char pts[64];
        snprintf(pts, sizeof(pts), "Worth %d points", it->def.points);
        render_draw_text_face(RENDER_FONT_BODY, pts, x + pad, yc,
                              xmb_font_scale(13.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.9f);
    }
    if (trophy_is_new(t, it->def.id)) {
        float bs = xmb_font_scale(12.0f, u);
        float bw = render_text_width_face(RENDER_FONT_MONO, "NEW", bs);
        render_draw_rect_rounded(x + w - pad - bw - 16.0f * u,
                                 y + pad - 2.0f * u, bw + 16.0f * u,
                                 (float)render_font_size(bs) + 8.0f * u,
                                 ((float)render_font_size(bs) + 8.0f * u) * 0.5f,
                                 XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                 XMB_GLOW_CYAN_B, 0.24f);
        render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_NEW),
                              x + w - pad - bw, y + pad, bs,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
    }
}

void
screen_trophies_draw(struct playos_shell *s)
{
    struct shell_trophy_state *t = &s->trophies;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    if (w <= 0 || h <= 0) return;
    float u = h / 720.0f;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);

    float header_y = safe_y + 66.0f * u;
    float title_scale = xmb_font_scale(34.0f, u);
    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_SYS_TROPHIES), safe_x, header_y,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);
    float px = (float)render_font_size(title_scale);
    render_draw_text_face(RENDER_FONT_BODY,
                          shell_str(SHELL_STR_PLAYOSUNIVERSE_ACHIEVEMENTS_AND_PROGRESS),
                          safe_x, header_y + px + 4.0f * u,
                          xmb_font_scale(14.0f, u), XMB_ON_SURF_VAR_R,
                          XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.92f);

    float badge_s = xmb_font_scale(12.0f, u);
    float badge_w = render_text_width_face(RENDER_FONT_MONO, t->status, badge_s);
    render_draw_text_face(RENDER_FONT_MONO, t->status,
                          w - safe_x - badge_w,
                          header_y + (px - (float)render_font_size(badge_s)) * 0.72f,
                          badge_s,
                          t->error ? XMB_ON_SURF_VAR_R : XMB_PRIMARY_R,
                          t->error ? XMB_ON_SURF_VAR_G : XMB_PRIMARY_G,
                          t->error ? XMB_ON_SURF_VAR_B : XMB_PRIMARY_B, 0.95f);

    float content_top = header_y + px + 34.0f * u;
    float avail_h = h - safe_y - 54.0f * u - content_top;
    if (avail_h < 200.0f * u) avail_h = 200.0f * u;

    char scope[160];
    if (t->scope_game < 0) {
        snprintf(scope, sizeof(scope), "< All games >");
    } else {
        const char *gn = s->game_names[t->scope_game][0]
                       ? s->game_names[t->scope_game]
                       : s->game_ids[t->scope_game];
        snprintf(scope, sizeof(scope), "< %s >", gn);
    }
    float fs = xmb_font_scale(20.0f, u);
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, scope, safe_x,
                          content_top, fs, XMB_FOCUS_R, XMB_FOCUS_G,
                          XMB_FOCUS_B, 1.0f);
    char totals[160];
    if (t->scope_game < 0)
        snprintf(totals, sizeof(totals), "%d games", t->summary_count);
    else
        snprintf(totals, sizeof(totals), "%d/%d unlocked  -  %d/%d pts",
                 t->unlocked_count, t->count, t->points_earned,
                 t->points_total);
    float ts2 = xmb_font_scale(13.0f, u);
    float tw = render_text_width_face(RENDER_FONT_MONO, totals, ts2);
    render_draw_text_face(RENDER_FONT_MONO, totals, w - safe_x - tw,
                          content_top + 6.0f * u, ts2,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.92f);

    float list_top = content_top + 42.0f * u;
    float list_h = avail_h - 42.0f * u;
    float gap = 18.0f * u;
    float left_w = (w - 2.0f * safe_x) * 0.56f;
    float right_w = (w - 2.0f * safe_x) - left_w - gap;

    if (t->scope_game < 0) {
        int rows = t->summary_count;
        float row_h = 58.0f * u;
        float pitch = row_h + 8.0f * u;
        int visible = (int)(list_h / pitch);
        if (visible < 1) visible = 1;
        if (t->cursor >= rows) t->cursor = rows > 0 ? rows - 1 : 0;
        if (t->cursor < t->scroll) t->scroll = t->cursor;
        if (t->cursor >= t->scroll + visible)
            t->scroll = t->cursor - visible + 1;
        if (rows == 0) {
            float pad = 22.0f * u;
            trophy_panel(safe_x, list_top, left_w, 110.0f * u, u, 0);
            render_draw_text_face(RENDER_FONT_BODY,
                                  shell_str(SHELL_STR_NO_GAMES_WITH_TROPHIES_OR_LEADERBOARDS_YET),
                                  safe_x + pad, list_top + 40.0f * u,
                                  xmb_font_scale(14.0f, u),
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
        }
        for (int i = 0; i < visible && t->scroll + i < rows; i++) {
            int idx = t->scroll + i;
            float y = list_top + (float)i * pitch;
            int focused = idx == t->cursor;
            trophy_panel(safe_x, y, left_w, row_h, u, focused);
            float pad = 16.0f * u;
            float nscale = xmb_font_scale(16.0f, u);
            render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM,
                                          t->summary_names[idx],
                                          safe_x + pad, y + row_h * 0.5f - 18.0f * u,
                                          nscale, left_w * 0.62f,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B, 1.0f);
            char line[96];
            if (t->summaries[idx].total > 0)
                snprintf(line, sizeof(line), "%d/%d trophies  -  %d pts",
                         t->summaries[idx].unlocked, t->summaries[idx].total,
                         t->summaries[idx].points);
            else
                snprintf(line, sizeof(line), "%d leaderboards",
                         t->summaries[idx].boards);
            render_draw_text_face_clipped(RENDER_FONT_BODY, line,
                                          safe_x + pad, y + row_h * 0.5f + 4.0f * u,
                                          xmb_font_scale(12.0f, u),
                                          left_w - pad * 2.0f,
                                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.88f);
        }
    } else if (t->count == 0) {
        float pad = 22.0f * u;
        trophy_panel(safe_x, list_top, left_w, 110.0f * u, u, 0);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_NO_ACHIEVEMENTS_DEFINED_FOR_THIS_GAME),
                              safe_x + pad, list_top + 40.0f * u,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    } else {
        float row_h = 62.0f * u;
        float pitch = row_h + 8.0f * u;
        int visible = (int)(list_h / pitch);
        if (visible < 1) visible = 1;
        if (t->cursor < 0) t->cursor = 0;
        if (t->cursor >= t->count) t->cursor = t->count - 1;
        if (t->cursor < t->scroll) t->scroll = t->cursor;
        if (t->cursor >= t->scroll + visible)
            t->scroll = t->cursor - visible + 1;
        for (int i = 0; i < visible && t->scroll + i < t->count; i++) {
            int idx = t->scroll + i;
            trophy_draw_item_row(s, u, safe_x,
                                 list_top + (float)i * pitch, left_w, row_h,
                                 &t->items[idx], idx == t->cursor);
        }
    }

    trophy_draw_detail(s, u, safe_x + left_w + gap, list_top, right_w,
                       list_h);

    /* inline footer actions (no retired hint bar) */
    float fy = h - safe_y - 6.0f * u;
    float fx = safe_x;
    trophy_key_label("A", t->scope_game < 0 ? "Open" : "Details", fx, fy, u);
    fx += 132.0f * u;
    trophy_key_label("B", "Back", fx, fy, u);
    fx += 98.0f * u;
    trophy_key_label("X", "Refresh", fx, fy, u);
    fx += 130.0f * u;
    if (!t->linked)
        trophy_key_label("Y", "Link account", fx, fy, u);
}

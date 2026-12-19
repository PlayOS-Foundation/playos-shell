/**
 * screen_home.c — OpenXMB Home (PS5) scene (Sprint 60 follow-up)
 *
 * Horizontal game cover-tile launcher with hero details and quick-launch
 * subcards over the PS5 wave/particle background. Real library data only;
 * top-nav Network opens SCREEN_NETWORK and Y Options opens SCREEN_SYSTEM.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "home_model.h"
#include "library_model.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "hud_model.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/statvfs.h>

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#define HOME_TILE_UNSEL   144.0f
#define HOME_TILE_SEL     176.0f
#define HOME_TILE_GAP     16.0f
#define HOME_SUBCARD_MAXW 768.0f
#define HOME_SUBCARD_GAP  16.0f

static float
home_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ── Data helpers ─────────────────────────────────────────────────────── */

static int
home_item_count(const struct playos_shell *s)
{
    return home_model_tile_count(s->home.count);
}

static int
home_item_kind(const struct shell_home_state *st, int idx)
{
    return home_model_tile_kind(st->count, idx);
}

static int
home_item_game(const struct playos_shell *s, int idx)
{
    (void)s;
    return home_model_tile_game(s->home.list, s->home.count, idx);
}

static void
home_rebuild_list(struct playos_shell *s, int keep_id)
{
    char want[128] = {0};
    int prev_kind = home_item_kind(&s->home, s->home.tile);
    int was_store = (s->home.tile == 0);
    int was_lib = (s->home.count > 0 && s->home.tile == s->home.count + 1);
    int order[64];
    int order_count = 0;
    struct home_recent_input in;

    if (keep_id && prev_kind == 1) {
        int gi = home_item_game(s, s->home.tile);
        if (gi >= 0 && gi < s->game_count)
            snprintf(want, sizeof(want), "%s", s->game_ids[gi]);
    }
    for (int i = 0; i < s->library.count && order_count < 64; i++) {
        if (s->library.rows[i].group != LIB_GROUP_ALL)
            continue;
        if (s->library.rows[i].game < 0)
            continue;
        order[order_count++] = s->library.rows[i].game;
    }
    if (order_count == 0 && s->game_count > 0 && !s->library.filter[0]) {
        for (int i = 0; i < s->game_count && order_count < 64; i++)
            order[order_count++] = i;
    }
    memset(&in, 0, sizeof(in));
    in.order = order;
    in.order_count = order_count;
    in.last_epochs = s->game_last_epochs;
    in.filter_active = s->library.filter[0] != '\0';
    s->home.count = home_model_recent(&in, s->home.list, 64);

    if (!keep_id) {
        s->home.tile = s->home.count > 0 ? 1 : 0;
        s->home.tile_pos = (float)s->home.tile;
        return;
    }
    if (want[0]) {
        for (int i = 0; i < s->home.count; i++) {
            if (s->game_ids[s->home.list[i]][0] &&
                strcmp(s->game_ids[s->home.list[i]], want) == 0) {
                s->home.tile = i + 1;
                return;
            }
        }
    }
    if (was_store) {
        s->home.tile = 0;
    } else if (was_lib) {
        s->home.tile = s->home.count + 1;
    } else {
        s->home.tile = s->home.count > 0 ? 1 : 0;
    }
    if (s->home.tile < 0)
        s->home.tile = 0;
    if (s->home.tile > s->home.count + 1)
        s->home.tile = s->home.count + 1;
}

static int
home_selected_game(struct playos_shell *s)
{
    return home_item_game(s, s->home.tile);
}

static void
home_duration_text(long secs, char *out, size_t outsz)
{
    if (secs < 60)
        snprintf(out, outsz, "%ld sec", secs);
    else if (secs < 3600)
        snprintf(out, outsz, "%ld min", secs / 60);
    else
        snprintf(out, outsz, "%ldh %ldm", secs / 3600,
                 (secs % 3600) / 60);
}

static void
home_last_played_text(long epoch, char *out, size_t outsz)
{
    time_t when = (time_t)epoch;
    time_t now = time(NULL);
    struct tm wt, nt;
    char clock[32];

    if (epoch <= 0) {
        out[0] = '\0';
        return;
    }
    if (!localtime_r(&when, &wt) || !localtime_r(&now, &nt)) {
        snprintf(out, outsz, "recently");
        return;
    }
    strftime(clock, sizeof(clock), "%I:%M %p", &wt);
    if (clock[0] == '0' && clock[1] != '\0')
        memmove(clock, clock + 1, strlen(clock));
    if (wt.tm_year == nt.tm_year && wt.tm_yday == nt.tm_yday)
        snprintf(out, outsz, "Today, %s", clock);
    else if (wt.tm_year == nt.tm_year && wt.tm_yday + 1 == nt.tm_yday)
        snprintf(out, outsz, "Yesterday, %s", clock);
    else {
        char date[32];
        strftime(date, sizeof(date), "%b %d", &wt);
        snprintf(out, outsz, "%s, %s", date, clock);
    }
}

static void
home_upper(char *text)
{
    for (char *p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'a' && c <= 'z')
            *p = (char)(c - 'a' + 'A');
    }
}

static void
home_update_meta(struct playos_shell *s, int gi)
{
    if (gi == s->home.meta_game)
        return;
    s->home.meta_game = gi;
    s->home.play_seconds = 0;
    s->home.last_epoch = 0;
    if (gi >= 0 && gi < s->game_count)
        shell_playtime_get(s->game_ids[gi], &s->home.play_seconds,
                           &s->home.last_epoch);
}

static void
home_build_meta(struct playos_shell *s, int gi, char *out, size_t outsz)
{
    char dur[32];
    char lastbuf[64];
    const char *ver = (gi >= 0) ? s->game_versions[gi] : "";

    if (gi < 0) {
        if (home_item_kind(&s->home, s->home.tile) == 0)
            snprintf(out, outsz,
                     "Featured Deals, Demos & Handheld Verified Games");
        else
            snprintf(out, outsz,
                     "%d Games Installed • All Launchers & Systems",
                     s->game_count);
        home_upper(out);
        return;
    }
    home_update_meta(s, gi);
    if (s->home.last_epoch > 0) {
        home_duration_text(s->home.play_seconds, dur, sizeof(dur));
        home_last_played_text(s->home.last_epoch, lastbuf, sizeof(lastbuf));
        snprintf(out, outsz, "PlayOS • v%s • %s played • Last played %s",
                 ver, dur, lastbuf);
    } else {
        snprintf(out, outsz, "PlayOS • v%s • Not played yet", ver);
    }
    home_upper(out);
}

static void
home_launch_selected(struct playos_shell *s)
{
    int gi = home_selected_game(s);
    const char *game_id;

    if (gi < 0)
        return;
    game_id = s->game_ids[gi];
#ifdef PLAYOS_TRUSTED_IPC
    PLAYOS_LOG_I("shell", "home: launching '%s' via IPC", game_id);
    if (playos_trusted_launch_game(-1, game_id) == 0) {
        snprintf(s->session_game_id, sizeof(s->session_game_id), "%s",
                 game_id);
        s->game_running = true;
    } else {
        PLAYOS_LOG_E("shell", "home: launch failed for '%s'", game_id);
        shell_toast_push(s, "Could not launch game", 3.0);
    }
#else
    PLAYOS_LOG_W("shell", "home: launch requested for '%s' (IPC unavailable)",
                 game_id);
#endif
}

static void
home_activate_sub(struct playos_shell *s)
{
    int kind = home_item_kind(&s->home, s->home.tile);
    int gi;

    if (kind == 0) {
        shell_toast_push(s, s->home.sub == 0 ? "PlayOS Store coming soon"
                                        : "Store catalog placeholder", 3.0);
        return;
    }
    if (kind == 2) {
        screen_library_view_set_filter(s, s->home.sub == 0 ? 0 : (s->home.sub == 1 ? 1 : 2));
        shell_switch_screen(s, SCREEN_LIBRARY);
        return;
    }
    gi = home_selected_game(s);
    if (gi < 0)
        return;
    if (s->home.sub == 0) {
        home_launch_selected(s);
    } else if (s->home.sub == 1) {
        library_favorite_toggle(s, gi);
    } else {
        s->settings_pending_tab = SHELL_TAB_POWER;
        shell_switch_screen(s, SCREEN_SETTINGS);
    }
}

/* ── Layout helper ────────────────────────────────────────────────────── */

static float
home_tile_base(int i, float tile_pos, float u)
{
    float f = home_clampf(1.0f - fabsf((float)i - tile_pos), 0.0f, 1.0f);
    return (HOME_TILE_UNSEL + (HOME_TILE_SEL - HOME_TILE_UNSEL) * f) * u;
}

static void
home_update_scroll(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u = h / 720.0f;
    float safe_x = XMB_SAFE_X * u;
    float gap = HOME_TILE_GAP * u;
    float x = 0.0f;
    float sel_left = 0.0f, sel_right = 0.0f;
    float target;

    for (int i = 0; i < home_item_count(s); i++) {
        float tw = home_tile_base(i, s->home.tile_pos, u);
        if (i == s->home.tile) {
            sel_left = x;
            sel_right = x + tw;
        }
        x += tw + gap;
    }
    if (s->home.count <= 0) {
        s->home.scroll_target = 0.0f;
        return;
    }
    {
        float dmin = sel_right - (w - safe_x);
        float dmax = sel_left - safe_x;
        target = 0.0f;
        if (dmin > 0.0f)
            target = dmin;
        if (target > dmax)
            target = dmax;
        if (target < 0.0f)
            target = 0.0f;
    }
    s->home.scroll_target = target;
    if (s->reduce_motion) {
        s->home.scroll = target;
        s->home.tile_pos = (float)s->home.tile;
    }
}

/* ── Drawing helpers ──────────────────────────────────────────────────── */

static void
home_draw_chevron(float x, float y, float size, float thick,
                  float r, float g_out, float b, float a)
{
    render_draw_line(x, y, x + size * 0.55f, y + size * 0.5f, thick,
                     r, g_out, b, a);
    render_draw_line(x + size * 0.55f, y + size * 0.5f, x,
                     y + size, thick, r, g_out, b, a);
}

static void
home_draw_play_circle(struct playos_shell *s, float cx, float cy, float size,
                      float r, float g_out, float b, float a)
{
    float rr = size * 0.46f;
    float t = size * 0.075f;
    float isz = size * 0.56f;

    DrawRing((Vector2){ cx, cy }, rr - t * 0.5f, rr + t * 0.5f,
             0.0f, 360.0f, 32,
             (Color){ (unsigned char)(home_clampf(r, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(g_out, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(b, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(a, 0, 1) * 255.0f) });
    shell_icons_draw_icon(s, SHELL_ICON_LAUNCH,
                          cx - isz * 0.5f + size * 0.02f,
                          cy - isz * 0.5f, isz, r, g_out, b, a);
}

static void
home_draw_apps_icon(float cx, float cy, float size,
                    float r, float g_out, float b, float a)
{
    float gap = size * 0.14f;
    float cell = (size - gap) * 0.5f;
    float th = size * 0.10f;
    for (int i = 0; i < 4; i++) {
        float x = cx - size * 0.5f + (float)(i % 2) * (cell + gap);
        float y = cy - size * 0.5f + (float)(i / 2) * (cell + gap);
        render_draw_rect_rounded_lines(x, y, cell, cell, size * 0.08f,
                                       th, r, g_out, b, a);
    }
}

static void
home_draw_store_icon(float cx, float cy, float size,
                     float r, float g_out, float b, float a)
{
    float th = size * 0.09f;
    render_draw_rect_rounded_lines(cx - size * 0.36f, cy - size * 0.36f,
                                   size * 0.72f, size * 0.24f,
                                   size * 0.07f, th, r, g_out, b, a);
    render_draw_rect_lines(cx - size * 0.30f, cy - size * 0.14f,
                           size * 0.60f, size * 0.48f, th, r, g_out, b, a);
    render_draw_rect_lines(cx - size * 0.08f, cy + size * 0.10f,
                           size * 0.16f, size * 0.24f, th, r, g_out, b, a);
}

static void
home_draw_tile(struct playos_shell *s, int item_idx, float cx, float cy,
               float u, float focus)
{
    int kind = home_item_kind(&s->home, item_idx);
    int gi = home_item_game(s, item_idx);
    float f = home_clampf(focus, 0.0f, 1.0f);
    float base_sz = (HOME_TILE_UNSEL + (HOME_TILE_SEL - HOME_TILE_UNSEL)
                     * f) * u;
    float cs = 1.0f + 0.05f * f;
    float su = u * cs;
    float sz = base_sz * cs;
    float left = cx - sz * 0.5f;
    float top = cy - sz * 0.5f;
    float radius = XMB_CARD_RADIUS * su;
    float op_base = 0.80f;
    float card_a = (op_base + (1.0f - op_base) * f);
    float fill_r = ui_lerpf(XMB_SURF_CONT_R, XMB_SURF_HIGH_R, f);
    float fill_g = ui_lerpf(XMB_SURF_CONT_G, XMB_SURF_HIGH_G, f);
    float fill_b = ui_lerpf(XMB_SURF_CONT_B, XMB_SURF_HIGH_B, f);
    float br = ui_lerpf(XMB_OUTLINE_VAR_R, XMB_FOCUS_R, f);
    float bg_c = ui_lerpf(XMB_OUTLINE_VAR_G, XMB_FOCUS_G, f);
    float bb = ui_lerpf(XMB_OUTLINE_VAR_B, XMB_FOCUS_B, f);
    float bt = (1.0f + f) * su;

    if (f > 0.01f) {
        xmb_draw_glow(cx, cy, sz * 0.78f,
                       XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                       0.45f * f);
        for (int k = 1; k <= 6; k++) {
            float grow = 3.5f * su * f * (float)k;
            render_draw_rect_rounded(left - grow, top - grow,
                                     sz + 2.0f * grow, sz + 2.0f * grow,
                                     radius + grow,
                                     XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                     XMB_GLOW_CYAN_B, 0.022f * f);
        }
    }
    render_draw_rect_rounded(left, top, sz, sz, radius,
                             fill_r, fill_g, fill_b, 0.95f * card_a);
    if (kind == 1 && gi >= 0) {
        float pad = 12.0f * su;
        float isz = sz - pad * 2.0f;
        if (!screen_library_draw_icon(s, gi, left + pad, top + pad, isz,
                                      card_a)) {
            char initial[2] = {0};
            float iscale = xmb_font_scale(56.0f, su);
            float ipx = (float)render_font_size(iscale);
            float iw;
            initial[0] = (s->game_names[gi][0]) ? s->game_names[gi][0] : '?';
            iw = render_text_width_face(RENDER_FONT_DISPLAY, initial,
                                        iscale);
            render_draw_text_face(RENDER_FONT_DISPLAY, initial,
                                  cx - iw * 0.5f, cy - ipx * 0.5f,
                                  iscale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, card_a);
        }
    } else {
        float circle_d = 48.0f * su;
        float gap = 8.0f * su;
        float label_scale = xmb_font_scale(15.0f, su);
        float label_px = (float)render_font_size(label_scale);
        const char *label = (kind == 0) ? "PLAYOS STORE" : "GAME LIBRARY";
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label,
                                          label_scale);
        float group_h = circle_d + gap + label_px;
        float gtop = cy - group_h * 0.5f;
        float ccy = gtop + circle_d * 0.5f;
        float isz = circle_d * 0.52f;

        render_draw_rect_rounded(cx - circle_d * 0.5f, gtop, circle_d,
                                 circle_d, circle_d * 0.5f,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.90f * card_a);
        render_draw_rect_rounded_lines(cx - circle_d * 0.5f, gtop,
                                       circle_d, circle_d,
                                       circle_d * 0.5f, 1.0f * su,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.85f * card_a);
        if (kind == 0)
            home_draw_store_icon(cx, ccy, isz, XMB_PRIMARY_R, XMB_PRIMARY_G,
                                 XMB_PRIMARY_B, card_a);
        else
            home_draw_apps_icon(cx, ccy, isz, XMB_PRIMARY_R, XMB_PRIMARY_G,
                                XMB_PRIMARY_B, card_a);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                              cx - tw * 0.5f, gtop + circle_d + gap,
                              label_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, card_a);
    }
    render_draw_rect_rounded_lines(left, top, sz, sz, radius, bt,
                                   br, bg_c, bb,
                                   ui_lerpf(0.80f * card_a, 1.0f, f));
}

static void
home_draw_subcards(struct playos_shell *s, float u, float x_left,
                   float y_top, float total_w, float h)
{
    int gi = home_selected_game(s);
    int kind = home_item_kind(&s->home, s->home.tile);
    float gap = HOME_SUBCARD_GAP * u;
    float cw = (total_w - gap * 2.0f) / 3.0f;
    float pad = 16.0f * u;
    float icon_sz = 30.0f * u;
    float title_scale = xmb_font_scale(18.0f, u);
    float sub_scale = xmb_font_scale(14.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_px = (float)render_font_size(sub_scale);
    float rad = 16.0f * u;
    char subtitle[96];
    const char *title;
    const char *perf;
    char ref[24] = {0};

    perf = s->power_info_valid
         ? hud_perf_name(s->power_info.active_profile) : "Balanced";
    if (s->display_info_valid && s->display_refresh_hz > 0)
        snprintf(ref, sizeof(ref), " • %dHz", s->display_refresh_hz);

    for (int i = 0; i < 3; i++) {
        float cx = x_left + (float)i * (cw + gap);
        int selected = (i == s->home.sub);
        float op = selected ? 1.0f : 0.92f;
        float fr = selected ? XMB_SURF_HIGH_R : XMB_SURF_CONT_R;
        float fg = selected ? XMB_SURF_HIGH_G : XMB_SURF_CONT_G;
        float fb = selected ? XMB_SURF_HIGH_B : XMB_SURF_CONT_B;
        float fa = selected ? 0.80f : 0.65f;
        float br = selected ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R;
        float bgc = selected ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G;
        float bb = selected ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B;
        float ba = selected ? 0.60f : 0.70f;
        float icr, icg, icb;
        float cr, cg, cb;

        if (selected) {
            for (int k = 1; k <= 4; k++) {
                float grow = 3.0f * u * (float)k;
                render_draw_rect_rounded(cx - grow, y_top - grow,
                                         cw + 2.0f * grow,
                                         h + 2.0f * grow,
                                         rad + grow,
                                         XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                         XMB_GLOW_CYAN_B, 0.022f);
            }
        }
        render_draw_rect_rounded(cx, y_top, cw, h, rad,
                                 fr, fg, fb, fa);
        render_draw_rect_rounded_lines(cx, y_top, cw, h, rad,
                                       1.0f * u, br, bgc, bb, ba);

        if (kind == 0) {
            if (i == 0) {
                title = "Open Store";
                snprintf(subtitle, sizeof(subtitle), "Coming soon");
            } else if (i == 1) {
                title = "Featured";
                snprintf(subtitle, sizeof(subtitle), "Placeholder deals");
            } else {
                title = "Demos";
                snprintf(subtitle, sizeof(subtitle), "Placeholder titles");
            }
        } else if (kind == 2) {
            if (i == 0) {
                title = "Open Library";
                snprintf(subtitle, sizeof(subtitle), "All games & systems");
            } else if (i == 1) {
                title = "Installed";
                snprintf(subtitle, sizeof(subtitle), "Installed games");
            } else {
                title = "Demos";
                snprintf(subtitle, sizeof(subtitle), "Demo titles");
            }
        } else if (i == 0) {
            title = "Launch";
            snprintf(subtitle, sizeof(subtitle), "Start game");
        } else if (i == 1) {
            title = "Favorite";
            snprintf(subtitle, sizeof(subtitle), "%s",
                     library_is_favorite(s, gi) ? "In Favorites"
                                                : "Add to Favorites");
        } else {
            title = "Performance";
            snprintf(subtitle, sizeof(subtitle), "%s%s", perf, ref);
        }

        icr = selected ? XMB_FOCUS_R : XMB_ON_SURF_VAR_R;
        icg = selected ? XMB_FOCUS_G : XMB_ON_SURF_VAR_G;
        icb = selected ? XMB_FOCUS_B : XMB_ON_SURF_VAR_B;
        if (i == 0) {
            home_draw_play_circle(s, cx + pad + icon_sz * 0.5f,
                                  y_top + h * 0.5f, icon_sz,
                                  icr, icg, icb, op);
        } else if (i == 1) {
            shell_icons_draw_icon(s, SHELL_ICON_FAVORITE,
                                  cx + pad, y_top + (h - icon_sz) * 0.5f,
                                  icon_sz, icr, icg, icb, op);
        } else {
            shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                                  cx + pad, y_top + (h - icon_sz) * 0.5f,
                                  icon_sz, icr, icg, icb, op);
        }
        {
            float tx = cx + pad + icon_sz + 16.0f * u;
            float avail = cx + cw - pad - 22.0f * u - tx;
            float block_h = title_px + 2.0f * u + sub_px;
            float ty = y_top + (h - block_h) * 0.5f;
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          title, tx, ty, title_scale,
                                          avail, XMB_ON_SURF_R,
                                          XMB_ON_SURF_G, XMB_ON_SURF_B, op);
            render_draw_text_face_clipped(RENDER_FONT_BODY, subtitle, tx,
                                          ty + title_px + 2.0f * u,
                                          sub_scale, avail,
                                          XMB_ON_SURF_VAR_R,
                                          XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.95f * op);
        }
        cr = selected ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R;
        cg = selected ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G;
        cb = selected ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B;
        home_draw_chevron(cx + cw - pad - 10.0f * u,
                          y_top + h * 0.5f - 7.0f * u, 14.0f * u,
                          2.0f * u, cr, cg, cb, 0.95f * op);
    }
}

/* ── Enter / update / draw ────────────────────────────────────────────── */

void
screen_home_enter(struct playos_shell *s)
{
    screen_library_load(s, false);
    if (!s->home.initialized) {
        s->home.tile = -1;
        s->home.tile_pos = 0.0f;
        s->home.focus = 0;
        s->home.sub = 0;
        s->home.nav = 0;
        s->home.scroll = 0.0f;
        s->home.meta_game = -1;
        s->home.initialized = true;
    }
    home_rebuild_list(s, s->home.meta_game >= 0 && s->home.tile >= 0);
    if (s->previous_screen == SCREEN_LIBRARY) {
        s->home.focus = 0;
        s->home.tile = s->home.count + 1;
    } else if (s->previous_screen != SCREEN_NETWORK &&
               s->previous_screen != SCREEN_SYSTEM &&
               s->selected_game_index >= 0 &&
               s->selected_game_index < s->game_count) {
        for (int i = 0; i < s->home.count; i++) {
            if (s->home.list[i] == s->selected_game_index) {
                s->home.tile = i + 1;
                break;
            }
        }
    }
    if (s->home.tile < 0)
        s->home.tile = 0;
    if (s->home.tile > s->home.count + 1)
        s->home.tile = s->home.count + 1;
    s->home.tile_pos = (float)s->home.tile;
    s->home.scroll = 0.0f;
    s->home.scroll_target = 0.0f;
    home_update_scroll(s);
    s->home.scroll = s->home.scroll_target;
    s->home.meta_game = -1;
    if (home_selected_game(s) >= 0)
        home_update_meta(s, home_selected_game(s));
    PLAYOS_LOG_I("shell", "home: %d games, selected item %d (game %d)",
                 s->home.count, s->home.tile, home_selected_game(s));
}

bool
screen_home_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

bool
screen_home_busy(const struct playos_shell *s)
{
    if (s && s->reduce_motion)
        return false;
    if (fabsf(s->home.tile_pos - (float)s->home.tile) > 0.002f)
        return true;
    if (fabsf(s->home.scroll - s->home.scroll_target) > 0.5f)
        return true;
    return false;
}

void
screen_home_update(struct playos_shell *s)
{
    float dt;
    int gi;

    if (s->is_suspended)
        return;

    if (s->library_search_inflight) {
        char before[LIBRARY_MAX_FILTER + 1];
        snprintf(before, sizeof(before), "%s", s->library.filter);
        library_search_poll(s);
        if (strcmp(before, s->library.filter) != 0) {
            home_rebuild_list(s, 1);
            if (home_selected_game(s) >= 0)
                s->selected_game_index = home_selected_game(s);
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }

    dt = (float)s->frame_time;
    if (!(dt > 0.0f) || dt > 0.1f)
        dt = 1.0f / 60.0f;
    if (s->reduce_motion) {
        s->home.tile_pos = (float)s->home.tile;
    } else {
        s->home.tile_pos += ((float)s->home.tile - s->home.tile_pos)
                    * (1.0f - expf(-dt / 0.09f));
    }
    {
        int total = home_item_count(s);
        if (s->home.tile < 0)
            s->home.tile = total - 1;
        if (s->home.tile >= total)
            s->home.tile = 0;
    }
    home_update_scroll(s);
    if (!s->reduce_motion)
        s->home.scroll += (s->home.scroll_target - s->home.scroll)
                  * (1.0f - expf(-dt / 0.09f));
    else
        s->home.scroll = s->home.scroll_target;

    gi = home_selected_game(s);
    if (gi >= 0)
        home_update_meta(s, gi);

    if (s->home.focus == 0) {
        int total = home_item_count(s);
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            s->home.tile = (s->home.tile + total - 1) % total;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            s->home.tile = (s->home.tile + 1) % total;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            s->home.focus = 1;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            s->home.focus = 2;
            s->home.nav = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            int kind = home_item_kind(&s->home, s->home.tile);
            if (kind == 0) {
                shell_toast_push(s, "PlayOS Store coming soon", 3.0);
            } else if (kind == 2) {
                screen_library_view_set_filter(s, LIBRARY_FILTER_ALL);
                shell_switch_screen(s, SCREEN_LIBRARY);
                return;
            } else {
                s->selected_game_index = home_selected_game(s);
                shell_switch_screen(s, SCREEN_GAME_DETAIL);
            }
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            library_search_start(s);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            if (s->library.filter[0]) {
                library_search_clear(s);
                home_rebuild_list(s, 1);
            } else {
                s->users_from_switch = 1;
                shell_switch_screen(s, SCREEN_USERS);
            }
            return;
        }
    } else if (s->home.focus == 1) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            s->home.sub = (s->home.sub + 2) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            s->home.sub = (s->home.sub + 1) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->home.focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            home_activate_sub(s);
            return;
        }
    } else if (s->home.focus == 2) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            s->home.nav = (s->home.nav + 3) % 4;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            s->home.nav = (s->home.nav + 1) % 4;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->home.focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->home.nav == 0) {
                s->home.focus = 0;
            } else if (s->home.nav == 1) {
                shell_switch_screen(s, SCREEN_GALLERY);
                return;
            } else if (s->home.nav == 2) {
                shell_switch_screen(s, SCREEN_NETWORK);
                return;
            } else {
                s->settings_pending_tab = -1;
                shell_switch_screen(s, SCREEN_SETTINGS);
                return;
            }
        }
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SELECT)) {
        library_search_start(s);
    }
}

void
screen_home_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;
    int gi;

    if (w <= 0 || h <= 0)
        return;

    u = h / 720.0f;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);

    xmb_draw_topbar(s, u, (s->home.focus == 2) ? s->home.nav : -1);

    {
        float safe_x = XMB_SAFE_X * u;
        float safe_y = XMB_SAFE_Y * u;
        float header_h = 38.0f * u;
        float footer_h = XMB_HINT_CIRCLE * u;
        float header_bottom = safe_y + header_h;
        float footer_top = h - safe_y - footer_h;
        float main_cy = (header_bottom + footer_top) * 0.5f;
        float meta_scale = xmb_font_scale(15.0f, u);
        float title_scale = xmb_font_scale(42.0f, u);
        float meta_px = (float)render_font_size(meta_scale);
        float title_px = (float)render_font_size(title_scale);
        float gap_xs = 4.0f * u;
        float gap_main = 32.0f * u;
        float gap_section = 24.0f * u;
        float gap_label = 16.0f * u;
        float tile_h = HOME_TILE_SEL * u;
        float sub_h = 66.0f * u;
        float label_scale = xmb_font_scale(15.0f, u);
        float label_px = (float)render_font_size(label_scale);
        float hero_h = meta_px + gap_xs + title_px;
        float tile_section_h = label_px + gap_label + tile_h;
        float stage_h = tile_section_h + gap_main + hero_h + gap_section
                      + sub_h;
        float stage_top = main_cy - stage_h * 0.5f;
        float tile_top = stage_top + label_px + gap_label;
        float tile_cy = tile_top + tile_h * 0.5f;
        float hero_top = tile_top + tile_h + gap_main;
        float sub_top = hero_top + hero_h + gap_section;
        float gap_tiles = HOME_TILE_GAP * u;
        float x_cursor = safe_x - s->home.scroll;
        char meta[256];
        const char *title_text;
        int kind = home_item_kind(&s->home, s->home.tile);

        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, "RECENT GAMES",
                              safe_x, stage_top, label_scale,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);

        /* Cover-tile row: Store | games | Library. */
        for (int i = 0; i < home_item_count(s); i++) {
            float base_w = home_tile_base(i, s->home.tile_pos, u);
            float focus = home_clampf(1.0f - fabsf((float)i - s->home.tile_pos),
                                      0.0f, 1.0f);
            float cs = 1.0f + 0.05f * focus;
            float draw_w = base_w * cs;
            float cx = x_cursor + base_w * 0.5f;

            if (cx + draw_w * 0.5f >= 0.0f && cx - draw_w * 0.5f <= w)
                home_draw_tile(s, i, cx, tile_cy, u, focus);
            x_cursor += base_w + gap_tiles;
        }

        gi = home_selected_game(s);
        if (s->library.filter[0] && s->home.count == 0) {
            const char *msg = "No games match your search";
            float scale = xmb_font_scale(28.0f, u);
            float px = (float)render_font_size(scale);
            float tw = render_text_width_face(RENDER_FONT_DISPLAY, msg,
                                              scale);
            render_draw_text_face(RENDER_FONT_DISPLAY, msg,
                                  (w - tw) * 0.5f,
                                  tile_cy - px * 0.5f, scale,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 0.90f);
        } else {
            float dot_r = 4.0f * u;
            float dot_cx = safe_x + dot_r;
            float dot_cy = hero_top + meta_px * 0.5f;
            float meta_x = safe_x + 16.0f * u;

            title_text = kind == 0 ? "PlayOS Store"
                       : kind == 2 ? "Game Library"
                       : (gi >= 0 ? s->game_names[gi] : "Game");
            home_build_meta(s, gi, meta, sizeof(meta));
                xmb_draw_glow(dot_cx, dot_cy, 12.0f * u,
                           XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                           XMB_GLOW_CYAN_B, 0.55f);
            render_draw_circle(dot_cx, dot_cy, dot_r,
                               XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM, meta, meta_x,
                                  hero_top, meta_scale,
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.98f);
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY,
                                          title_text,
                                          safe_x, hero_top + meta_px
                                                   + gap_xs,
                                          title_scale,
                                          w - 2.0f * safe_x,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B, 1.0f);
            {
                float total_w = HOME_SUBCARD_MAXW * u;
                if (total_w > w - 2.0f * safe_x)
                    total_w = w - 2.0f * safe_x;
                home_draw_subcards(s, u, safe_x, sub_top, total_w, sub_h);
            }
        }
    }

    xmb_draw_home_footer(s, u, "Select", "Options", "Switch Game");
}

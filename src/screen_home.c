/**
 * screen_home.c — OpenXMB Home (PS5) scene (Sprint 60 follow-up)
 *
 * Horizontal game cover-tile launcher with hero details and quick-launch
 * subcards over the PS5 wave/particle background. Real library data only;
 * top-nav Network opens SCREEN_NETWORK. Y no longer opens SCREEN_SYSTEM;
 * System is reached from the Settings tile.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "motion.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "home_model.h"
#include "library_model.h"
#include "screen_library_view.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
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

#define HOME_TILE_UNSEL   180.0f
#define HOME_TILE_SEL     225.0f
#define HOME_TILE_GAP     16.0f
#define HOME_TITLE_TILE_EPS    0.12f   /* "nearly settled" tile progress */
#define HOME_TITLE_SCROLL_EPS  48.0f   /* px of remaining scroll */
#define HOME_TITLE_FADE_SECONDS 0.045f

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
        s->home.tile = 0;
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
        s->home.tile = 0;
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
    if (s->home.tile >= 1) {
        int total = home_item_count(s);
        int cap_tile = total - 5;

        /* From the first recent game onward the selector stays at the
         * leftmost tile slot while the row scrolls underneath it. Once the
         * selector reaches five tiles before the end, freeze the row and let
         * the selector move across the last five tiles (ending on Game
         * Library); scrolling resumes when moving back past that point. */
        if (cap_tile >= 1 && s->home.tile >= cap_tile) {
            target = (float)cap_tile
                   * (HOME_TILE_UNSEL + HOME_TILE_GAP) * u;
        } else {
            target = sel_left;
        }
        if (target < 0.0f)
            target = 0.0f;
    } else {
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
    if (!shell_motion_enabled(s)) {
        s->home.scroll = target;
        s->home.tile_pos = (float)s->home.tile;
    }
}

/* ── Drawing helpers ──────────────────────────────────────────────────── */

static void
home_draw_apps_icon(float cx, float cy, float size,
                    float r, float g_out, float b, float a)
{
    float gap = size * 0.14f;

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE &&
        shell_icons_draw_lucide("layout-grid", cx - size * 0.5f,
                                cy - size * 0.5f, size, r, g_out, b, a))
        return;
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

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE &&
        shell_icons_draw_lucide("store", cx - size * 0.5f,
                                cy - size * 0.5f, size, r, g_out, b, a))
        return;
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
    float sz = (HOME_TILE_UNSEL + (HOME_TILE_SEL - HOME_TILE_UNSEL)
                * f) * u;
    float su = u;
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
        const char *label = shell_str(kind == 0 ? SHELL_STR_HOME_STORE_LABEL
                                            : SHELL_STR_HOME_LIBRARY_LABEL);
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label,
                                          label_scale);
        float group_h = circle_d + gap + label_px;
        float gtop = cy - group_h * 0.5f;
        float ccy = gtop + circle_d * 0.5f;
        float isz = circle_d * 0.52f;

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
    } else if (s->previous_screen == SCREEN_GAME_DETAIL &&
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
    s->home.title_alpha = 0.0f;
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

static bool
home_tiles_settled(const struct playos_shell *s)
{
    if (!s)
        return true;
    if (!shell_motion_enabled(s))
        return true;
    if (fabsf(s->home.tile_pos - (float)s->home.tile) > 0.002f)
        return false;
    if (fabsf(s->home.scroll - s->home.scroll_target) > 0.5f)
        return false;
    return true;
}

static bool
home_title_ready(const struct playos_shell *s)
{
    if (!s)
        return true;
    if (!shell_motion_enabled(s))
        return true;
    if (fabsf(s->home.tile_pos - (float)s->home.tile) > HOME_TITLE_TILE_EPS)
        return false;
    if (fabsf(s->home.scroll - s->home.scroll_target) > HOME_TITLE_SCROLL_EPS)
        return false;
    return true;
}

bool
screen_home_busy(const struct playos_shell *s)
{
    if (!shell_motion_enabled(s))
        return false;
    if (!home_tiles_settled(s))
        return true;
    if (s && s->home.title_alpha < 0.999f)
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

    dt = (float)s->frame_time;
    if (!(dt > 0.0f) || dt > 0.1f)
        dt = 1.0f / 60.0f;
    s->home.tile_pos = shell_motion_ease(s->home.tile_pos,
                                         (float)s->home.tile, dt, 0.09f,
                                         shell_motion_enabled(s));
    {
        int total = home_item_count(s);
        if (s->home.tile < 0)
            s->home.tile = total - 1;
        if (s->home.tile >= total)
            s->home.tile = 0;
    }
    home_update_scroll(s);
    s->home.scroll = shell_motion_ease(s->home.scroll, s->home.scroll_target,
                                       dt, 0.09f, shell_motion_enabled(s));

    gi = home_selected_game(s);
    if (gi >= 0)
        home_update_meta(s, gi);

    if (s->home.focus == 0) {
        int total = home_item_count(s);
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            if (s->home.tile > 0)
                s->home.tile--;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            if (s->home.tile + 1 < total)
                s->home.tile++;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            s->home.focus = 2;
            s->home.nav = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                   home_item_kind(&s->home, s->home.tile) == 2) {
            screen_library_view_set_filter(s, LIBRARY_FILTER_ALL);
            shell_switch_screen(s, SCREEN_LIBRARY);
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            int kind = home_item_kind(&s->home, s->home.tile);
            if (kind == 0) {
                shell_switch_screen(s, SCREEN_STORE);
                return;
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
            /* B on Home clears an active search only; it must never leave
             * the signed-in session for the user picker/login screen. */
            if (s->library.filter[0]) {
                library_search_clear(s);
                home_rebuild_list(s, 1);
            }
            return;
        }
    } else if (s->home.focus == 2) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            s->home.nav = (s->home.nav + 4) % 5;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            s->home.nav = (s->home.nav + 1) % 5;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->home.focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->home.nav == 0) {
                s->home.focus = 0;
            } else {
                s->home.focus = 0;
                if (s->home.nav == 1) {
                    shell_switch_screen(s, SCREEN_MEDIA);
                } else if (s->home.nav == 2) {
                    shell_switch_screen(s, SCREEN_NETWORK);
                } else if (s->home.nav == 3) {
                    shell_switch_screen(s, SCREEN_PROFILE);
                } else {
                    s->settings_pending_tab = -1;
                    shell_switch_screen(s, SCREEN_SETTINGS);
                }
                return;
            }
        }
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SELECT)) {
        library_search_start(s);
    }
    if (!home_title_ready(s))
        s->home.title_alpha = 0.0f;
    else if (!shell_motion_enabled(s))
        s->home.title_alpha = 1.0f;
    else if (s->home.title_alpha < 1.0f) {
        s->home.title_alpha += dt / HOME_TITLE_FADE_SECONDS;
        if (s->home.title_alpha > 1.0f)
            s->home.title_alpha = 1.0f;
    }
}

static float
home_tile_top(float u)
{
    return (XMB_SAFE_Y + 38.0f + 44.0f) * u;
}

static void
home_tile_geometry(const struct playos_shell *s, float u,
                   float *sel_cy_out, float *sel_cx_out)
{
    float tile_top = home_tile_top(u);
    float gap_tiles = HOME_TILE_GAP * u;
    float x = XMB_SAFE_X * u - s->home.scroll;
    float sel_cx = (float)s->output_width * 0.5f;
    float sel_cy = tile_top + HOME_TILE_SEL * u * 0.5f;

    for (int i = 0; i < home_item_count(s); i++) {
        float base_w = home_tile_base(i, s->home.tile_pos, u);
        if (i == s->home.tile) {
            sel_cx = x + base_w * 0.5f;
            sel_cy = tile_top + base_w * 0.5f;
        }
        x += base_w + gap_tiles;
    }
    if (sel_cy_out)
        *sel_cy_out = sel_cy;
    if (sel_cx_out)
        *sel_cx_out = sel_cx;
}

void
screen_home_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;
    float sel_cy;
    float glow_cx;

    if (w <= 0 || h <= 0)
        return;

    u = h / 720.0f;
    home_tile_geometry(s, u, &sel_cy, &glow_cx);
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop_at(s, u, glow_cx, sel_cy);

    xmb_draw_topbar(s, u, (s->home.focus == 2) ? s->home.nav : -1);

    {
        float safe_x = XMB_SAFE_X * u;
        float tile_top = home_tile_top(u);
        float gap_tiles = HOME_TILE_GAP * u;
        float x_cursor = safe_x - s->home.scroll;
        int nav_focus = (s->home.focus == 2);
        float tile_pos = nav_focus ? -1000.0f : s->home.tile_pos;
        float sel_left = safe_x;
        float sel_width = HOME_TILE_SEL * u;

        /* Cover-tile row: Store | games | Library. Selected tile grows 25%
         * anchored at its top-left corner (extends right/down). While the top
         * nav has focus no tile is selected — the capsule alone marks focus. */
        for (int i = 0; i < home_item_count(s); i++) {
            float base_w = home_tile_base(i, tile_pos, u);
            float focus = nav_focus ? 0.0f
                         : home_clampf(1.0f - fabsf((float)i - tile_pos),
                                       0.0f, 1.0f);
            float cx = x_cursor + base_w * 0.5f;
            float cy = tile_top + base_w * 0.5f;

            if (i == s->home.tile) {
                sel_left = x_cursor;
                sel_width = base_w;
            }
            if (cx + base_w * 0.5f >= 0.0f && cx - base_w * 0.5f <= w)
                home_draw_tile(s, i, cx, cy, u, focus);
            x_cursor += base_w + gap_tiles;
        }

        if (!nav_focus && s->home.title_alpha > 0.01f &&
            home_item_kind(&s->home, s->home.tile) == 1) {
            int gi = home_selected_game(s);
            const char *title = gi >= 0 ? s->game_names[gi]
                                   : shell_str(SHELL_STR_HOME_GAME_FALLBACK);
            float scale = xmb_font_scale(27.0f, u);
            float px = (float)render_font_size(scale);
            float gap_cy = tile_top
                         + (HOME_TILE_UNSEL + HOME_TILE_SEL) * 0.5f * u;
            float tx = sel_left + sel_width + gap_tiles;

            render_draw_text_face_clipped(RENDER_FONT_DISPLAY, title,
                                          tx, gap_cy - px * 0.5f, scale,
                                          w - safe_x - tx,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B,
                                          0.95f * s->home.title_alpha);
        }
        if (!nav_focus &&
            home_item_kind(&s->home, s->home.tile) == 2) {
            float preview_top = tile_top + HOME_TILE_SEL * u + 26.0f * u;
            float preview_bottom = h - XMB_SAFE_Y * u - 12.0f * u;

            if (preview_bottom > preview_top + 70.0f * u)
                screen_library_view_draw_preview(s, u, safe_x,
                                                 preview_top,
                                                 w - 2.0f * safe_x,
                                                 preview_bottom - preview_top,
                                                 s->home.title_alpha);
        }
        if (s->library.filter[0] && s->home.count == 0) {
            const char *msg = shell_str(SHELL_STR_HOME_NO_SEARCH);
            float scale = xmb_font_scale(28.0f, u);
            float px = (float)render_font_size(scale);
            float tw = render_text_width_face(RENDER_FONT_DISPLAY, msg,
                                              scale);
            render_draw_text_face(RENDER_FONT_DISPLAY, msg,
                                  (w - tw) * 0.5f,
                                  sel_cy - px * 0.5f, scale,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 0.90f);
        }
    }

}

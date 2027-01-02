/**
 * screen_profile.c — OpenXMB User Profile screen (Stitch User Profile)
 *
 * Displays the signed-in local profile: identity card with avatar, play
 * telemetry and actions; account details; local privacy/cloud toggles.
 * Opened by tapping the top-right user pill in the XMB top bar, or via the
 * `profile` debug route. Local-only: no account backend exists yet.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "ui_chrome.h"
#include "shell_tokens.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "xmb_ui.h"
#include "settings.h"
#include "json_util.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PROFILE_MAX_JSON 65536

static void
profile_make_handle(const char *name, const char *fallback_id,
                    char *out, size_t outsz)
{
    size_t n = 0;
    const char *p = (name && name[0]) ? name : fallback_id;

    if (!out || outsz < 2)
        return;
    out[n++] = '@';
    if (p) {
        for (; *p && n + 1 < outsz; p++) {
            unsigned char c = (unsigned char)*p;
            if (isalnum(c) || c == '-' || c == '.') {
                out[n++] = (char)c;
            } else if (c == ' ' || c == '_') {
                if (n > 1 && out[n - 1] != '_')
                    out[n++] = '_';
            }
        }
    }
    while (n > 1 && out[n - 1] == '_')
        n--;
    out[n] = '\0';
    if (n == 1)
        snprintf(out, outsz, "@player");
}

static void
profile_fetch_member_since(struct playos_shell *s, char *out, size_t outsz)
{
    snprintf(out, outsz, "--");
#ifdef PLAYOS_TRUSTED_IPC
    {
        char *buf = malloc(PROFILE_MAX_JSON);
        char obj[2048];
        const char *want = (s && s->profile_id[0]) ? s->profile_id : "default";

        if (!buf)
            return;
        if (playos_trusted_list_profiles(-1, buf, PROFILE_MAX_JSON) == 0) {
            for (int idx = 0; ; idx++) {
                char id[40] = {0};
                long long created = 0;
                if (!json_util_get_array_object(buf, "profiles", idx,
                                                obj, sizeof(obj)))
                    break;
                (void)json_util_get_string(obj, "id", id, sizeof(id));
                (void)json_util_get_ll(obj, "created_at", &created);
                if (strcmp(id, want) == 0 && created > 0) {
                    time_t when = (time_t)created;
                    struct tm tm;
                    if (localtime_r(&when, &tm))
                        strftime(out, outsz, "%b %d, %Y", &tm);
                    break;
                }
            }
        }
        free(buf);
    }
#else
    (void)s;
#endif
}

void
screen_profile_enter(struct playos_shell *s)
{
    struct shell_profile_state *st = &s->profile_ui;
    const char *name = (s->profile_name[0]) ? s->profile_name : "Guest";
    long total = 0;

    if (!st->initialized) {
        shell_profile_state_reset(st);
        st->toggles[0] = true;   /* Online status visibility */
        st->toggles[1] = true;   /* Cloud save auto-sync */
        st->toggles[2] = false;  /* Activity & trophy sharing */
        st->focus = 0;
        st->initialized = true;
    }
    for (int i = 0; i < s->game_count; i++) {
        long secs = 0, last = 0;
        shell_playtime_get(s->game_ids[i], &secs, &last);
        total += secs;
    }
    st->total_seconds = total;
    profile_make_handle(name, (s->profile_id[0]) ? s->profile_id : "player",
                        st->handle, sizeof(st->handle));
    profile_fetch_member_since(s, st->member_since, sizeof(st->member_since));
}

static void
profile_toggle_text(int idx, const char **title, const char **detail)
{
    static const char *const titles[3] = {
        "Online Status Visibility",
        "Cloud Save Auto-Sync",
        "Activity & Trophy Sharing"
    };
    static const char *const details[3] = {
        "Show active game and online status to PlayOS friends",
        "Automatically upload game saves when entering sleep mode",
        "Publish newly unlocked achievements to your profile feed"
    };
    *title = titles[idx];
    *detail = details[idx];
}

void
screen_profile_update(struct playos_shell *s)
{
    struct shell_profile_state *st = &s->profile_ui;
    static const char *const toggle_toasts[3] = {
        "Online status preference updated",
        "Cloud save preference updated",
        "Activity sharing preference updated"
    };

    if (s->is_suspended)
        return;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        enum playos_screen back = s->previous_screen;
        if (back == SCREEN_PROFILE || back == SCREEN_USERS)
            back = SCREEN_HOME;
        shell_switch_screen(s, back);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        s->users_from_switch = 1;
        shell_switch_screen(s, SCREEN_USERS);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (st->focus == 0) {
            shell_topbar_focus_enter(s);
            return;
        }
        st->focus--;
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        st->focus = (st->focus + 1) % 5;
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        if (st->focus == 0) {
            ui_unavailable_toast(s, shell_str(SHELL_STR_PROFILE_EDITING));
        } else if (st->focus == 1) {
            s->users_from_switch = 1;
            shell_switch_screen(s, SCREEN_USERS);
            return;
        } else {
            int t = st->focus - 2;
            if (t >= 0 && t < 3) {
                st->toggles[t] = !st->toggles[t];
                shell_toast_push(s, toggle_toasts[t], 2.0);
            }
        }
    }
}

bool
screen_profile_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static void
profile_panel(float x, float y, float w, float h, float radius, float u)
{
    render_draw_rect_rounded(x, y, w, h, radius,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.82f);
    render_draw_rect_rounded_lines(x, y, w, h, radius, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.85f);
}

static void
profile_draw_stat(float cx, float y, const char *label, const char *value,
                  float u)
{
    float lscale = xmb_font_scale(11.0f, u);
    float vscale = xmb_font_scale(18.0f, u);
    float lpx = (float)render_font_size(lscale);
    float vpx = (float)render_font_size(vscale);
    float lw = render_text_width_face(RENDER_FONT_BODY, label, lscale);
    float vw = render_text_width_face(RENDER_FONT_MONO, value, vscale);

    render_draw_text_face(RENDER_FONT_BODY, label, cx - lw * 0.5f, y,
                          lscale, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    render_draw_text_face(RENDER_FONT_MONO, value, cx - vw * 0.5f,
                          y + lpx + 3.0f * u, vscale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    (void)vpx;
}

static void
profile_draw_field(float x, float y, float max_w, const char *label,
                   const char *value, float u)
{
    float lscale = xmb_font_scale(11.0f, u);
    float vscale = xmb_font_scale(14.5f, u);
    float lpx = (float)render_font_size(lscale);

    render_draw_text_face(RENDER_FONT_BODY, label, x, y, lscale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    render_draw_text_face_clipped(RENDER_FONT_BODY, value, x,
                                  y + lpx + 3.0f * u, vscale, max_w,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
}

static void
profile_draw_toggle(float x, float y, float w, float h, int on, float u)
{
    float knob = h - 6.0f * u;
    float kx = on ? x + w - knob - 3.0f * u : x + 3.0f * u;

    render_draw_rect_rounded(x, y, w, h, h * 0.5f,
                             on ? XMB_PRIMARY_R : XMB_SURF_HIGH_R,
                             on ? XMB_PRIMARY_G : XMB_SURF_HIGH_G,
                             on ? XMB_PRIMARY_B : XMB_SURF_HIGH_B,
                             on ? 0.92f : 0.75f);
    if (!on)
        render_draw_rect_rounded_lines(x, y, w, h, h * 0.5f, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.85f);
    render_draw_circle(kx + knob * 0.5f, y + h * 0.5f, knob * 0.5f,
                       on ? XMB_BG_DEEP_R : XMB_ON_SURF_VAR_R,
                       on ? XMB_BG_DEEP_G : XMB_ON_SURF_VAR_G,
                       on ? XMB_BG_DEEP_B : XMB_ON_SURF_VAR_B, 0.95f);
}

void
screen_profile_draw(struct playos_shell *s)
{
    struct shell_profile_state *st = &s->profile_ui;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    float header_y, title_scale, title_px;
    float content_top, avail_h, gap, content_w;
    float left_w, right_w, left_x, right_x;
    float radius;
    const char *name = (s->profile_name[0]) ? s->profile_name : "Guest";
    const char *zone = settings_time_zone(s);
    const char *model = playos_system_device_model();
    const char *bio = "Local profile on this PlayOS handheld";
    char handle[48];
    char initial[4] = "P";
    float pr = 0.30f, pg = 0.60f, pb = 1.0f;

    if (w <= 0.0f || h <= 0.0f)
        return;

    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    radius = 18.0f * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    shell_profile_color_rgb(s->profile_color[0] ? s->profile_color : "blue",
                            &pr, &pg, &pb);
    snprintf(handle, sizeof(handle), "%s",
             st->handle[0] ? st->handle : "@player");
    if (name && name[0]) {
        initial[0] = (char)toupper((unsigned char)name[0]);
        initial[1] = '\0';
    }
    if (!model)
        model = "PlayOS Handheld";
    if (!zone || !zone[0])
        zone = "UTC";

    /* Header row: title, subtitle, local status badge. */
    header_y = safe_y + 74.0f * u;
    title_scale = xmb_font_scale(34.0f, u);
    title_px = (float)render_font_size(title_scale);
    {
        float sub_scale = xmb_font_scale(14.0f, u);
        float sub_px = (float)render_font_size(sub_scale);
        const char *title = "User Profile";
        const char *sub =
            "Manage your PlayOS identity, avatar, and handheld account";
        const char *badge = "Local profile • Offline";
        float title_w = render_text_width_face(RENDER_FONT_DISPLAY, title,
                                               title_scale);
        float badge_scale = xmb_font_scale(12.0f, u);
        float badge_px = (float)render_font_size(badge_scale);
        float badge_w = render_text_width_face(RENDER_FONT_MONO, badge,
                                               badge_scale);
        float dot_r = 4.0f * u;
        float badge_x = w - safe_x - badge_w;

        render_draw_text_face(RENDER_FONT_DISPLAY, title, safe_x, header_y,
                              title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY, sub,
                                      safe_x + title_w + 20.0f * u,
                                      header_y + (title_px - sub_px) * 0.72f,
                                      sub_scale,
                                      badge_x - 30.0f * u -
                                          (safe_x + title_w + 20.0f * u),
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        xmb_draw_glow(badge_x - 12.0f * u,
                      header_y + (title_px - badge_px) * 0.72f
                          + badge_px * 0.5f,
                      dot_r * 2.6f, XMB_PRIMARY_R, XMB_PRIMARY_G,
                      XMB_PRIMARY_B, 0.55f);
        render_draw_circle(badge_x - 12.0f * u,
                           header_y + (title_px - badge_px) * 0.72f
                               + badge_px * 0.5f,
                           dot_r, XMB_PRIMARY_R, XMB_PRIMARY_G,
                           XMB_PRIMARY_B, 1.0f);
        render_draw_text_face(RENDER_FONT_MONO, badge, badge_x,
                              header_y + (title_px - badge_px) * 0.72f,
                              badge_scale, XMB_ON_SURF_VAR_R,
                              XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    }

    content_top = header_y + title_px + 22.0f * u;
    avail_h = (h - safe_y) - content_top;
    if (avail_h < 240.0f * u)
        avail_h = 240.0f * u;
    content_w = w - 2.0f * safe_x;
    gap = 22.0f * u;
    left_w = content_w * 0.285f;
    right_w = content_w - left_w - gap;
    left_x = safe_x;
    right_x = left_x + left_w + gap;

    /* ── Left: identity card ── */
    {
        float x = left_x, y = content_top, cw = left_w, ch = avail_h;
        float cx = x + cw * 0.5f;
        float pad = 24.0f * u;
        float av_d = 112.0f * u;
        float av_r = av_d * 0.5f;
        float av_cy = y + pad + av_r + 10.0f * u;
        float name_scale = xmb_font_scale(26.0f, u);
        float name_px = (float)render_font_size(name_scale);
        float nw, y_cursor;

        profile_panel(x, y, cw, ch, radius, u);

        xmb_draw_glow(cx, av_cy, av_r * 2.15f, pr, pg, pb, 0.30f);
        xmb_draw_glow(cx, av_cy, av_r * 1.45f, pr, pg, pb, 0.22f);
        render_draw_circle(cx, av_cy, av_r, pr * 0.82f, pg * 0.82f,
                           pb * 0.82f, 1.0f);
        render_draw_circle(cx, av_cy, av_r * 0.92f, pr, pg, pb, 0.98f);
        render_draw_ring(cx, av_cy, av_r - 1.6f * u, av_r + 1.6f * u,
                         0.0f, 360.0f, XMB_FOCUS_R, XMB_FOCUS_G,
                         XMB_FOCUS_B, 0.95f);
        {
            float iscale = xmb_font_scale(av_d * 0.34f, u);
            float ipx = (float)render_font_size(iscale);
            float iw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                              initial, iscale);
            render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, initial,
                                  cx - iw * 0.5f, av_cy - ipx * 0.5f,
                                  iscale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
        }

        y_cursor = av_cy + av_r + 16.0f * u;
        nw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD, name,
                                    name_scale);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, name,
                              cx - nw * 0.5f, y_cursor, name_scale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              1.0f);
        y_cursor += name_px + 3.0f * u;
        {
            float hscale = xmb_font_scale(13.0f, u);
            float hpx = (float)render_font_size(hscale);
            float hw = render_text_width_face(RENDER_FONT_MONO, handle,
                                              hscale);
            render_draw_text_face(RENDER_FONT_MONO, handle,
                                  cx - hw * 0.5f, y_cursor, hscale,
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 1.0f);
            y_cursor += hpx + 6.0f * u;
        }
        {
            float bscale = xmb_font_scale(12.5f, u);
            float bpx = (float)render_font_size(bscale);
            float bw = render_text_width_face(RENDER_FONT_BODY, bio,
                                              bscale);
            render_draw_text_face(RENDER_FONT_BODY, bio,
                                  cx - bw * 0.5f, y_cursor, bscale,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
            y_cursor += bpx + 18.0f * u;
        }

        render_draw_rect(x + pad, y_cursor, cw - pad * 2.0f, 1.0f * u,
                         XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                         XMB_OUTLINE_VAR_B, 0.55f);
        y_cursor += 16.0f * u;
        {
            char time_text[48];
            if (st->total_seconds >= 3600)
                snprintf(time_text, sizeof(time_text), "%ld hrs",
                         st->total_seconds / 3600);
            else
                snprintf(time_text, sizeof(time_text), "%ld min",
                         st->total_seconds / 60);
            profile_draw_stat(x + cw * 0.30f, y_cursor,
                              "Total Play Time", time_text, u);
            profile_draw_stat(x + cw * 0.70f, y_cursor,
                              "Achievements", "--", u);
        }

        /* Primary action + Switch Profile. */
        {
            float btn_w = cw - pad * 2.0f;
            float btn_h = 46.0f * u;
            float btn_x = x + pad;
            float btn_y = y + ch - pad - btn_h - 34.0f * u;
            float bscale = xmb_font_scale(15.0f, u);
            float bpx = (float)render_font_size(bscale);
            const char *edit = "Edit Profile";
            const char *switch_txt = "Switch Profile";
            float ew = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                              edit, bscale);
            float sw = render_text_width_face(RENDER_FONT_BODY,
                                              switch_txt, bscale);

            if (st->focus == 0 && !s->topbar_focus) {
                render_draw_rect_rounded_lines(btn_x - 4.0f * u,
                                               btn_y - 4.0f * u,
                                               btn_w + 8.0f * u,
                                               btn_h + 8.0f * u,
                                               (btn_h + 8.0f * u) * 0.5f,
                                               2.0f * u,
                                               XMB_FOCUS_R, XMB_FOCUS_G,
                                               XMB_FOCUS_B, 0.75f);
                xmb_draw_glow(btn_x + btn_w * 0.5f,
                              btn_y + btn_h * 0.5f,
                              btn_h * 1.35f, XMB_GLOW_CYAN_R,
                              XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.28f);
            }
            render_draw_rect_rounded(btn_x, btn_y, btn_w, btn_h,
                                     btn_h * 0.5f,
                                     XMB_PRIMARY_R, XMB_PRIMARY_G,
                                     XMB_PRIMARY_B, 0.95f);
            render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, edit,
                                  x + (cw - ew) * 0.5f,
                                  btn_y + (btn_h - bpx) * 0.5f, bscale,
                                  XMB_BG_DEEP_R, XMB_BG_DEEP_G,
                                  XMB_BG_DEEP_B, 1.0f);

            btn_y += btn_h + 12.0f * u;
            if (st->focus == 1 && !s->topbar_focus) {
                xmb_draw_glow(x + cw * 0.5f, btn_y + bpx * 0.5f,
                              44.0f * u, XMB_GLOW_CYAN_R,
                              XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.20f);
            }
            render_draw_text_face(RENDER_FONT_BODY, switch_txt,
                                  x + (cw - sw) * 0.5f, btn_y, bscale,
                                  st->focus == 1 && !s->topbar_focus
                                      ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R,
                                  st->focus == 1 && !s->topbar_focus
                                      ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G,
                                  st->focus == 1 && !s->topbar_focus
                                      ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B,
                                  0.95f);
        }
    }

    /* ── Right top: Account Details ── */
    {
        float x = right_x, y = content_top, cw = right_w;
        float ch = avail_h * 0.52f;
        float pad = 24.0f * u;
        float hscale = xmb_font_scale(20.0f, u);
        float hpx = (float)render_font_size(hscale);
        float icon = 22.0f * u;
        float grid_y, col_w, row_h;
        struct { const char *label; const char *value; } fields[6] = {
            { "Full Name", name },
            { "Nickname", handle },
            { "Email Address", "Not linked" },
            { "Region & Time Zone", zone },
            { "Member Since", st->member_since[0] ? st->member_since : "--" },
            { "Primary Handheld", model }
        };

        profile_panel(x, y, cw, ch, radius, u);
        shell_icons_draw_icon(s, SHELL_ICON_PROFILE, x + pad,
                              y + pad - 2.0f * u, icon,
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                              1.0f);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_ACCOUNT_DETAILS), x + pad + icon + 10.0f * u,
                              y + pad, hscale, XMB_ON_SURF_R,
                              XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        grid_y = y + pad + hpx + 14.0f * u;
        render_draw_rect(x + pad, grid_y, cw - pad * 2.0f, 1.0f * u,
                         XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                         XMB_OUTLINE_VAR_B, 0.50f);
        grid_y += 14.0f * u;
        col_w = (cw - pad * 2.0f) * 0.5f;
        row_h = (y + ch - pad - grid_y) / 3.0f;
        for (int i = 0; i < 6; i++) {
            float fx = x + pad + (float)(i % 2) * col_w;
            float fy = grid_y + (float)(i / 2) * row_h;
            profile_draw_field(fx, fy, col_w - 14.0f * u,
                               fields[i].label, fields[i].value, u);
        }
    }

    /* ── Right bottom: Privacy & Cloud Sync ── */
    {
        float x = right_x;
        float y = content_top + avail_h * 0.52f + gap;
        float cw = right_w;
        float ch = (content_top + avail_h) - y;
        float pad = 24.0f * u;
        float hscale = xmb_font_scale(20.0f, u);
        float hpx = (float)render_font_size(hscale);
        float icon = 22.0f * u;
        float rows_top, row_h;

        profile_panel(x, y, cw, ch, radius, u);
        shell_icons_draw_icon(s, SHELL_ICON_NETWORK, x + pad,
                              y + pad - 2.0f * u, icon,
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                              1.0f);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                              shell_str(SHELL_STR_PRIVACY_CLOUD_SYNC),
                              x + pad + icon + 10.0f * u, y + pad, hscale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              1.0f);
        rows_top = y + pad + hpx + 14.0f * u;
        render_draw_rect(x + pad, rows_top, cw - pad * 2.0f, 1.0f * u,
                         XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                         XMB_OUTLINE_VAR_B, 0.50f);
        row_h = (y + ch - pad - rows_top) / 3.0f;
        for (int i = 0; i < 3; i++) {
            const char *title, *detail;
            float ry = rows_top + (float)i * row_h;
            float tscale = xmb_font_scale(14.5f, u);
            float dscale = xmb_font_scale(11.5f, u);
            float tpx = (float)render_font_size(tscale);
            float tw = 46.0f * u;
            float th = 24.0f * u;
            float tx = x + pad;
            float max_text_w = cw - pad * 2.0f - tw - 18.0f * u;
            bool focused = (st->focus == 2 + i) && !s->topbar_focus;

            profile_toggle_text(i, &title, &detail);
            if (focused) {
                render_draw_rect_rounded(x + pad * 0.45f,
                                         ry + 4.0f * u,
                                         cw - pad * 0.9f,
                                         row_h - 8.0f * u,
                                         12.0f * u,
                                         XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                         XMB_SURF_HIGH_B, 0.45f);
                render_draw_rect_rounded_lines(x + pad * 0.45f,
                                               ry + 4.0f * u,
                                               cw - pad * 0.9f,
                                               row_h - 8.0f * u,
                                               12.0f * u, 1.5f * u,
                                               XMB_FOCUS_R, XMB_FOCUS_G,
                                               XMB_FOCUS_B, 0.65f);
            }
            if (i > 0)
                render_draw_rect(tx, ry, cw - pad * 2.0f, 1.0f * u,
                                 XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                 XMB_OUTLINE_VAR_B, 0.35f);
            render_draw_text_face_clipped(RENDER_FONT_BODY, title, tx,
                                          ry + 9.0f * u, tscale, max_text_w,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B, 1.0f);
            render_draw_text_face_clipped(RENDER_FONT_BODY, detail, tx,
                                          ry + 9.0f * u + tpx + 2.0f * u,
                                          dscale, max_text_w,
                                          XMB_ON_SURF_VAR_R,
                                          XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.95f);
            profile_draw_toggle(x + cw - pad - tw,
                                ry + (row_h - th) * 0.5f,
                                tw, th, st->toggles[i], u);
        }
    }
}

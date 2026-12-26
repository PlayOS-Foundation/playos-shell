/**
 * screen_media.c — OpenXMB Media launcher screen (Stitch Media)
 *
 * Media & Entertainment app strip (All Media, Plex, YouTube, Spotify, Twitch,
 * Jellyfin, Captures), hero subtitle/title for the selected tile, and three
 * quick-launch subcards (Resume, Watchlist, Audio & HDR). Media apps are
 * placeholders: A shows a coming-soon toast; Captures opens the screenshot
 * Gallery. B returns to Home.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "raylib.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MEDIA_TILE_UNSEL   144.0f
#define MEDIA_TILE_SEL     176.0f
#define MEDIA_TILE_GAP     16.0f
#define MEDIA_SUBCARD_W    768.0f

enum media_icon_id {
    MI_ALL = 0,
    MI_PLEX,
    MI_YOUTUBE,
    MI_SPOTIFY,
    MI_TWITCH,
    MI_JELLYFIN,
    MI_CAPTURES
};

struct media_tile_desc {
    const char *label;
    const char *title;
    const char *sub;
    int         icon;
};

static const struct media_tile_desc k_tiles[7] = {
    { "All Media", "ALL MEDIA",
      "Streaming Apps, Local Video & Handheld Captures", MI_ALL },
    { "Plex", "PLEX",
      "Home Server • 4K HDR Direct Play • 12 New Episodes", MI_PLEX },
    { "YouTube", "YOUTUBE",
      "1080p60 • Subscriptions & Handheld Reviews", MI_YOUTUBE },
    { "Spotify", "SPOTIFY",
      "Background Audio Ready • Synthwave Focus Mix", MI_SPOTIFY },
    { "Twitch", "TWITCH",
      "Live Channels • 6 Followed Streams Online", MI_TWITCH },
    { "Jellyfin", "JELLYFIN",
      "Local NAS • Hardware VAAPI Decode Active", MI_JELLYFIN },
    { "Captures", "CAPTURES",
      "48 Screenshots & 14 Gameplay Clips • 18.4 GB", MI_CAPTURES }
};

static const char *const k_sub_titles[3] = {
    "Resume", "Watchlist", "Audio & HDR"
};
static const char *const k_sub_details[3] = {
    "S02E04 • 18m remaining",
    "9 queued items",
    "Spatial Stereo • 60Hz"
};

static float
media_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void
media_upper_copy(const char *in, char *out, size_t outsz)
{
    size_t i = 0;
    if (!out || outsz == 0)
        return;
    if (!in)
        in = "";
    for (; in[i] && i + 1 < outsz; i++)
        out[i] = (char)toupper((unsigned char)in[i]);
    out[i] = '\0';
}

static void
media_draw_icon_shape(int kind, float cx, float cy, float sz,
                      float r, float g, float b, float a)
{
    float h = sz * 0.5f;
    float th = sz * 0.085f;

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE) {
        const char *ln = NULL;

        switch (kind) {
        case MI_ALL:     ln = "layout-grid"; break;
        case MI_PLEX:    ln = "server"; break;
        case MI_YOUTUBE: ln = "monitor-play"; break;
        case MI_SPOTIFY: ln = "audio-lines"; break;
        case MI_TWITCH:  ln = "tv"; break;
        case MI_JELLYFIN: ln = "film"; break;
        case MI_CAPTURES: ln = "camera"; break;
        default: break;
        }
        if (ln && shell_icons_draw_lucide(ln, cx - sz * 0.5f,
                                          cy - sz * 0.5f, sz, r, g, b, a))
            return;
    }

    switch (kind) {
    case MI_ALL:
        for (int i = 0; i < 4; i++) {
            float x = cx - h * 0.72f + (float)(i % 2) * h * 0.86f;
            float y = cy - h * 0.72f + (float)(i / 2) * h * 0.86f;
            render_draw_rect_rounded_lines(x, y, h * 0.58f, h * 0.58f,
                                           h * 0.12f, th, r, g, b, a);
        }
        break;
    case MI_PLEX:
        render_draw_rect_rounded_lines(cx - h * 0.78f, cy - h * 0.62f,
                                       sz * 0.78f, sz * 0.62f,
                                       h * 0.16f, th, r, g, b, a);
        render_draw_triangle(cx - h * 0.18f, cy - h * 0.34f,
                             cx - h * 0.18f, cy + h * 0.34f,
                             cx + h * 0.34f, cy,
                             r, g, b, a);
        break;
    case MI_YOUTUBE:
        render_draw_rect_rounded(cx - h * 0.85f, cy - h * 0.58f,
                                 sz * 0.85f, sz * 0.58f, h * 0.17f,
                                 r, g, b, 0.20f * a);
        render_draw_rect_rounded_lines(cx - h * 0.85f, cy - h * 0.58f,
                                       sz * 0.85f, sz * 0.58f,
                                       h * 0.17f, th, r, g, b, a);
        render_draw_triangle(cx - h * 0.16f, cy - h * 0.30f,
                             cx - h * 0.16f, cy + h * 0.30f,
                             cx + h * 0.30f, cy,
                             r, g, b, a);
        break;
    case MI_SPOTIFY:
        render_draw_ring(cx, cy, h * 0.78f - th * 0.5f,
                         h * 0.78f + th * 0.5f, 0.0f, 360.0f,
                         r, g, b, a);
        for (int i = 0; i < 3; i++) {
            float yy = cy - h * 0.28f + (float)i * h * 0.28f;
            float ww = h * (0.34f + (float)i * 0.10f);
            render_draw_line(cx - ww, yy + h * 0.05f * (float)i,
                             cx + ww, yy - h * 0.06f * (float)i,
                             th * 0.85f, r, g, b, a);
        }
        break;
    case MI_TWITCH:
        render_draw_rect_rounded_lines(cx - h * 0.78f, cy - h * 0.68f,
                                       sz * 0.78f, sz * 0.60f,
                                       h * 0.14f, th, r, g, b, a);
        render_draw_line(cx - h * 0.34f, cy + h * 0.26f,
                         cx - h * 0.52f, cy + h * 0.62f,
                         th, r, g, b, a);
        render_draw_line(cx - h * 0.52f, cy + h * 0.62f,
                         cx - h * 0.10f, cy + h * 0.26f,
                         th, r, g, b, a);
        render_draw_line(cx - h * 0.22f, cy - h * 0.34f,
                         cx - h * 0.22f, cy + h * 0.10f,
                         th, r, g, b, a);
        render_draw_line(cx + h * 0.16f, cy - h * 0.34f,
                         cx + h * 0.16f, cy + h * 0.10f,
                         th, r, g, b, a);
        break;
    case MI_JELLYFIN:
        render_draw_rect_rounded_lines(cx - h * 0.78f, cy - h * 0.68f,
                                       sz * 0.78f, sz * 0.36f,
                                       h * 0.10f, th, r, g, b, a);
        render_draw_rect_rounded_lines(cx - h * 0.78f, cy + h * 0.04f,
                                       sz * 0.78f, sz * 0.36f,
                                       h * 0.10f, th, r, g, b, a);
        render_draw_circle(cx - h * 0.50f, cy - h * 0.50f, th * 0.62f,
                           r, g, b, a);
        render_draw_circle(cx - h * 0.50f, cy + h * 0.22f, th * 0.62f,
                           r, g, b, a);
        break;
    default:
        render_draw_rect_rounded_lines(cx - h * 0.78f, cy - h * 0.62f,
                                       sz * 0.78f, sz * 0.62f,
                                       h * 0.12f, th, r, g, b, a);
        render_draw_circle(cx - h * 0.28f, cy - h * 0.18f, h * 0.16f,
                           r, g, b, a);
        render_draw_line(cx - h * 0.56f, cy + h * 0.36f,
                         cx - h * 0.04f, cy - h * 0.12f,
                         th, r, g, b, a);
        render_draw_line(cx - h * 0.04f, cy - h * 0.12f,
                         cx + h * 0.52f, cy + h * 0.36f,
                         th, r, g, b, a);
        break;
    }
}

static void
media_draw_tile(struct playos_shell *s, int idx, float cx, float cy,
                float u, float focus)
{
    const struct media_tile_desc *td = &k_tiles[idx];
    float f = media_clampf(focus, 0.0f, 1.0f);
    float sz = (MEDIA_TILE_UNSEL +
                (MEDIA_TILE_SEL - MEDIA_TILE_UNSEL) * f) * u;
    float left = cx - sz * 0.5f;
    float top = cy - sz * 0.5f;
    float radius = 16.0f * u;
    float card_a = 0.82f + 0.16f * f;
    float circle_d = (48.0f + 12.0f * f) * u;
    float label_scale = xmb_font_scale(11.0f, u);
    float label_px = (float)render_font_size(label_scale);
    float iy = cy - 16.0f * u;
    float icon_sz = circle_d * 0.48f;

    if (f > 0.01f) {
        xmb_draw_glow(cx, cy, sz * 0.82f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.45f * f);
        for (int k = 1; k <= 5; k++) {
            float grow = 3.5f * u * f * (float)k;
            render_draw_rect_rounded(left - grow, top - grow,
                                     sz + 2.0f * grow, sz + 2.0f * grow,
                                     radius + grow,
                                     XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                     XMB_GLOW_CYAN_B, 0.022f * f);
        }
    }
    render_draw_rect_rounded(left, top, sz, sz, radius,
                             ui_lerpf(XMB_SURF_CONT_R, XMB_SURF_HIGH_R, f),
                             ui_lerpf(XMB_SURF_CONT_G, XMB_SURF_HIGH_G, f),
                             ui_lerpf(XMB_SURF_CONT_B, XMB_SURF_HIGH_B, f),
                             card_a);
    render_draw_circle(cx, iy, circle_d * 0.5f,
                       XMB_SURF_HIGH_R, XMB_SURF_HIGH_G, XMB_SURF_HIGH_B,
                       0.90f);
    render_draw_ring(cx, iy, circle_d * 0.5f - 1.2f * u,
                     circle_d * 0.5f + 1.2f * u, 0.0f, 360.0f,
                     ui_lerpf(XMB_OUTLINE_VAR_R, XMB_FOCUS_R, f),
                     ui_lerpf(XMB_OUTLINE_VAR_G, XMB_FOCUS_G, f),
                     ui_lerpf(XMB_OUTLINE_VAR_B, XMB_FOCUS_B, f),
                     ui_lerpf(0.85f, 0.95f, f));

    if (td->icon == MI_CAPTURES) {
        shell_icons_draw_icon(s, SHELL_ICON_SCREENSHOT,
                              cx - icon_sz * 0.5f, iy - icon_sz * 0.5f,
                              icon_sz,
                              ui_lerpf(XMB_ON_SURF_VAR_R, XMB_FOCUS_R, f),
                              ui_lerpf(XMB_ON_SURF_VAR_G, XMB_FOCUS_G, f),
                              ui_lerpf(XMB_ON_SURF_VAR_B, XMB_FOCUS_B, f),
                              0.95f);
    } else {
        media_draw_icon_shape(td->icon, cx, iy, icon_sz,
                              ui_lerpf(XMB_ON_SURF_VAR_R, XMB_FOCUS_R, f),
                              ui_lerpf(XMB_ON_SURF_VAR_G, XMB_FOCUS_G, f),
                              ui_lerpf(XMB_ON_SURF_VAR_B, XMB_FOCUS_B, f),
                              0.95f);
    }

    {
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM,
                                          td->label, label_scale);
        float ly = iy + circle_d * 0.5f + 12.0f * u;
        float max_w = sz - 16.0f * u;
        if (tw > max_w)
            tw = max_w;
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, td->label,
                                      cx - tw * 0.5f, ly, label_scale,
                                      max_w,
                                      ui_lerpf(XMB_ON_SURF_VAR_R,
                                               XMB_ON_SURF_R, f),
                                      ui_lerpf(XMB_ON_SURF_VAR_G,
                                               XMB_ON_SURF_G, f),
                                      ui_lerpf(XMB_ON_SURF_VAR_B,
                                               XMB_ON_SURF_B, f),
                                      0.98f);
        (void)label_px;
    }
    render_draw_rect_rounded_lines(left, top, sz, sz, radius,
                                   ui_lerpf(1.0f, 2.0f, f) * u,
                                   ui_lerpf(XMB_OUTLINE_VAR_R,
                                            XMB_FOCUS_R, f),
                                   ui_lerpf(XMB_OUTLINE_VAR_G,
                                            XMB_FOCUS_G, f),
                                   ui_lerpf(XMB_OUTLINE_VAR_B,
                                            XMB_FOCUS_B, f),
                                   ui_lerpf(0.85f, 0.95f, f));
}

static void
media_draw_subcard_icon(int idx, float cx, float cy, float sz,
                        float r, float g, float b, float a)
{
    float h = sz * 0.5f;
    float th = sz * 0.09f;

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE) {
        static const char *const names[3] = {
            "circle-play", "list-video", "headphones"
        };
        if (idx >= 0 && idx < 3 &&
            shell_icons_draw_lucide(names[idx], cx - sz * 0.5f,
                                    cy - sz * 0.5f, sz, r, g, b, a))
            return;
    }

    if (idx == 0) {
        render_draw_ring(cx, cy, h * 0.82f - th * 0.5f,
                         h * 0.82f + th * 0.5f, 0.0f, 360.0f,
                         r, g, b, a);
        render_draw_triangle(cx - h * 0.20f, cy - h * 0.34f,
                             cx - h * 0.20f, cy + h * 0.34f,
                             cx + h * 0.38f, cy, r, g, b, a);
    } else if (idx == 1) {
        for (int i = 0; i < 3; i++) {
            float yy = cy - h * 0.42f + (float)i * h * 0.42f;
            render_draw_circle(cx - h * 0.55f, yy, th * 0.6f, r, g, b, a);
            render_draw_line(cx - h * 0.28f, yy, cx + h * 0.62f, yy,
                             th, r, g, b, a);
        }
    } else {
        render_draw_circle(cx - h * 0.14f, cy, h * 0.32f, r, g, b, a);
        render_draw_ring(cx - h * 0.14f, cy, h * 0.58f - th * 0.4f,
                         h * 0.58f + th * 0.4f, -50.0f, 50.0f,
                         r, g, b, a);
        render_draw_ring(cx - h * 0.14f, cy, h * 0.80f - th * 0.4f,
                         h * 0.80f + th * 0.4f, -46.0f, 46.0f,
                         r, g, b, a);
    }
}

static void
media_draw_subcards(struct playos_shell *s, float u, float x_left,
                    float y_top, float total_w, float h, int focus_mode,
                    int selected)
{
    float gap = 16.0f * u;
    float cw = (total_w - gap * 2.0f) / 3.0f;
    float pad = 16.0f * u;
    float icon_sz = 26.0f * u;
    float title_scale = xmb_font_scale(15.0f, u);
    float detail_scale = xmb_font_scale(10.8f, u);
    float title_px = (float)render_font_size(title_scale);
    float detail_px = (float)render_font_size(detail_scale);

    for (int i = 0; i < 3; i++) {
        float x = x_left + (float)i * (cw + gap);
        bool sel = (i == selected);
        bool focused = focus_mode && sel;
        float br = focused ? XMB_FOCUS_R : (sel ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R);
        float bg = focused ? XMB_FOCUS_G : (sel ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G);
        float bb = focused ? XMB_FOCUS_B : (sel ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B);
        float ir = sel ? XMB_FOCUS_R : XMB_ON_SURF_VAR_R;
        float ig = sel ? XMB_FOCUS_G : XMB_ON_SURF_VAR_G;
        float ib = sel ? XMB_FOCUS_B : XMB_ON_SURF_VAR_B;

        if (sel) {
            xmb_draw_glow(x + cw * 0.5f, y_top + h * 0.5f,
                          h * 1.15f, XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                          XMB_GLOW_CYAN_B, focused ? 0.26f : 0.16f);
        }
        render_draw_rect_rounded(x, y_top, cw, h, 14.0f * u,
                                 sel ? XMB_SURF_HIGH_R : XMB_SURF_CONT_R,
                                 sel ? XMB_SURF_HIGH_G : XMB_SURF_CONT_G,
                                 sel ? XMB_SURF_HIGH_B : XMB_SURF_CONT_B,
                                 sel ? 0.82f : 0.66f);
        render_draw_rect_rounded_lines(x, y_top, cw, h, 14.0f * u,
                                       (sel ? 1.5f : 1.0f) * u,
                                       br, bg, bb,
                                       sel ? 0.78f : 0.70f);

        media_draw_subcard_icon(i, x + pad + icon_sz * 0.5f,
                                y_top + h * 0.5f, icon_sz,
                                ir, ig, ib, 0.96f);
        {
            float tx = x + pad + icon_sz + 12.0f * u;
            float max_w = cw - (tx - x) - 26.0f * u;
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          k_sub_titles[i], tx,
                                          y_top + (h - title_px - detail_px -
                                                   3.0f * u) * 0.5f,
                                          title_scale, max_w,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B, 0.98f);
            render_draw_text_face_clipped(RENDER_FONT_BODY,
                                          k_sub_details[i], tx,
                                          y_top + (h - title_px - detail_px -
                                                   3.0f * u) * 0.5f
                                              + title_px + 3.0f * u,
                                          detail_scale, max_w,
                                          XMB_ON_SURF_VAR_R,
                                          XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.92f);
        }
        {
            float chx = x + cw - pad - 4.0f * u;
            float chy = y_top + h * 0.5f;
            float cs = 8.0f * u;
            float cth = 2.0f * u;
            float cr = sel ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R;
            float cg = sel ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G;
            float cb = sel ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B;
            render_draw_line(chx - cs, chy - cs, chx, chy, cth,
                             cr, cg, cb, 0.90f);
            render_draw_line(chx, chy, chx - cs, chy + cs, cth,
                             cr, cg, cb, 0.90f);
        }
    }
    (void)s;
}

void
screen_media_enter(struct playos_shell *s)
{
    struct shell_media_state *st = &s->media;
    if (!st->initialized) {
        st->tile = 1;            /* Plex, like the Stitch design */
        st->tile_pos = (float)st->tile;
        st->focus = 0;
        st->sub = 0;
        st->initialized = true;
    }
}

bool
screen_media_busy(const struct playos_shell *s)
{
    if (!s || s->reduce_motion)
        return false;
    return fabsf(s->media.tile_pos - (float)s->media.tile) > 0.002f;
}

bool
screen_media_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_media_update(struct playos_shell *s)
{
    struct shell_media_state *st = &s->media;
    float dt;

    if (s->is_suspended)
        return;

    dt = (float)s->frame_time;
    if (!(dt > 0.0f) || dt > 0.1f)
        dt = 1.0f / 60.0f;
    if (s->reduce_motion)
        st->tile_pos = (float)st->tile;
    else
        st->tile_pos += ((float)st->tile - st->tile_pos)
                        * (1.0f - expf(-dt / 0.09f));

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        shell_toast_push(s, "Media search is coming soon", 2.0);
        return;
    }

    if (st->focus == 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            st->tile = (st->tile + 6) % 7;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            st->tile = (st->tile + 1) % 7;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            shell_topbar_focus_enter(s);
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            st->focus = 1;
            st->sub = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (st->tile == 6) {
                shell_switch_screen(s, SCREEN_GALLERY);
                return;
            }
            {
                char msg[96];
                snprintf(msg, sizeof(msg), "%s is coming soon",
                         k_tiles[st->tile].label);
                shell_toast_push(s, msg, 2.2);
            }
        }
    } else {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            st->sub = (st->sub + 2) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            st->sub = (st->sub + 1) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            st->focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            static const char *const toasts[3] = {
                "Nothing to resume",
                "Watchlist is empty",
                "Audio & HDR settings are coming soon"
            };
            shell_toast_push(s, toasts[st->sub], 2.2);
        }
    }
}

void
screen_media_draw(struct playos_shell *s)
{
    struct shell_media_state *st = &s->media;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    float label_scale, label_px, label_y;
    float row_cy, gap_tiles, x_cursor;
    float hero_y, meta_scale, meta_px, title_scale, title_px, sub_y;
    float content_w, sub_w, sub_h;
    const struct media_tile_desc *td;

    if (w <= 0.0f || h <= 0.0f)
        return;

    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    content_w = w - 2.0f * safe_x;
    td = &k_tiles[st->tile];

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    label_scale = xmb_font_scale(12.0f, u);
    label_px = (float)render_font_size(label_scale);
    label_y = safe_y + 84.0f * u;
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM,
                          "MEDIA & ENTERTAINMENT", safe_x, label_y,
                          label_scale, XMB_ON_SURF_VAR_R,
                          XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);

    row_cy = label_y + label_px + 14.0f * u + MEDIA_TILE_SEL * u * 0.5f;
    gap_tiles = MEDIA_TILE_GAP * u;
    x_cursor = safe_x;
    for (int i = 0; i < 7; i++) {
        float focus = s->topbar_focus ? 0.0f
                    : media_clampf(1.0f - fabsf((float)i - st->tile_pos),
                                   0.0f, 1.0f);
        float sz = (MEDIA_TILE_UNSEL +
                    (MEDIA_TILE_SEL - MEDIA_TILE_UNSEL) * focus) * u;
        float cx = x_cursor + sz * 0.5f;
        if (cx + sz * 0.5f >= 0.0f && cx - sz * 0.5f <= w)
            media_draw_tile(s, i, cx, row_cy, u, focus);
        x_cursor += sz + gap_tiles;
    }

    hero_y = row_cy + MEDIA_TILE_SEL * u * 0.5f + 24.0f * u;
    meta_scale = xmb_font_scale(12.0f, u);
    meta_px = (float)render_font_size(meta_scale);
    title_scale = xmb_font_scale(38.0f, u);
    title_px = (float)render_font_size(title_scale);
    {
        char sub_upper[160];
        float dot_r = 3.5f * u;
        float dot_x = safe_x + dot_r;
        float dot_y = hero_y + meta_px * 0.5f;
        float tx = safe_x + 16.0f * u;

        media_upper_copy(td->sub, sub_upper, sizeof(sub_upper));
        xmb_draw_glow(dot_x, dot_y, dot_r * 2.6f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.55f);
        render_draw_circle(dot_x, dot_y, dot_r, XMB_PRIMARY_R,
                           XMB_PRIMARY_G, XMB_PRIMARY_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, sub_upper,
                                      tx, hero_y, meta_scale,
                                      w - safe_x - tx,
                                      XMB_PRIMARY_R, XMB_PRIMARY_G,
                                      XMB_PRIMARY_B, 0.98f);
    }
    render_draw_text_face(RENDER_FONT_DISPLAY, td->title,
                          safe_x, hero_y + meta_px + 5.0f * u,
                          title_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                          XMB_ON_SURF_B, 1.0f);

    sub_w = MEDIA_SUBCARD_W * u;
    if (sub_w > content_w)
        sub_w = content_w;
    sub_h = 72.0f * u;
    sub_y = hero_y + meta_px + 5.0f * u + title_px + 22.0f * u;
    media_draw_subcards(s, u, safe_x, sub_y, sub_w, sub_h,
                        st->focus == 1 && !s->topbar_focus,
                        s->topbar_focus ? -1 : st->sub);
}

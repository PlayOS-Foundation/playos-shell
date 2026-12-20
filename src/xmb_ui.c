/**
 * xmb_ui.c — shared OpenXMB render helpers (Sprint 68)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "xmb_ui.h"
#include "xmb_layout.h"
#include "ui_metrics.h"
#include "shell_hud.h"
#include "shell_bar.h"
#include "shell_effects.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "playos/playos_system.h"
#include "raylib.h"

#include <math.h>
#include <string.h>

static Texture2D s_glow_tex;
static int s_glow_tried;

static const struct xmb_backdrop_cfg k_home_backdrop_cfg = {
    .wave_count = 12,
    .wave_base_frac = 0.54f,
    .wave_spacing = 12.0f,
    .wave_freq_a = 0.0031f,
    .wave_freq_b_scale = 0.5f,
    .wave_phase_mul = 0.7f,
    .wave_alpha_base = 0.08f,
    .wave_alpha_step = 0.045f,
    .wave_highlight = 5,
    .particle_count = 28,
    .glow_layer_count = 2,
    .glow_layers = {
        { 410.0f, 220.0f, 0.18f },
        { 300.0f, 170.0f, 0.10f },
    },
};


static float
xmb_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static Color
xmb_rgba(float r, float g, float b, float a)
{
    Color c;
    c.r = (unsigned char)(xmb_clampf(r, 0.0f, 1.0f) * 255.0f);
    c.g = (unsigned char)(xmb_clampf(g, 0.0f, 1.0f) * 255.0f);
    c.b = (unsigned char)(xmb_clampf(b, 0.0f, 1.0f) * 255.0f);
    c.a = (unsigned char)(xmb_clampf(a, 0.0f, 1.0f) * 255.0f);
    return c;
}

void
xmb_glow_ensure(void)
{
    if (s_glow_tried)
        return;
    s_glow_tried = 1;
    {
        Image img = GenImageGradientRadial(256, 256, 0.0f, WHITE, BLANK);
        s_glow_tex = LoadTextureFromImage(img);
        UnloadImage(img);
    }
}

Texture2D
xmb_glow_texture(void)
{
    xmb_glow_ensure();
    return s_glow_tex;
}

void
xmb_ui_unload(void)
{
    if (s_glow_tex.id != 0) {
        UnloadTexture(s_glow_tex);
        s_glow_tex = (Texture2D){ 0 };
    }
    s_glow_tried = 0;
}

void
xmb_draw_glow_ellipse(float cx, float cy, float rx, float ry,
                      float r, float g, float b, float a)
{
    xmb_glow_ensure();
    if (s_glow_tex.id == 0 || rx <= 0.0f || ry <= 0.0f)
        return;
    DrawTexturePro(s_glow_tex,
                   (Rectangle){ 0.0f, 0.0f, (float)s_glow_tex.width,
                                (float)s_glow_tex.height },
                   (Rectangle){ cx - rx, cy - ry, rx * 2.0f, ry * 2.0f },
                   (Vector2){ 0.0f, 0.0f }, 0.0f,
                   xmb_rgba(r, g, b, a));
}

void
xmb_draw_glow(float cx, float cy, float radius,
              float r, float g, float b, float a)
{
    xmb_draw_glow_ellipse(cx, cy, radius, radius, r, g, b, a);
}

void
xmb_draw_backdrop_at(struct playos_shell *s, float u,
                     const struct xmb_backdrop_cfg *cfg,
                     float glow_cx, float glow_cy)
{
    float w, h;

    if (!s || !cfg)
        return;
    w = (float)s->output_width;
    h = (float)s->output_height;

    render_draw_rect_gradient_v(0.0f, 0.0f, w, h * 0.5f,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                1.0f,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B, 1.0f);
    render_draw_rect_gradient_v(0.0f, h * 0.5f, w, h * 0.5f,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B, 1.0f,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                1.0f);
    if (shell_effects_enabled(s))
        shell_effects_draw_xmb_waves(s, u, cfg);
    xmb_glow_ensure();
    for (int i = 0; i < cfg->glow_layer_count && i < 2; i++) {
        xmb_draw_glow_ellipse(glow_cx, glow_cy,
                              cfg->glow_layers[i].rx * u,
                              cfg->glow_layers[i].ry * u,
                              XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                              XMB_GLOW_CYAN_B,
                              cfg->glow_layers[i].alpha);
    }
}

void
xmb_draw_backdrop(struct playos_shell *s, float u,
                  const struct xmb_backdrop_cfg *cfg)
{
    if (!s)
        return;
    xmb_draw_backdrop_at(s, u, cfg, (float)s->output_width * 0.5f,
                         (float)s->output_height * 0.5f);
}

void
xmb_draw_home_backdrop_at(struct playos_shell *s, float u,
                          float glow_cx, float glow_cy)
{
    struct xmb_backdrop_cfg cfg = k_home_backdrop_cfg;

    cfg.wave_r = XMB_GLOW_CYAN_R;
    cfg.wave_g = XMB_GLOW_CYAN_G;
    cfg.wave_b = XMB_GLOW_CYAN_B;
    xmb_draw_backdrop_at(s, u, &cfg, glow_cx, glow_cy);
}

void
xmb_draw_home_backdrop(struct playos_shell *s, float u)
{
    struct xmb_backdrop_cfg cfg = k_home_backdrop_cfg;

    cfg.wave_r = XMB_GLOW_CYAN_R;
    cfg.wave_g = XMB_GLOW_CYAN_G;
    cfg.wave_b = XMB_GLOW_CYAN_B;
    xmb_draw_backdrop(s, u, &cfg);
}

static float
xmb_footer_badge_text_width(float u, const char *badge)
{
    return render_text_width_face(RENDER_FONT_MONO, badge ? badge : "",
                                  xmb_font_scale(15.0f, u));
}

float
xmb_footer_measure_badge(float u, const char *badge, int pill)
{
    return xmb_footer_badge_width(u, xmb_footer_badge_text_width(u, badge),
                                  pill);
}

float
xmb_footer_measure_label(float u, const char *label)
{
    return render_text_width_face(RENDER_FONT_BODY_MEDIUM,
                                  label ? label : "",
                                  xmb_font_scale(17.0f, u));
}

float
xmb_footer_measure_item(float u, const char *badge, const char *label,
                        int pill)
{
    return xmb_footer_item_width(u, xmb_footer_badge_text_width(u, badge),
                                 xmb_footer_measure_label(u, label), pill);
}

void
xmb_draw_footer_item(float x, float cy, float u,
                     const char *badge, const char *label,
                     const struct xmb_footer_item_cfg *cfg)
{
    float lscale, lpx, lab_scale, lab_px;
    float badge_tw, label_tw, tw, bcx;
    struct xmb_footer_item_layout lay;

    if (!cfg)
        return;
    if (!badge) badge = "";
    if (!label) label = "";

    lscale = xmb_font_scale(15.0f, u);
    lpx = (float)render_font_size(lscale);
    lab_scale = xmb_font_scale(17.0f, u);
    lab_px = (float)render_font_size(lab_scale);
    badge_tw = xmb_footer_badge_text_width(u, badge);
    label_tw = xmb_footer_measure_label(u, label);
    lay = xmb_footer_layout_item(x, cy, u, badge_tw, label_tw, cfg->pill);
    tw = badge_tw;
    bcx = lay.badge_cx;
    (void)lay.badge_w;

    render_draw_text_face(RENDER_FONT_MONO, badge,
                          bcx - tw * 0.5f, cy - lpx * 0.50f, lscale,
                          cfg->primary ? XMB_FOCUS_R : XMB_ON_SURF_R,
                          cfg->primary ? XMB_FOCUS_G : XMB_ON_SURF_G,
                          cfg->primary ? XMB_FOCUS_B : XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          lay.label_x, cy - lab_px * 0.50f, lab_scale,
                          cfg->label_r, cfg->label_g, cfg->label_b, 1.0f);
}

void
xmb_draw_text_glow_face(int face, const char *text, float x, float y,
                        float scale, float r, float g, float b, float alpha)
{
    static const float dirs[8][2] = {
        { 1.0f, 0.0f }, { -1.0f, 0.0f },
        { 0.0f, 1.0f }, { 0.0f, -1.0f },
        { 0.707f, 0.707f }, { -0.707f, 0.707f },
        { 0.707f, -0.707f }, { -0.707f, -0.707f }
    };
    float px, rad;

    if (!text || !text[0] || alpha <= 0.0f)
        return;
    px = (float)render_font_size(scale);
    rad = px * 0.07f;
    if (rad < 1.0f)
        rad = 1.0f;
    for (int layer = 0; layer < 2; layer++) {
        float rr = rad * (layer == 0 ? 1.0f : 1.8f);
        float aa = alpha * (layer == 0 ? 0.55f : 0.25f);

        for (int i = 0; i < 8; i++)
            render_draw_text_face(face, text,
                                  x + dirs[i][0] * rr,
                                  y + dirs[i][1] * rr,
                                  scale, r, g, b, aa);
    }
}

/* Glowing capsule backfill behind a focused top-bar item. Drawn before the
 * label/icon so selection is readable at a glance without hiding the text. */
void
xmb_draw_selection_backfill(float x, float y, float w, float h, float radius,
                            float u, float pulse)
{
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float r = XMB_GLOW_CYAN_R;
    float g = XMB_GLOW_CYAN_G;
    float b = XMB_GLOW_CYAN_B;

    xmb_draw_glow_ellipse(cx, cy, w * 0.66f, h * 1.45f,
                          r, g, b, 0.28f + 0.06f * pulse);
    for (int k = 4; k >= 1; k--) {
        float grow = (float)k * 2.2f * u;

        render_draw_rect_rounded(x - grow, y - grow,
                                 w + 2.0f * grow, h + 2.0f * grow,
                                 radius + grow, r, g, b,
                                 0.035f + 0.008f * (float)(5 - k));
    }
    render_draw_rect_rounded(x, y, w, h, radius,
                             r, g, b, 0.16f + 0.025f * pulse);
    render_draw_rect_rounded(x + 1.5f * u, y + 1.5f * u,
                             w - 3.0f * u, h * 0.44f,
                             radius * 0.72f, 1.0f, 1.0f, 1.0f,
                             0.06f + 0.015f * pulse);
    render_draw_rect_rounded_lines(x, y, w, h, radius, 1.2f * u,
                                   r, g, b, 0.62f + 0.08f * pulse);
}

void
xmb_draw_topbar(struct playos_shell *s, float u, int selected_nav)
{
    float w = (float)s->output_width;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float pill_h = 42.0f * u;
    float x = safe_x;
    static const char *const nav[3] = { "Games", "Media", "Network" };
    float nav_scale = xmb_font_scale(17.0f, u);
    float nav_px = (float)render_font_size(nav_scale);
    float tele_x = shell_bar_draw_status(s, w - safe_x, safe_y, u);
    float settings_sz = 42.0f * u;
    float settings_x = tele_x - 16.0f * u - settings_sz;
    float settings_y = safe_y;
    float user_x;
    float pulse = 0.5f + 0.5f * sinf((float)s->elapsed_time * 2.4f);

    for (int i = 0; i < 3; i++) {
        float tw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          nav[i], nav_scale);
        float bw = tw + 32.0f * u;
        float by = safe_y + (pill_h - 34.0f * u) * 0.5f;
        float bh = 34.0f * u;
        int active = (i == 0);
        int selected = (selected_nav == i);

        if (s->current_screen == SCREEN_MEDIA)
            active = (i == 1);
        else if (s->current_screen == SCREEN_NETWORK)
            active = (i == 2);
        else if (s->current_screen == SCREEN_PROFILE ||
                 s->current_screen == SCREEN_SETTINGS)
            active = 0;
        if (selected_nav >= 0 && selected_nav <= 4)
            active = (selected_nav == i);

        if (selected)
            xmb_draw_selection_backfill(x, by, bw, bh, bh * 0.5f, u, pulse);
        if (selected)
            xmb_draw_text_glow_face(RENDER_FONT_DISPLAY, nav[i],
                                    x + 16.0f * u,
                                    by + (bh - nav_px) * 0.5f, nav_scale,
                                    XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                    XMB_GLOW_CYAN_B, 0.24f);
        render_draw_text_face(
            selected ? RENDER_FONT_DISPLAY : RENDER_FONT_DISPLAY_SEMIBOLD,
            nav[i], x + 16.0f * u,
            by + (bh - nav_px) * 0.5f, nav_scale,
            selected ? 1.0f : (active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R),
            selected ? 1.0f : (active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G),
            selected ? 1.0f : (active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B),
            selected ? 1.0f : (active ? 1.0f : 0.95f));
        x += bw + 16.0f * u;
    }

    /* Settings circle button. */
    {
        int selected = (selected_nav == 4);
        int active = (selected_nav < 0 &&
                      s->current_screen == SCREEN_SETTINGS);
        float isz = 24.0f * u;
        float ix = settings_x + (settings_sz - isz) * 0.5f;
        float iy = settings_y + (settings_sz - isz) * 0.5f;

        if (selected)
            xmb_draw_selection_backfill(settings_x, settings_y,
                                      settings_sz, settings_sz,
                                      settings_sz * 0.5f, u, pulse);
        if (selected) {
            static const float dirs[8][2] = {
                { 1.0f, 0.0f }, { -1.0f, 0.0f },
                { 0.0f, 1.0f }, { 0.0f, -1.0f },
                { 0.707f, 0.707f }, { -0.707f, 0.707f },
                { 0.707f, -0.707f }, { -0.707f, -0.707f }
            };
            for (int layer = 0; layer < 2; layer++) {
                float rr = (layer == 0 ? 1.8f : 3.2f) * u;
                float aa = layer == 0 ? 0.16f : 0.07f;

                for (int k = 0; k < 8; k++)
                    shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                                          ix + dirs[k][0] * rr,
                                          iy + dirs[k][1] * rr,
                                          isz, XMB_GLOW_CYAN_R,
                                          XMB_GLOW_CYAN_G,
                                          XMB_GLOW_CYAN_B, aa);
            }
        }
        shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                              ix, iy, isz,
                              selected ? 1.0f
                                       : (active ? XMB_ON_SURF_R
                                                 : XMB_ON_SURF_VAR_R),
                              selected ? 1.0f
                                       : (active ? XMB_ON_SURF_G
                                                 : XMB_ON_SURF_VAR_G),
                              selected ? 1.0f
                                       : (active ? XMB_ON_SURF_B
                                                 : XMB_ON_SURF_VAR_B),
                              selected ? 1.0f : 0.95f);
    }

    /* Active user mini pill. */
    {
        const char *pname = (s->profile_signed_in && s->profile_name[0])
                          ? s->profile_name : "Guest";
        float uscale = xmb_font_scale(15.0f, u);
        float upx = (float)render_font_size(uscale);
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, pname,
                                          uscale);
        float avatar = 30.0f * u;
        float uw = 16.0f * u * 2.0f + avatar + 8.0f * u + tw;
        float ux, uy = safe_y;
        float isz = 20.0f * u;

        int prof_active = (selected_nav == 3) ||
                          (selected_nav < 0 &&
                           s->current_screen == SCREEN_PROFILE);
        user_x = settings_x - 16.0f * u - uw;
        ux = user_x;
        s->topbar_user_x = user_x;
        s->topbar_user_y = safe_y;
        s->topbar_user_w = uw;
        s->topbar_user_h = pill_h;
        s->topbar_user_valid = true;
        if (selected_nav == 3)
            xmb_draw_selection_backfill(ux, uy, uw, pill_h,
                                      pill_h * 0.5f, u, pulse);
        {
            float av_cx = ux + 16.0f * u + avatar * 0.5f;
            float av_cy = uy + pill_h * 0.5f;
            shell_icons_draw_icon(s, SHELL_ICON_GAMES,
                                  av_cx - isz * 0.5f,
                                  av_cy - isz * 0.5f,
                                  isz,
                                  prof_active ? XMB_PRIMARY_R : XMB_FOCUS_R,
                                  prof_active ? XMB_PRIMARY_G : XMB_FOCUS_G,
                                  prof_active ? XMB_PRIMARY_B : XMB_FOCUS_B,
                                  0.98f);
        }
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, pname,
                              ux + 16.0f * u + avatar + 8.0f * u,
                              uy + (pill_h - upx) * 0.5f,
                              uscale,
                              prof_active ? XMB_PRIMARY_R : XMB_ON_SURF_R,
                              prof_active ? XMB_PRIMARY_G : XMB_ON_SURF_G,
                              prof_active ? XMB_PRIMARY_B : XMB_ON_SURF_B,
                              0.98f);
    }
    (void)safe_y;
}

void
xmb_draw_hint_row(struct playos_shell *s, float u,
                  const struct xmb_hint_item *items, int count)
{
    (void)s;
    (void)u;
    (void)items;
    (void)count;
}

void
xmb_draw_home_footer(struct playos_shell *s, float u, const char *a_label,
                      const char *y_label, const char *lr_label)
{
    (void)s;
    (void)u;
    (void)a_label;
    (void)y_label;
    (void)lr_label;
}

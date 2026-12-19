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
    .wave_r = XMB_GLOW_CYAN_R,
    .wave_g = XMB_GLOW_CYAN_G,
    .wave_b = XMB_GLOW_CYAN_B,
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

static int
xmb_circle_segments(float radius)
{
    int seg = (int)(radius * 1.1f);
    if (seg < 32) seg = 32;
    if (seg > 192) seg = 192;
    return seg;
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
xmb_draw_waves(struct playos_shell *s, float u,
               const struct xmb_backdrop_cfg *cfg)
{
    float w, h, design_w, base, time;
    int count;

    if (!s || !cfg)
        return;
    count = cfg->wave_count;
    if (count <= 0 || u <= 0.0f)
        return;

    w = (float)s->output_width;
    h = (float)s->output_height;
    design_w = w / u;
    base = h * cfg->wave_base_frac;
    time = (float)s->bg_anim_time * 0.48f;

    for (int i = 0; i < count; i++) {
        float amp = (62.0f + (float)i * 4.0f) * u;
        float phase = time + (float)i * 0.20f;
        float offset = base
                     + ((float)i - (float)count * 0.5f) * cfg->wave_spacing * u;
        float alpha = cfg->wave_alpha_base
                    + (float)(i % 3) * cfg->wave_alpha_step;
        float lw = (i == cfg->wave_highlight ? 2.2f : 1.3f) * u;
        float px = 0.0f, py = 0.0f;
        const int segs = 140;

        for (int k = 0; k <= segs; k++) {
            float xd = design_w * (float)k / (float)segs;
            float y = offset
                    + sinf(xd * cfg->wave_freq_a + phase) * amp
                    + cosf(xd * cfg->wave_freq_a * cfg->wave_freq_b_scale
                           - phase * cfg->wave_phase_mul) * amp * 0.45f;
            float xs = xd * u;
            if (k > 0)
                render_draw_line(px, py, xs, y, lw,
                                 cfg->wave_r, cfg->wave_g, cfg->wave_b,
                                 alpha);
            px = xs;
            py = y;
        }
    }

    if (cfg->particle_count > 0) {
        float at = (float)s->bg_anim_time;
        for (int i = 0; i < cfg->particle_count; i++) {
            float pr = ((float)(i % 3)) * 0.7f + 0.8f;
            float pa = 0.12f + (float)(i % 4) * 0.06f;
            float vx = 0.15f + (float)(i % 3) * 0.08f;
            float pxx = fmodf((float)((i * 97) % 1280) + at * 60.0f * vx,
                              1280.0f);
            float pyy = (float)((i * 53) % 720);
            render_draw_circle(pxx * u, pyy * u, pr * u,
                               XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                               pa);
        }
    }
}

void
xmb_draw_backdrop(struct playos_shell *s, float u,
                  const struct xmb_backdrop_cfg *cfg)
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
    xmb_draw_waves(s, u, cfg);
    xmb_glow_ensure();
    for (int i = 0; i < cfg->glow_layer_count && i < 2; i++) {
        xmb_draw_glow_ellipse(w * 0.5f, h * 0.5f,
                              cfg->glow_layers[i].rx * u,
                              cfg->glow_layers[i].ry * u,
                              XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                              XMB_GLOW_CYAN_B,
                              cfg->glow_layers[i].alpha);
    }
}

void
xmb_draw_home_backdrop(struct playos_shell *s, float u)
{
    xmb_draw_backdrop(s, u, &k_home_backdrop_cfg);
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
    float h, r, border;
    float lscale, lpx, lab_scale, lab_px;
    float badge_tw, label_tw, tw, bw, bcx;
    struct xmb_footer_item_layout lay;

    if (!cfg)
        return;
    if (!badge) badge = "";
    if (!label) label = "";

    h = XMB_HINT_CIRCLE * u;
    r = h * 0.5f;
    border = 1.0f * u;
    lscale = xmb_font_scale(15.0f, u);
    lpx = (float)render_font_size(lscale);
    lab_scale = xmb_font_scale(17.0f, u);
    lab_px = (float)render_font_size(lab_scale);
    badge_tw = xmb_footer_badge_text_width(u, badge);
    label_tw = xmb_footer_measure_label(u, label);
    lay = xmb_footer_layout_item(x, cy, u, badge_tw, label_tw, cfg->pill);
    bw = lay.badge_w;
    tw = badge_tw;
    bcx = lay.badge_cx;

    if (cfg->pill) {
        render_draw_rect_rounded_lines(x, cy - h * 0.5f, bw, h,
                                       h * 0.5f, border,
                                       XMB_OUTLINE_R, XMB_OUTLINE_G,
                                       XMB_OUTLINE_B, 1.0f);
    } else {
        Vector2 center = { x + r, cy };
        if (cfg->primary) {
            float fill_r = r - border;
            int seg = cfg->adaptive_segments
                    ? xmb_circle_segments(fill_r) : 32;
            DrawCircleSector(center, fill_r, 0.0f, 360.0f, seg,
                             xmb_rgba(XMB_PRIMARY_R, XMB_PRIMARY_G,
                                      XMB_PRIMARY_B, 0.20f));
        }
        {
            Color ring = xmb_rgba(cfg->primary ? XMB_FOCUS_R : XMB_OUTLINE_R,
                                  cfg->primary ? XMB_FOCUS_G : XMB_OUTLINE_G,
                                  cfg->primary ? XMB_FOCUS_B : XMB_OUTLINE_B,
                                  1.0f);
            if (cfg->ring_style == 1) {
                float radius = r - border * 0.5f;
                float inner = radius - border * 0.5f;
                float outer = radius + border * 0.5f;
                int seg;
                if (inner < 0.0f)
                    inner = 0.0f;
                seg = cfg->adaptive_segments
                    ? xmb_circle_segments(outer) : 32;
                DrawRing(center, inner, outer, 0.0f, 360.0f, seg, ring);
            } else {
                float inner = r - border * 1.5f;
                float outer = r - border * 0.5f;
                int seg;
                if (inner < 0.0f)
                    inner = 0.0f;
                seg = cfg->adaptive_segments
                    ? xmb_circle_segments(outer) : 32;
                DrawRing(center, inner, outer, 0.0f, 360.0f, seg, ring);
            }
        }
    }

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
xmb_draw_topbar(struct playos_shell *s, float u, int selected_nav)
{
    float w = (float)s->output_width;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float pill_h = 38.0f * u;
    float brand_w = shell_hud_draw_brand(s, safe_x, safe_y, u);
    float x = safe_x + brand_w + 24.0f * u;
    static const char *const nav[3] = { "Games", "Media", "Network" };
    float nav_scale = xmb_font_scale(17.0f, u);
    float nav_px = (float)render_font_size(nav_scale);
    float tele_x = shell_hud_draw_telemetry(s, w - safe_x, safe_y, u);
    float settings_sz = 38.0f * u;
    float settings_x = tele_x - 16.0f * u - settings_sz;
    float settings_y = safe_y;
    float user_x;

    for (int i = 0; i < 3; i++) {
        float tw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          nav[i], nav_scale);
        float bw = tw + 32.0f * u;
        float by = safe_y + (pill_h - 34.0f * u) * 0.5f;
        float bh = 34.0f * u;
        int active = (i == 0);
        int selected = (selected_nav == i);

        if (active) {
            render_draw_rect_rounded(x, by, bw, bh, bh * 0.5f,
                                     XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                     XMB_SURF_HIGH_B, 0.85f);
            render_draw_rect_rounded_lines(x, by, bw, bh, bh * 0.5f,
                                           1.0f * u, XMB_FOCUS_R,
                                           XMB_FOCUS_G, XMB_FOCUS_B, 0.60f);
        }
        if (selected) {
            render_draw_rect_rounded_lines(x - 2.0f * u, by - 2.0f * u,
                                           bw + 4.0f * u, bh + 4.0f * u,
                                           bh * 0.5f + 2.0f * u,
                                           1.5f * u, XMB_FOCUS_R,
                                           XMB_FOCUS_G, XMB_FOCUS_B, 0.90f);
        }
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, nav[i],
                              x + 16.0f * u,
                              by + (bh - nav_px) * 0.5f,
                              nav_scale,
                              active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                              active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                              active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                              active ? 1.0f : 0.95f);
        x += bw + 16.0f * u;
    }

    /* Settings circle button. */
    {
        float r = settings_sz * 0.5f;
        int selected = (selected_nav == 3);
        float isz = 22.0f * u;
        render_draw_rect_rounded(settings_x, settings_y, settings_sz,
                                 settings_sz, r,
                                 XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                                 XMB_GLASS_PILL_B, 0.70f);
        render_draw_rect_rounded_lines(settings_x, settings_y, settings_sz,
                                       settings_sz, r,
                                       selected ? 1.5f * u : 1.0f * u,
                                       selected ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                       selected ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                       selected ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                       selected ? 0.95f : 0.80f);
        shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                              settings_x + (settings_sz - isz) * 0.5f,
                              settings_y + (settings_sz - isz) * 0.5f,
                              isz, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }

    /* Active user mini pill. */
    {
        const char *pname = (s->profile_signed_in && s->profile_name[0])
                          ? s->profile_name : "Guest";
        float uscale = xmb_font_scale(15.0f, u);
        float upx = (float)render_font_size(uscale);
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, pname,
                                          uscale);
        float avatar = 28.0f * u;
        float uw = 16.0f * u * 2.0f + avatar + 8.0f * u + tw;
        float ux, uy = safe_y;
        float isz = 18.0f * u;

        user_x = settings_x - 16.0f * u - uw;
        ux = user_x;
        render_draw_rect_rounded(ux, uy, uw, pill_h, pill_h * 0.5f,
                                 XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                                 XMB_GLASS_PILL_B, 0.70f);
        render_draw_rect_rounded_lines(ux, uy, uw, pill_h, pill_h * 0.5f,
                                       1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.80f);
        DrawCircleSector((Vector2){ ux + 16.0f * u + avatar * 0.5f,
                                    uy + pill_h * 0.5f },
                         avatar * 0.5f, 0.0f, 360.0f, 32,
                         (Color){ (unsigned char)(XMB_GLOW_CYAN_R * 255.0f),
                                  (unsigned char)(XMB_GLOW_CYAN_G * 255.0f),
                                  (unsigned char)(XMB_GLOW_CYAN_B * 255.0f),
                                  64 });
        DrawRing((Vector2){ ux + 16.0f * u + avatar * 0.5f,
                            uy + pill_h * 0.5f },
                 avatar * 0.5f - 0.8f * u, avatar * 0.5f + 0.8f * u,
                 0.0f, 360.0f, 32,
                 (Color){ (unsigned char)(XMB_FOCUS_R * 255.0f),
                          (unsigned char)(XMB_FOCUS_G * 255.0f),
                          (unsigned char)(XMB_FOCUS_B * 255.0f), 179 });
        shell_icons_draw_icon(s, SHELL_ICON_GAMES,
                              ux + 16.0f * u + avatar * 0.5f - isz * 0.5f,
                              uy + pill_h * 0.5f - isz * 0.5f,
                              isz, XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                              0.98f);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, pname,
                              ux + 16.0f * u + avatar + 8.0f * u,
                              uy + (pill_h - upx) * 0.5f,
                              uscale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 0.98f);
    }
    (void)safe_y;
}

void
xmb_draw_hint_row(struct playos_shell *s, float u,
                  const struct xmb_hint_item *items, int count)
{
    float w, h, safe_x, cy, gap, total, x;

    if (!s || !items || count <= 0)
        return;
    w = (float)s->output_width;
    h = (float)s->output_height;
    safe_x = XMB_SAFE_X * u;
    cy = h - XMB_SAFE_Y * u - XMB_HINT_CIRCLE * 0.5f * u;
    gap = 28.0f * u;
    total = 0.0f;
    for (int i = 0; i < count; i++) {
        total += xmb_footer_measure_item(u, items[i].badge,
                                         items[i].label, items[i].pill);
        if (i + 1 < count)
            total += gap;
    }
    x = (w - total) * 0.5f;
    if (x < safe_x)
        x = safe_x;
    for (int i = 0; i < count; i++) {
        struct xmb_footer_item_cfg fc;
        memset(&fc, 0, sizeof(fc));
        fc.pill = items[i].pill;
        fc.primary = items[i].primary;
        fc.ring_style = 0;
        fc.adaptive_segments = 0;
        if (items[i].primary) {
            fc.label_r = XMB_ON_SURF_R;
            fc.label_g = XMB_ON_SURF_G;
            fc.label_b = XMB_ON_SURF_B;
        } else {
            fc.label_r = XMB_ON_SURF_VAR_R;
            fc.label_g = XMB_ON_SURF_VAR_G;
            fc.label_b = XMB_ON_SURF_VAR_B;
        }
        xmb_draw_footer_item(x, cy, u, items[i].badge, items[i].label,
                             &fc);
        x += xmb_footer_measure_item(u, items[i].badge, items[i].label,
                                     items[i].pill) + gap;
    }
}

void
xmb_draw_home_footer(struct playos_shell *s, float u, const char *a_label,
                      const char *y_label, const char *lr_label)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float safe_x = XMB_SAFE_X * u;
    float cy = h - XMB_SAFE_Y * u - XMB_HINT_CIRCLE * 0.5f * u;
    float gap = 28.0f * u;
    float total = xmb_footer_measure_item(u, "A", a_label, 0) + gap
                + xmb_footer_measure_item(u, "B", "Back", 0) + gap
                + xmb_footer_measure_item(u, "Y", y_label, 0) + gap
                + xmb_footer_measure_item(u, "L1/R1", lr_label, 1);
    float x = (w - total) * 0.5f;
    const char *model = playos_system_device_model();
    const char *caption = (model && (strstr(model, "ROG") ||
                                     strstr(model, "Ally")))
                        ? "PLAYOS / ROG ALLY" : "PLAYOS";
    struct xmb_footer_item_cfg fc = {
        .pill = 0,
        .primary = 0,
        .ring_style = 0,
        .adaptive_segments = 0,
        .label_r = XMB_ON_SURF_R,
        .label_g = XMB_ON_SURF_G,
        .label_b = XMB_ON_SURF_B,
    };

    if (x < safe_x)
        x = safe_x;
    xmb_draw_footer_item(safe_x, cy, u, "X", "Search", &fc);
    fc.primary = 1;
    xmb_draw_footer_item(x, cy, u, "A", a_label, &fc);
    fc.primary = 0;
    x += xmb_footer_measure_item(u, "A", a_label, 0) + gap;
    fc.label_r = XMB_ON_SURF_VAR_R;
    fc.label_g = XMB_ON_SURF_VAR_G;
    fc.label_b = XMB_ON_SURF_VAR_B;
    xmb_draw_footer_item(x, cy, u, "B", "Back", &fc);
    x += xmb_footer_measure_item(u, "B", "Back", 0) + gap;
    xmb_draw_footer_item(x, cy, u, "Y", y_label, &fc);
    x += xmb_footer_measure_item(u, "Y", y_label, 0) + gap;
    fc.pill = 1;
    xmb_draw_footer_item(x, cy, u, "L1/R1", lr_label, &fc);
    {
        float cs = xmb_font_scale(13.0f, u);
        float cpx = (float)render_font_size(cs);
        float cw = render_text_width_face(RENDER_FONT_MONO, caption, cs);
        float cx = w - safe_x - cw;
        if (cx > safe_x)
            render_draw_text_face(RENDER_FONT_MONO, caption, cx,
                                  cy - cpx * 0.50f, cs,
                                  XMB_OUTLINE_R, XMB_OUTLINE_G,
                                  XMB_OUTLINE_B, 0.95f);
    }
}

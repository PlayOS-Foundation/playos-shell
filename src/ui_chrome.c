/**
 * ui_chrome.c — S60 shared glass/card/chip/hint-bar helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar_theme.h"
#include "ui_chrome.h"
#include "ui_tokens.h"
#include "layout_math.h"

#include <stdio.h>
#include <string.h>

static int
theme_is(const char *id)
{
    return strcmp(media_bar_theme_id(), id) == 0;
}

void
ui_focus_halo(float x, float y, float w, float h, float radius, float alpha)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    if (alpha <= 0.0f || theme_is("high-contrast") || theme_is("oled"))
        return;

    float grow = h * 0.006f;
    render_draw_rect_rounded_lines(x - grow, y - grow,
                                   w + grow * 2.0f, h + grow * 2.0f,
                                   radius + grow, grow,
                                   t->accent_r, t->accent_g, t->accent_b,
                                   alpha * 0.45f);
    grow *= 2.0f;
    render_draw_rect_rounded_lines(x - grow, y - grow,
                                   w + grow * 2.0f, h + grow * 2.0f,
                                   radius + grow, grow * 0.8f,
                                   t->accent_r, t->accent_g, t->accent_b,
                                   alpha * 0.20f);
}

void
ui_glass_panel(float x, float y, float w, float h, float radius,
               bool focused, float alpha_scale)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    const bool hc = theme_is("high-contrast");
    const bool oled = theme_is("oled");

    float mix = focused ? 0.16f : 0.10f;
    float fill_r = ui_lerpf(t->bg_r, 1.0f, mix);
    float fill_g = ui_lerpf(t->bg_g, 1.0f, mix);
    float fill_b = ui_lerpf(t->bg_b, 1.0f, mix);
    float fill_a = (hc ? 0.85f : (oled ? 0.55f : 0.66f)) * alpha_scale;
    if (fill_a > 0.95f)
        fill_a = 0.95f;

    float sh_r = h * 0.006f;
    render_draw_rect_rounded(x + sh_r * 0.4f, y + sh_r, w, h, radius,
                             t->bg_r * 0.2f, t->bg_g * 0.2f, t->bg_b * 0.2f,
                             0.22f * alpha_scale);
    render_draw_rect_rounded(x, y, w, h, radius,
                             fill_r, fill_g, fill_b, fill_a);

    float br = focused ? ui_lerpf(t->accent_r, 1.0f, 0.25f)
                       : ui_lerpf(t->dim_r, 1.0f, 0.55f);
    float bgc = focused ? ui_lerpf(t->accent_g, 1.0f, 0.25f)
                        : ui_lerpf(t->dim_g, 1.0f, 0.55f);
    float bb = focused ? ui_lerpf(t->accent_b, 1.0f, 0.25f)
                       : ui_lerpf(t->dim_b, 1.0f, 0.55f);
    float ba = (focused ? 0.88f : (hc ? 0.65f : 0.26f)) * alpha_scale;
    float thick = h > 1.0f ? 1.5f : 1.0f;
    if (focused && h > 1.0f)
        thick = 2.0f;
    render_draw_rect_rounded_lines(x, y, w, h, radius, thick,
                                   br, bgc, bb, ba);
    if (focused)
        ui_focus_halo(x, y, w, h, radius, 0.85f * alpha_scale);
}

void
ui_glass_modal_backdrop(float w, float h)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    (void)t;
    render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.55f);
}

void
ui_chip_draw(const char *text, float x, float y, float scale,
             float r, float g, float b, float a)
{
    if (!text || !text[0])
        return;
    float tw = render_text_width(text, scale);
    float font_px = (float)render_font_size(scale);
    float pad_x = font_px * 0.45f;
    float pad_y = font_px * 0.24f;
    float w = tw + pad_x * 2.0f;
    float h = font_px + pad_y * 2.0f;
    render_draw_rect_rounded(x, y, w, h, h * 0.5f, r, g, b, a * 0.22f);
    render_draw_rect_rounded_lines(x, y, w, h, h * 0.5f, 1.0f,
                                   r, g, b, a * 0.65f);
    render_draw_text(text, x + pad_x, y + pad_y, scale, r, g, b, a);
}

void
ui_hint_badge_rgb(const char *badge, float *r, float *g, float *b)
{
    if (strcmp(badge, "A") == 0) {
        *r = 0.30f; *g = 0.78f; *b = 0.42f;
    } else if (strcmp(badge, "B") == 0) {
        *r = 0.86f; *g = 0.32f; *b = 0.32f;
    } else if (strcmp(badge, "X") == 0) {
        *r = 0.35f; *g = 0.62f; *b = 0.95f;
    } else if (strcmp(badge, "Y") == 0) {
        *r = 0.95f; *g = 0.74f; *b = 0.28f;
    } else {
        *r = 0.75f; *g = 0.82f; *b = 0.90f;
    }
}

void
ui_hint_bar_draw(struct playos_shell *s, const struct ui_hint *hints,
                 int count)
{
    if (!s || !hints || count <= 0)
        return;
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float bar_h = layout_hint_height(h);
    float y = h - bar_h;

    render_draw_rect(0.0f, y, w, bar_h, t->bg_r * 0.35f, t->bg_g * 0.35f,
                     t->bg_b * 0.35f, 0.72f);
    render_draw_rect(0.0f, y, w, 1.0f, t->dim_r, t->dim_g, t->dim_b, 0.22f);

    float scale = ui_font_scale(h, UI_FONT_HUD_FRAC);
    float badge_scale = scale * 0.85f;
    float badge_h = h * 0.028f;
    float badge_pad = h * 0.012f;
    float gap_in = h * 0.010f;
    float gap_out = h * 0.034f;
    float badge_font_px = (float)render_font_size(badge_scale);

    float total = 0.0f;
    float widths[12];
    if (count > 12)
        count = 12;
    for (int i = 0; i < count; i++) {
        float bw = render_text_width_bold(hints[i].badge, badge_scale) +
                   badge_pad * 2.0f;
        if (bw < badge_h)
            bw = badge_h;
        widths[i] = bw + gap_in + render_text_width(hints[i].label, scale);
        total += widths[i] + (i ? gap_out : 0.0f);
    }

    float x = (w - total) * 0.5f;
    if (x < w * UI_SIDE_MARGIN_FRAC)
        x = w * UI_SIDE_MARGIN_FRAC;
    float badge_y = y + (bar_h - badge_h) * 0.5f;
    float text_y = y + (bar_h - badge_font_px) * 0.5f;

    for (int i = 0; i < count; i++) {
        float bw = widths[i] - gap_in - render_text_width(hints[i].label, scale);
        float r, g, b;
        ui_hint_badge_rgb(hints[i].badge, &r, &g, &b);
        render_draw_rect_rounded(x, badge_y, bw, badge_h, badge_h * 0.5f,
                                 r, g, b, 0.92f);
        float tw = render_text_width_bold(hints[i].badge, badge_scale);
        render_draw_text_bold(hints[i].badge,
                              x + (bw - tw) * 0.5f,
                              y + (bar_h - badge_font_px) * 0.42f,
                              badge_scale, 0.05f, 0.07f, 0.10f, 1.0f);
        x += bw + gap_in;
        render_draw_text_clipped(hints[i].label, x, text_y, scale,
                                 w * 0.30f,
                                 t->text_r, t->text_g, t->text_b, 0.92f);
        x += render_text_width(hints[i].label, scale) + gap_out;
    }
}

void
ui_header_draw(struct playos_shell *s, const char *title, const char *subtitle)
{
    if (!s || !title)
        return;
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float x = w * UI_SIDE_MARGIN_FRAC;
    float y = layout_top_inset(h, s->status_bar_mode) + h * UI_CONTENT_PAD_FRAC;
    float title_scale = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float sub_scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float title_px = (float)render_font_size(title_scale);

    render_draw_text_bold_clipped(title, x, y, title_scale,
                                  w - 2.0f * x,
                                  t->text_r, t->text_g, t->text_b, 0.98f);
    if (subtitle && subtitle[0]) {
        render_draw_text_clipped(subtitle, x, y + title_px * 1.12f,
                                 sub_scale, w - 2.0f * x,
                                 t->dim_r, t->dim_g, t->dim_b, 0.85f);
    }
    render_draw_rect(x, y + title_px * 1.05f, w - 2.0f * x, 1.0f,
                     t->dim_r, t->dim_g, t->dim_b, 0.18f);
}

void
ui_hint_row_draw(struct playos_shell *s, const struct ui_hint *hints,
                 int count, float y)
{
    if (!s || !hints || count <= 0)
        return;
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float scale = ui_font_scale(h, UI_FONT_HUD_FRAC);
    float bscale = scale * 0.85f;
    float bh = h * 0.028f;
    float pad = h * 0.012f;
    float gap_in = h * 0.010f;
    float gap_out = h * 0.030f;
    float bfont = (float)render_font_size(bscale);
    float lfont = (float)render_font_size(scale);
    float total = 0.0f;
    float widths[12];

    if (count > 12)
        count = 12;
    for (int i = 0; i < count; i++) {
        float bw = render_text_width_bold(hints[i].badge, bscale) + pad * 2.0f;
        if (bw < bh)
            bw = bh;
        widths[i] = bw + gap_in + render_text_width(hints[i].label, scale);
        total += widths[i] + (i ? gap_out : 0.0f);
    }
    float x = (w - total) * 0.5f;
    if (x < w * UI_SIDE_MARGIN_FRAC)
        x = w * UI_SIDE_MARGIN_FRAC;
    for (int i = 0; i < count; i++) {
        float bw = widths[i] - gap_in - render_text_width(hints[i].label, scale);
        float br, bg, bb;
        ui_hint_badge_rgb(hints[i].badge, &br, &bg, &bb);
        render_draw_rect_rounded(x, y, bw, bh, bh * 0.5f, br, bg, bb, 0.92f);
        float tw = render_text_width_bold(hints[i].badge, bscale);
        render_draw_text_bold(hints[i].badge, x + (bw - tw) * 0.5f,
                              y + (bh - bfont) * 0.42f, bscale,
                              0.05f, 0.07f, 0.10f, 1.0f);
        x += bw + gap_in;
        render_draw_text_clipped(hints[i].label, x,
                                 y + (bh - lfont) * 0.50f, scale,
                                 w * 0.30f,
                                 t->text_r, t->text_g, t->text_b, 0.92f);
        x += render_text_width(hints[i].label, scale) + gap_out;
    }
}

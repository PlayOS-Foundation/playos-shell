/**
 * ui_chrome.c — S60 shared glass/card/chip/hint-bar helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_theme.h"
#include "ui_chrome.h"
#include "shell_tokens.h"
#include "layout_math.h"

#include <stdio.h>
#include <string.h>

static int
theme_is(const char *id)
{
    return strcmp(shell_theme_id(), id) == 0;
}

void
ui_focus_halo(float x, float y, float w, float h, float radius, float alpha)
{
    const struct shell_theme *t = shell_theme_get();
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
    const struct shell_theme *t = shell_theme_get();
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
    const struct shell_theme *t = shell_theme_get();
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

static void
hint_row_draw(struct playos_shell *s, const struct ui_hint *hints, int count,
              float top_y)
{
    const struct shell_theme *t;
    float w, h, scale, px, bscale, bh, pad, gap_in, gap_out;
    float total = 0.0f, x, cy;
    float widths[12];
    float badge_w[12];
    int pill[12];

    if (!s || !hints || count <= 0)
        return;
    if (count > 12)
        count = 12;
    t = shell_theme_get();
    w = (float)s->output_width;
    h = (float)s->output_height;
    scale = ui_font_scale(h, UI_FONT_HUD_FRAC);
    px = (float)render_font_size(scale);
    bscale = scale * 0.85f;
    bh = px * 1.55f;
    pad = px * 0.55f;
    gap_in = px * 0.55f;
    gap_out = px * 1.55f;

    for (int i = 0; i < count; i++) {
        const char *badge = hints[i].badge ? hints[i].badge : "";
        const char *label = hints[i].label ? hints[i].label : "";
        float bw;
        float lw = render_text_width(label, scale);

        pill[i] = strlen(badge) > 1;
        if (pill[i]) {
            bw = render_text_width_bold(badge, bscale) + pad * 2.0f;
            if (bw < bh)
                bw = bh;
        } else {
            bw = bh;
        }
        badge_w[i] = bw;
        widths[i] = bw + gap_in + lw;
        total += widths[i] + (i ? gap_out : 0.0f);
    }

    x = (w - total) * 0.5f;
    if (x < w * UI_SIDE_MARGIN_FRAC)
        x = w * UI_SIDE_MARGIN_FRAC;
    cy = top_y + bh * 0.5f;

    for (int i = 0; i < count; i++) {
        const char *badge = hints[i].badge ? hints[i].badge : "";
        const char *label = hints[i].label ? hints[i].label : "";
        float lw = render_text_width(label, scale);
        float bpx = (float)render_font_size(bscale);
        float lpx = (float)render_font_size(scale);
        float tw = render_text_width_bold(badge, bscale);

        if (pill[i]) {
            float thick = px * 0.075f;
            if (thick < 1.0f)
                thick = 1.0f;
            render_draw_rect_rounded_lines(x, top_y, badge_w[i], bh,
                                           bh * 0.5f, thick,
                                           t->dim_r, t->dim_g, t->dim_b,
                                           0.95f);
        } else {
            float r = bh * 0.5f - px * 0.04f;
            render_draw_circle_lines(x + bh * 0.5f, cy, r,
                                     t->focus_r, t->focus_g, t->focus_b,
                                     0.95f);
        }

        render_draw_text_bold(badge,
                              x + (badge_w[i] - tw) * 0.5f,
                              cy - bpx * 0.50f,
                              bscale, t->text_r, t->text_g, t->text_b,
                              0.98f);
        x += badge_w[i] + gap_in;
        render_draw_text_clipped(label, x, cy - lpx * 0.50f, scale,
                                 w * 0.30f,
                                 t->text_r, t->text_g, t->text_b, 0.92f);
        x += lw + gap_out;
    }
}

void
ui_hint_bar_draw(struct playos_shell *s, const struct ui_hint *hints,
                 int count)
{
    float h, band, scale, px, bh, top;

    if (!s || !hints || count <= 0)
        return;
    h = (float)s->output_height;
    band = layout_hint_height(h);
    scale = ui_font_scale(h, UI_FONT_HUD_FRAC);
    px = (float)render_font_size(scale);
    bh = px * 1.55f;
    top = h - band + (band - bh) * 0.5f;
    hint_row_draw(s, hints, count, top);
}

void
ui_hint_row_draw(struct playos_shell *s, const struct ui_hint *hints,
                 int count, float y)
{
    hint_row_draw(s, hints, count, y);
}

void
ui_header_draw(struct playos_shell *s, const char *title, const char *subtitle)
{
    if (!s || !title)
        return;
    const struct shell_theme *t = shell_theme_get();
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

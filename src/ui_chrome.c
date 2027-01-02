/**
 * ui_chrome.c — S60 shared glass/card/chip + bar/modal helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_theme.h"
#include "ui_chrome.h"
#include "shell_tokens.h"
#include "layout_math.h"
#include "hold_confirm.h"
#include "shell_strings.h"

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

void
ui_bar_draw(float x, float y, float w, float h, float frac, float radius,
            const struct ui_bar_colors *c)
{
    float f;

    if (!c || w <= 0.0f || h <= 0.0f)
        return;
    f = layout_bar_fraction(frac);
    if (radius > 0.0f) {
        if (radius > h * 0.5f)
            radius = h * 0.5f;
        render_draw_rect_rounded(x, y, w, h, radius,
                                 c->br, c->bg, c->bb, c->ba);
        if (f > 0.0f)
            render_draw_rect_rounded(x, y, w * f, h, radius,
                                     c->fr, c->fg, c->fb, c->fa);
    } else {
        render_draw_rect(x, y, w, h, c->br, c->bg, c->bb, c->ba);
        if (f > 0.0f)
            render_draw_rect(x, y, w * f, h, c->fr, c->fg, c->fb, c->fa);
    }
}

void
ui_hold_gauge_draw(const struct shell_hold_confirm *hc, double now,
                   float x, float y, float w, float h, float radius,
                   const struct ui_bar_colors *c)
{
    if (!hc || !c)
        return;
    ui_bar_draw(x, y, w, h, shell_hold_confirm_progress(hc, now),
                radius, c);
}

void
ui_modal_begin(struct playos_shell *s, float wfrac, float hfrac, ui_rect *out)
{
    float w, h;

    if (!s || !out)
        return;
    w = (float)s->output_width;
    h = (float)s->output_height;
    layout_modal_box(w, h, wfrac, hfrac, out);
    ui_glass_modal_backdrop(w, h);
    ui_glass_panel(out->x, out->y, out->w, out->h,
                   h * UI_CARD_RADIUS_FRAC * UI_MODAL_RADIUS_FACTOR, true, 1.0f);
}

void
ui_unavailable_toast(struct playos_shell *s, const char *feature)
{
    char msg[160];

    if (!s)
        return;
    snprintf(msg, sizeof(msg), shell_str(SHELL_STR_UNAVAILABLE_FMT),
             (feature && feature[0]) ? feature
                                     : shell_str(SHELL_STR_THIS_FEATURE));
    shell_toast_push(s, msg, 2.5);
}

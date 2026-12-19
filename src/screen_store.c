/**
 * screen_store.c — PlayOS Store placeholder screen (Sprint 78)
 *
 * OpenXMB/Stitch-style Store shell opened from Home's Store tile. All cards
 * and values are static fictional placeholders: there is no marketplace,
 * account, network or download backend here. A shows a local coming-soon
 * toast; B/EAST returns to Home.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>

struct store_card {
    const char *title;
    const char *subtitle;
    const char *price;
};

static const struct store_card k_featured = {
    "Starlight Odyssey",
    "Featured placeholder • Handheld verified • Coming soon",
    "COMING SOON"
};

static const struct store_card k_cards[4] = {
    { "Iron Vanguard", "Action • Placeholder", "COMING SOON" },
    { "Pixel Drift", "Arcade • Placeholder", "COMING SOON" },
    { "Hollow Depths", "Adventure • Placeholder", "COMING SOON" },
    { "Night Circuit", "Racing • Placeholder", "COMING SOON" }
};

void
screen_store_enter(struct playos_shell *s)
{
    (void)s;
}

void
screen_store_update(struct playos_shell *s)
{
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_toast_push(s, "Store catalog is coming soon", 2.5);
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
    }
}

bool
screen_store_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

static void
store_draw_card(struct playos_shell *s, float u, float x, float y,
                float cw, float ch, const struct store_card *card,
                float accent_r, float accent_g, float accent_b, int hero)
{
    float pad = 18.0f * u;
    float radius = 20.0f * u;
    float title_scale = xmb_font_scale(hero ? 24.0f : 16.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_scale = xmb_font_scale(hero ? 14.0f : 12.0f, u);
    float sub_px = (float)render_font_size(sub_scale);
    float chip_scale = xmb_font_scale(10.0f, u);
    float chip_px = (float)render_font_size(chip_scale);
    float chip_w = render_text_width_face(RENDER_FONT_MONO, card->price,
                                          chip_scale) + 20.0f * u;
    float chip_h = 20.0f * u;
    float art_h = hero ? ch * 0.48f : ch * 0.36f;
    float cy = y + art_h + 18.0f * u;

    (void)s;
    render_draw_rect_rounded(x, y, cw, ch, radius,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.82f);
    render_draw_rect_rounded_lines(x, y, cw, ch, radius, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.85f);
    /* Thumbnail art band. */
    render_draw_rect_rounded(x + pad * 0.5f, y + pad * 0.5f,
                             cw - pad, art_h, radius * 0.72f,
                             accent_r, accent_g, accent_b, 0.46f);
    render_draw_circle(x + pad + art_h * 0.34f, y + pad + art_h * 0.42f,
                       art_h * 0.16f, 1.0f, 1.0f, 1.0f, 0.20f);
    render_draw_rect_rounded(x + pad + art_h * 0.60f,
                             y + pad + art_h * 0.34f,
                             cw * 0.42f, 7.0f * u, 3.5f * u,
                             1.0f, 1.0f, 1.0f, 0.20f);

    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, card->title,
                          x + pad, cy, title_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, card->subtitle,
                          x + pad, cy + title_px + 4.0f * u, sub_scale,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    /* Coming-soon chip. */
    {
        float chip_x = x + pad;
        float chip_y = y + ch - pad - chip_h;
        render_draw_rect_rounded(chip_x, chip_y, chip_w, chip_h,
                                 chip_h * 0.5f,
                                 accent_r, accent_g, accent_b, 0.20f);
        render_draw_rect_rounded_lines(chip_x, chip_y, chip_w, chip_h,
                                       chip_h * 0.5f, 1.0f * u,
                                       accent_r, accent_g, accent_b, 0.75f);
        render_draw_text_face(RENDER_FONT_MONO, card->price,
                              chip_x + 10.0f * u,
                              chip_y + (chip_h - chip_px) * 0.5f,
                              chip_scale, accent_r, accent_g, accent_b, 1.0f);
    }
    (void)sub_px;
}

void
screen_store_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y, header_y;
    float content_x, content_w, gap, card_w, hero_w, row_y, hero_h;

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);

    header_y = safe_y + 76.0f * u;
    {
        float title_scale = xmb_font_scale(34.0f, u);
        float title_px = (float)render_font_size(title_scale);
        float sub_scale = xmb_font_scale(16.0f, u);
        float sub_px = (float)render_font_size(sub_scale);
        const char *sub = "Store catalog placeholder - no purchases or downloads yet";
        float chip_scale = xmb_font_scale(11.0f, u);
        float chip_px = (float)render_font_size(chip_scale);
        const char *chip = "COMING SOON";
        float chip_w = render_text_width_face(RENDER_FONT_MONO, chip,
                                              chip_scale) + 26.0f * u;
        float chip_h = 24.0f * u;
        float chip_x = w - safe_x - chip_w;
        float chip_y = header_y + (title_px - chip_h) * 0.5f;

        render_draw_text_face(RENDER_FONT_DISPLAY, "PlayOS Store",
                              safe_x, header_y, title_scale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY, sub,
                              safe_x, header_y + title_px + 8.0f * u,
                              sub_scale,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
        render_draw_rect_rounded(chip_x, chip_y, chip_w, chip_h,
                                 chip_h * 0.5f,
                                 XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                 XMB_GLOW_CYAN_B, 0.20f);
        render_draw_rect_rounded_lines(chip_x, chip_y, chip_w, chip_h,
                                       chip_h * 0.5f, 1.0f * u,
                                       XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                       XMB_GLOW_CYAN_B, 0.85f);
        render_draw_text_face(RENDER_FONT_MONO, chip,
                              chip_x + 13.0f * u,
                              chip_y + (chip_h - chip_px) * 0.5f,
                              chip_scale,
                              XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                              XMB_GLOW_CYAN_B, 1.0f);
        (void)sub_px;
    }

    content_x = safe_x;
    content_w = w - 2.0f * safe_x;
    gap = 16.0f * u;
    hero_w = content_w * 0.44f;
    card_w = (content_w - hero_w - gap * 3.0f) * 0.5f;
    row_y = header_y + 112.0f * u;
    hero_h = 300.0f * u;

    store_draw_card(s, u, content_x, row_y, hero_w, hero_h, &k_featured,
                    XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 1);

    for (int i = 0; i < 4; i++) {
        float cx = content_x + hero_w + gap
                 + (float)(i % 2) * (card_w + gap);
        float cy = row_y + (float)(i / 2) * ((hero_h - gap) * 0.5f + gap);
        float ch = (hero_h - gap) * 0.5f;
        float ar = (i % 2) ? 0.435f : 0.223f;
        float ag = (i % 2) ? 0.278f : 0.714f;
        float ab = (i % 2) ? 0.820f : 1.000f;
        store_draw_card(s, u, cx, cy, card_w, ch, &k_cards[i],
                        ar, ag, ab, 0);
    }

    {
        float note_scale = xmb_font_scale(12.0f, u);
        render_draw_text_face(RENDER_FONT_MONO,
                              "PLACEHOLDER CATALOG • NO STORE BACKEND WIRED",
                              safe_x, row_y + hero_h + 24.0f * u,
                              note_scale, XMB_OUTLINE_R, XMB_OUTLINE_G,
                              XMB_OUTLINE_B, 0.90f);
    }

    {
        static const struct xmb_hint_item hints[2] = {
            { "B", "Back", 0, 0 },
            { "A", "Select", 0, 1 }
        };
        xmb_draw_hint_row(s, u, hints, 2);
    }
}

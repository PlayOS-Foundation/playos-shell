/**
 * screen_library_view.c — OpenXMB Game Library screen (Sprint 69)
 *
 * Moved out of screen_home.c; uses library_model for filtering/selection,
 * library_placeholder for the Stitch placeholder entries and cover_registry
 * for cover textures.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "library_model.h"
#include "library_placeholder.h"
#include "cover_registry.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>

#define LIBRARY_COL_GAP 16.0f

static float
library_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void
screen_library_view_set_filter(struct playos_shell *s, int filter)
{
    if (!s)
        return;
    if (filter < 0 || filter >= LIBRARY_FILTER_COUNT)
        filter = LIBRARY_FILTER_ALL;
    s->library_view.pending_filter = filter;
}

void
screen_library_view_enter(struct playos_shell *s)
{
    s->library_view.filter = s->library_view.pending_filter;
    s->library_view.pending_filter = LIBRARY_FILTER_ALL;
    s->library_view.cursor = 0;
}

bool
screen_library_view_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

static void
library_draw_cover(const struct library_entry *e,
                   float x, float y, float w, float h, float alpha)
{
    Texture2D tex = cover_registry_get(e->cover);
    Color tint = { 255, 255, 255,
                   (unsigned char)(library_clampf(alpha, 0.0f, 1.0f) * 255.0f) };

    if (tex.id != 0 && tex.width > 0 && tex.height > 0) {
        float sa = (float)tex.width / (float)tex.height;
        float da = w / h;
        Rectangle src;
        if (sa > da) {
            float cw = (float)tex.height * da;
            src = (Rectangle){ ((float)tex.width - cw) * 0.5f, 0.0f,
                               cw, (float)tex.height };
        } else {
            float ch = (float)tex.width / da;
            src = (Rectangle){ 0.0f, ((float)tex.height - ch) * 0.5f,
                               (float)tex.width, ch };
        }
        DrawTexturePro(tex, src, (Rectangle){ x, y, w, h },
                       (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    } else {
        render_draw_rect_rounded(x, y, w, h, h * 0.08f,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, alpha);
        render_draw_text_face(RENDER_FONT_DISPLAY,
                              e->title,
                              x + w * 0.08f, y + h * 0.32f,
                              xmb_font_scale(18.0f, 1.0f),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              alpha);
    }
}

static void
library_draw_download_icon(float cx, float cy, float size,
                        float r, float g_out, float b, float a)
{
    float th = size * 0.12f;
    render_draw_line(cx, cy - size * 0.34f, cx, cy + size * 0.12f, th,
                     r, g_out, b, a);
    render_draw_line(cx - size * 0.22f, cy - size * 0.06f,
                     cx, cy + size * 0.16f, th, r, g_out, b, a);
    render_draw_line(cx + size * 0.22f, cy - size * 0.06f,
                     cx, cy + size * 0.16f, th, r, g_out, b, a);
    render_draw_line(cx - size * 0.38f, cy + size * 0.40f,
                     cx + size * 0.38f, cy + size * 0.40f, th,
                     r, g_out, b, a);
}

static void
library_draw_drive_icon(float cx, float cy, float size,
                     float r, float g_out, float b, float a)
{
    float th = size * 0.11f;
    render_draw_rect_rounded_lines(cx - size * 0.42f, cy - size * 0.28f,
                                   size * 0.84f, size * 0.54f,
                                   size * 0.12f, th, r, g_out, b, a);
    render_draw_circle(cx + size * 0.25f, cy + size * 0.12f,
                       size * 0.06f, r, g_out, b, a);
    render_draw_line(cx - size * 0.26f, cy + size * 0.12f,
                     cx + size * 0.06f, cy + size * 0.12f, th * 0.8f,
                     r, g_out, b, a);
}

static void
library_storage_text(char *out, size_t outsz)
{
    struct statvfs st;

    if (statvfs("/data", &st) == 0 && st.f_frsize > 0) {
        unsigned long long gb = (unsigned long long)st.f_bavail
                              * (unsigned long long)st.f_frsize
                              / (1024ULL * 1024ULL * 1024ULL);
        snprintf(out, outsz, "%llu GB Free", gb);
    } else {
        snprintf(out, outsz, "428 GB Free");
    }
}

static void
library_draw_content(struct playos_shell *s, float u,
                            const struct library_provider *provider)
{
    float w = (float)s->output_width;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float header_h = 38.0f * u;
    float main_top = safe_y + header_h + 24.0f * u;
    float title_scale = xmb_font_scale(34.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float title_w = render_text_width_face(RENDER_FONT_DISPLAY,
                                           "Game Library", title_scale);
    float pill_scale = xmb_font_scale(15.0f, u);
    float pill_px = (float)render_font_size(pill_scale);
    float pill_h = 34.0f * u;
    float gap_cols = LIBRARY_COL_GAP * u;
    float card_w;
    float cover_h = 96.0f * u;
    float title_card_scale = xmb_font_scale(18.0f, u);
    float sub_card_scale = xmb_font_scale(14.0f, u);
    float card_title_px = (float)render_font_size(title_card_scale);
    float card_sub_px = (float)render_font_size(sub_card_scale);
    float pad_x = 16.0f * u;
    float pad_y = 8.0f * u;
    float info_h = pad_y * 2.0f + card_title_px + 2.0f * u + card_sub_px;
    float card_h = cover_h + info_h;
    float grid_top = main_top + title_px + 24.0f * u;
    int vis[16];
    int n;
    char label[64];
    int counts[3];
    float px;

    counts[0] = library_model_count(provider, LIBRARY_FILTER_ALL);
    counts[1] = library_model_count(provider, LIBRARY_FILTER_INSTALLED);
    counts[2] = library_model_count(provider, LIBRARY_FILTER_DEMOS);
    n = library_model_visible(provider, s->library_view.filter, vis, 16);
    if (s->library_view.cursor >= n)
        s->library_view.cursor = n > 0 ? n - 1 : 0;
    if (s->library_view.cursor < 0)
        s->library_view.cursor = 0;

    render_draw_text_face(RENDER_FONT_DISPLAY, "Game Library", safe_x,
                          main_top, title_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    px = safe_x + title_w + 24.0f * u;
    for (int i = 0; i < 3; i++) {
        const char *name = i == 0 ? "All Games" : (i == 1 ? "Installed"
                                                         : "Demos");
        int active = (s->library_view.filter == i);
        float bw, bh = pill_h, by = main_top + (title_px - pill_h) * 0.5f;
        float tw;

        snprintf(label, sizeof(label), "%s (%d)", name, counts[i]);
        tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label,
                                    pill_scale);
        bw = tw + 32.0f * u;
        if (active) {
            for (int k = 1; k <= 4; k++) {
                float grow = 2.5f * u * (float)k;
                render_draw_rect_rounded(px - grow, by - grow,
                                         bw + 2.0f * grow,
                                         bh + 2.0f * grow,
                                         bh * 0.5f + grow,
                                         XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                         XMB_GLOW_CYAN_B, 0.020f);
            }
            render_draw_rect_rounded(px, by, bw, bh, bh * 0.5f,
                                     XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                     XMB_SURF_HIGH_B, 0.90f);
            render_draw_rect_rounded_lines(px, by, bw, bh, bh * 0.5f,
                                           1.0f * u, XMB_FOCUS_R,
                                           XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
        } else {
            render_draw_rect_rounded(px, by, bw, bh, bh * 0.5f,
                                     XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                                     XMB_GLASS_PILL_B, 0.60f);
            render_draw_rect_rounded_lines(px, by, bw, bh, bh * 0.5f,
                                           1.0f * u, XMB_OUTLINE_VAR_R,
                                           XMB_OUTLINE_VAR_G,
                                           XMB_OUTLINE_VAR_B, 0.80f);
        }
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                              px + (bw - tw) * 0.5f,
                              by + (bh - pill_px) * 0.5f, pill_scale,
                              active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                              active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                              active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                              active ? 1.0f : 0.95f);
        px += bw + 8.0f * u;
    }

    /* Storage chip on the right. */
    {
        char storage[48];
        float scale = xmb_font_scale(15.0f, u);
        float spx = (float)render_font_size(scale);
        float tw;
        float icon_sz = 20.0f * u;
        float bw, bx, by = main_top + (title_px - pill_h) * 0.5f;

        library_storage_text(storage, sizeof(storage));
        tw = render_text_width_face(RENDER_FONT_MONO, storage, scale);
        bw = 16.0f * u * 2.0f + icon_sz + 8.0f * u + tw;
        bx = w - safe_x - bw;
        render_draw_rect_rounded(bx, by, bw, pill_h, pill_h * 0.5f,
                                 XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                                 XMB_GLASS_PILL_B, 0.70f);
        render_draw_rect_rounded_lines(bx, by, bw, pill_h,
                                       pill_h * 0.5f, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.80f);
        library_draw_drive_icon(bx + 16.0f * u + icon_sz * 0.5f,
                             by + pill_h * 0.5f, icon_sz,
                             XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                             1.0f);
        render_draw_text_face(RENDER_FONT_MONO, storage,
                              bx + 16.0f * u + icon_sz + 8.0f * u,
                              by + (pill_h - spx) * 0.5f, scale,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.96f);
    }

    card_w = (w - 2.0f * safe_x - 3.0f * gap_cols) / 4.0f;
    for (int k = 0; k < n; k++) {
        int ei = vis[k];
        const struct library_entry *e = provider->get(provider->ctx, ei);
        if (!e)
            continue;
        int focused = (k == s->library_view.cursor);
        float col = (float)(k % 4);
        float row = (float)(k / 4);
        float x = safe_x + col * (card_w + gap_cols);
        float y = grid_top + row * (card_h + gap_cols);
        float rad = 24.0f * u;
        float op = focused ? 1.0f : (e->installed ? 0.90f : 0.75f);
        float fr = focused ? XMB_SURF_HIGH_R
                           : (e->installed ? XMB_SURF_CONT_R
                                           : XMB_SURF_LOW_R);
        float fg = focused ? XMB_SURF_HIGH_G
                           : (e->installed ? XMB_SURF_CONT_G
                                           : XMB_SURF_LOW_G);
        float fb = focused ? XMB_SURF_HIGH_B
                           : (e->installed ? XMB_SURF_CONT_B
                                           : XMB_SURF_LOW_B);
        float fa = focused ? 0.85f : (e->installed ? 0.75f : 0.65f);
        float br = focused ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R;
        float bgc = focused ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G;
        float bb = focused ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B;
        float ba = focused ? 1.0f : (e->installed ? 0.80f : 0.60f);
        float sub_r, sub_g, sub_b;
        char sub[96];

        if (focused) {
            xmb_draw_glow(x + card_w * 0.5f, y + card_h * 0.5f,
                           card_h * 0.75f, XMB_GLOW_CYAN_R,
                           XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.34f);
            for (int q = 1; q <= 5; q++) {
                float grow = 3.0f * u * (float)q;
                render_draw_rect_rounded(x - grow, y - grow,
                                         card_w + 2.0f * grow,
                                         card_h + 2.0f * grow,
                                         rad + grow,
                                         XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                         XMB_GLOW_CYAN_B, 0.020f);
            }
        }
        render_draw_rect_rounded(x, y, card_w, card_h, rad,
                                 fr, fg, fb, fa * op);
        library_draw_cover(e, x + 10.0f * u, y + 10.0f * u,
                           card_w - 20.0f * u, cover_h - 10.0f * u, op);
        render_draw_rect_rounded_lines(x, y, card_w, card_h, rad,
                                       (focused ? 2.0f : 1.0f) * u,
                                       br, bgc, bb, ba * op);

        snprintf(sub, sizeof(sub), "%s • %s", e->source, e->size);
        sub_r = focused ? XMB_PRIMARY_R : XMB_ON_SURF_VAR_R;
        sub_g = focused ? XMB_PRIMARY_G : XMB_ON_SURF_VAR_G;
        sub_b = focused ? XMB_PRIMARY_B : XMB_ON_SURF_VAR_B;
        {
            float tx = x + pad_x;
            float avail = card_w - pad_x * 2.0f - 26.0f * u;
            float ty = y + cover_h + pad_y;
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          e->title, tx, ty,
                                          title_card_scale, avail,
                                          XMB_ON_SURF_R, XMB_ON_SURF_G,
                                          XMB_ON_SURF_B, op);
            render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, sub,
                                          tx, ty + card_title_px
                                                + 2.0f * u,
                                          sub_card_scale, avail,
                                          sub_r, sub_g, sub_b,
                                          0.95f * op);
        }
        {
            float icy = y + cover_h + info_h * 0.5f;
            float ir = 4.0f * u;
            float icx = x + card_w - pad_x - 10.0f * u;
            if (e->installed) {
                if (focused) {
                    xmb_draw_glow(icx, icy, 12.0f * u,
                                   XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                   XMB_GLOW_CYAN_B, 0.55f);
                    render_draw_circle(icx, icy, ir,
                                       XMB_FOCUS_R, XMB_FOCUS_G,
                                       XMB_FOCUS_B, 1.0f);
                } else {
                    render_draw_circle(icx, icy, ir,
                                       XMB_PRIMARY_R, XMB_PRIMARY_G,
                                       XMB_PRIMARY_B, 0.80f * op);
                }
            } else {
                library_draw_download_icon(icx, icy, 24.0f * u,
                                        XMB_OUTLINE_R, XMB_OUTLINE_G,
                                        XMB_OUTLINE_B, op);
            }
        }
    }

    if (n > 0) {
        const struct library_entry *fe = provider->get(provider->ctx, vis[s->library_view.cursor]);
        int focused_installed = fe ? fe->installed : 0;
        xmb_draw_home_footer(s, u,
                         focused_installed ? "Play Game" : "Install Game",
                         "Sort", "Filter Tab");
    } else {
        xmb_draw_home_footer(s, u, "Install Game", "Sort", "Filter Tab");
    }
}

void
screen_library_view_update(struct playos_shell *s)
{
    const struct library_provider *provider = library_placeholder_provider();
    int vis[16];
    int n = library_model_visible(provider, s->library_view.filter, vis, 16);
    int cursor = s->library_view.cursor;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        s->library_view.filter = library_model_next_filter(s->library_view.filter, -1);
        s->library_view.cursor = 0;
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        s->library_view.filter = library_model_next_filter(s->library_view.filter, 1);
        s->library_view.cursor = 0;
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        shell_toast_push(s, "Game Library search coming soon", 2.5);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        shell_toast_push(s, "Sort coming soon", 2.5);
        return;
    }
    if (n <= 0)
        return;
    if (cursor < 0)
        cursor = 0;
    if (cursor >= n)
        cursor = n - 1;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        cursor = library_model_move(cursor, LIBRARY_MOVE_LEFT, n, 4);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        cursor = library_model_move(cursor, LIBRARY_MOVE_RIGHT, n, 4);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        cursor = library_model_move(cursor, LIBRARY_MOVE_UP, n, 4);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        cursor = library_model_move(cursor, LIBRARY_MOVE_DOWN, n, 4);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        const struct library_entry *e = provider->get(provider->ctx, vis[cursor]);
        if (e && e->installed)
            shell_toast_push(s,
                             "Placeholder game — launch not wired yet", 3.0);
        else
            shell_toast_push(s,
                             "Placeholder — Store download coming soon", 3.0);
        return;
    }
    s->library_view.cursor = cursor;
}


void
screen_library_view_draw(struct playos_shell *s)
{
    const struct library_provider *provider = library_placeholder_provider();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;

    if (w <= 0 || h <= 0)
        return;
    u = h / 720.0f;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);
    library_draw_content(s, u, provider);
}

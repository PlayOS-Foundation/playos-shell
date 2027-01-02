/**
 * store_ui.c — shared OpenXMB draw helpers for the Sprint 119 Store screens.
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_ui.h"

#include "shell.h"
#include "store_icon_cache.h"
#include "shell_icons.h"
#include "shell_tokens.h"
#include "shell_strings.h"
#include "xmb_ui.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>

void
store_ui_hints(struct playos_shell *s, float u, float y, const char *text)
{
    float w = (float)s->output_width;
    float scale = xmb_font_scale(11.0f, u);
    (void)w;
    render_draw_text_face(RENDER_FONT_MONO, text,
                          XMB_SAFE_X * u, y, scale,
                          XMB_OUTLINE_R, XMB_OUTLINE_G, XMB_OUTLINE_B, 0.95f);
}

void
store_ui_draw_icon(struct playos_shell *s, const char *store_id,
                   const char *app_id, const char *version,
                   float x, float y, float size, float alpha)
{
    int gi;

    if (store_icon_cache_draw(s, store_id, app_id, version,
                              x, y, size, alpha))
        return;
    gi = screen_library_find_index(s, app_id);
    if (gi >= 0 && screen_library_draw_icon(s, gi, x, y, size, alpha))
        return;
    if (!shell_icons_draw_lucide("package", x + size * 0.22f,
                                 y + size * 0.22f, size * 0.56f,
                                 XMB_PRIMARY_R, XMB_PRIMARY_G,
                                 XMB_PRIMARY_B, 0.95f))
        shell_icons_draw_lucide("store", x + size * 0.22f,
                                y + size * 0.22f, size * 0.56f,
                                XMB_PRIMARY_R, XMB_PRIMARY_G,
                                XMB_PRIMARY_B, 0.95f);
}

void
store_ui_panel(float x, float y, float w, float h, float radius, float u,
               int focused)
{
    if (focused) {
        xmb_draw_glow(x + w * 0.5f, y + h * 0.5f, h * 0.65f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.16f);
    }
    render_draw_rect_rounded(x, y, w, h, radius,
                             focused ? XMB_SURF_HIGH_R : XMB_SURF_CONT_R,
                             focused ? XMB_SURF_HIGH_G : XMB_SURF_CONT_G,
                             focused ? XMB_SURF_HIGH_B : XMB_SURF_CONT_B,
                             focused ? 0.92f : 0.80f);
    render_draw_rect_rounded_lines(x, y, w, h, radius, u,
                                   focused ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                   focused ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                   focused ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                   focused ? 1.0f : 0.75f);
}

void
store_ui_progress(float x, float y, float w, float h, int percent, float u)
{
    float frac;
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    frac = (float)percent / 100.0f;
    render_draw_rect_rounded(x, y, w, h, h * 0.5f,
                             XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                             XMB_OUTLINE_VAR_B, 0.30f);
    if (frac > 0.0f) {
        float fw = w * frac;
        if (fw < h)
            fw = h;
        if (fw > w)
            fw = w;
        render_draw_rect_rounded(x, y, fw, h, h * 0.5f,
                                 XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                 XMB_GLOW_CYAN_B, 0.92f);
    }
    (void)u;
}

void
store_ui_badge(float x, float y, const char *text, float u,
               float r, float g, float b, float a)
{
    float scale = xmb_font_scale(10.0f, u);
    float tw = render_text_width_face(RENDER_FONT_MONO, text, scale);
    float w = tw + 18.0f * u;
    float h = 22.0f * u;
    float px = (float)render_font_size(scale);
    render_draw_rect_rounded(x, y, w, h, h * 0.5f, r, g, b, 0.18f * a);
    render_draw_rect_rounded_lines(x, y, w, h, h * 0.5f, 1.0f * u,
                                   r, g, b, 0.65f * a);
    render_draw_text_face(RENDER_FONT_MONO, text,
                          x + 9.0f * u, y + (h - px) * 0.5f,
                          scale, r, g, b, a);
}

float
store_ui_draw_wrapped(const char *text, float x, float y, float max_w,
                      float line_h, float scale, int max_lines,
                      float r, float g, float b, float a)
{
    const char *p = text ? text : shell_str(SHELL_STR_EMPTY);
    float py = y;
    int lines = 0;

    while (*p && lines < max_lines) {
        char line[256];
        size_t len = 0;

        while (*p == ' ')
            p++;
        if (!*p)
            break;
        line[0] = '\0';
        while (*p && *p != ' ') {
            const char *wend = p;
            size_t wl;
            while (*wend && *wend != ' ')
                wend++;
            wl = (size_t)(wend - p);
            if (len > 0) {
                char probe[256];
                float tw;
                if (len + 1 + wl >= sizeof(probe))
                    break;
                memcpy(probe, line, len);
                probe[len] = ' ';
                memcpy(probe + len + 1, p, wl);
                probe[len + 1 + wl] = '\0';
                tw = render_text_width_face(RENDER_FONT_BODY, probe, scale);
                if (tw > max_w)
                    break;
                memcpy(line, probe, len + 1 + wl + 1);
                len = len + 1 + wl;
            } else {
                if (wl >= sizeof(line) - 1)
                    wl = sizeof(line) - 2;
                memcpy(line, p, wl);
                len = wl;
                line[len] = '\0';
            }
            p = wend;
            while (*p == ' ')
                p++;
        }
        render_draw_text_face_clipped(RENDER_FONT_BODY, line, x, py,
                                      scale, max_w, r, g, b, a);
        py += line_h;
        lines++;
        if (*p && *p != ' ')
            break;
    }
    return py - y;
}

void
store_ui_scrim(float w, float h)
{
    render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.62f);
}

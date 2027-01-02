/**
 * screen_library_view.c — OpenXMB Game Library screen (Sprint 69)
 *
 * Moved out of screen_home.c; uses library_model for filtering/selection,
 * library_live over the real /data/games scan and cover_registry for cover
 * textures.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_paths.h"
#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "ui_chrome.h"
#include "library_model.h"
#include "shell_strings.h"
#include "library_live.h"
#include "cover_registry.h"
#include "shell_icons.h"
#include "icon_registry.h"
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

static void library_storage_refresh(struct playos_shell *s);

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
    int pending = s->library_view.pending_filter;

    shell_library_view_state_reset(&s->library_view);
    s->library_view.filter = pending;
    s->library_view.pending_filter = LIBRARY_FILTER_ALL;
    screen_library_load(s, false);
    /* load(false) early-returns once scanned, so rebuild the live entries
     * wiped by the reset. */
    library_live_rebuild(s);
    library_storage_refresh(s);
}

bool
screen_library_view_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

static int
library_live_index(const struct playos_shell *s, const char *id)
{
    if (!s || !id)
        return -1;
    for (int i = 0; i < s->game_count; i++)
        if (strcmp(s->game_ids[i], id) == 0)
            return i;
    return -1;
}

static void
library_draw_cover(struct playos_shell *s, const struct library_entry *e,
                   float x, float y, float w, float h, float alpha)
{
    Texture2D tex = cover_registry_get(e->cover);
    int gi = (e->cover == NULL) ? library_live_index(s, e->id) : -1;
    Color tint = { 255, 255, 255,
                   (unsigned char)(library_clampf(alpha, 0.0f, 1.0f) * 255.0f) };

    if (gi >= 0 && screen_library_draw_icon(s, gi, x, y,
                                             w < h ? w : h, alpha))
        return;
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

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE &&
        shell_icons_draw_lucide("download", cx - size * 0.5f,
                                cy - size * 0.5f, size, r, g_out, b, a))
        return;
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

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE &&
        shell_icons_draw_lucide("hard-drive", cx - size * 0.5f,
                                cy - size * 0.5f, size, r, g_out, b, a))
        return;
    render_draw_rect_rounded_lines(cx - size * 0.42f, cy - size * 0.28f,
                                   size * 0.84f, size * 0.54f,
                                   size * 0.12f, th, r, g_out, b, a);
    render_draw_circle(cx + size * 0.25f, cy + size * 0.12f,
                       size * 0.06f, r, g_out, b, a);
    render_draw_line(cx - size * 0.26f, cy + size * 0.12f,
                     cx + size * 0.06f, cy + size * 0.12f, th * 0.8f,
                     r, g_out, b, a);
}

/* P1-S1: refresh the cached free-space line (enter + 5 s cadence while
 * visible); the draw path only reads the cache. */
static void
library_storage_refresh(struct playos_shell *s)
{
    struct statvfs st;

    if (statvfs(shell_data_dir(), &st) == 0 && st.f_frsize > 0) {
        unsigned long long bytes = (unsigned long long)st.f_bavail *
                                   (unsigned long long)st.f_frsize;
        shell_format_free_space_gb(bytes, s->library_view.storage_text,
                                   sizeof(s->library_view.storage_text));
    } else {
        snprintf(s->library_view.storage_text,
                 sizeof(s->library_view.storage_text), "%s",
                 shell_str(SHELL_STR_LIB_STORAGE_UNAVAILABLE));
    }
    s->library_view.storage_refresh_at = s->elapsed_time + 5.0;
}

static void
library_draw_search_icon(float cx, float cy, float size, float r, float g,
                         float b, float a)
{
    float rad = size * 0.28f;
    float th = size * 0.09f;

    if (icon_registry_pack() == SHELL_ICON_PACK_LUCIDE &&
        shell_icons_draw_lucide("search", cx - size * 0.5f,
                                cy - size * 0.5f, size, r, g, b, a))
        return;

    render_draw_circle_lines(cx - size * 0.06f, cy - size * 0.06f, rad,
                             r, g, b, a);
    render_draw_line(cx + size * 0.12f, cy + size * 0.12f,
                     cx + size * 0.34f, cy + size * 0.34f,
                     th, r, g, b, a);
}

static void
library_draw_sidebar(struct playos_shell *s, float u, float x, float y,
                     float w, float h, const int counts[3], int n, int page,
                     int pages)
{
    float pad = 18.0f * u;
    float inner_x = x + pad;
    float inner_w = w - pad * 2.0f;
    float cursor_y = y + pad;
    float search_h = 40.0f * u;
    float search_scale = xmb_font_scale(14.0f, u);
    float label_scale = xmb_font_scale(11.0f, u);
    float row_scale = xmb_font_scale(16.0f, u);
    float row_h = 34.0f * u;
    float row_px = (float)render_font_size(row_scale);
    float label_px = (float)render_font_size(label_scale);
    const char *filter_names[3];
    filter_names[0] = shell_str(SHELL_STR_LIB_FILTER_ALL);
    filter_names[1] = shell_str(SHELL_STR_LIB_FILTER_INSTALLED);
    filter_names[2] = shell_str(SHELL_STR_LIB_FILTER_DEMOS);
    char buf[96];

    render_draw_rect_rounded(x, y, w, h, 18.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.72f);
    render_draw_rect_rounded_lines(x, y, w, h, 18.0f * u, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.80f);

    /* Search field (touch opens the OSK). */
    s->library_search_x = inner_x;
    s->library_search_y = cursor_y;
    s->library_search_w = inner_w;
    s->library_search_h = search_h;
    s->library_search_valid = true;
    render_draw_rect_rounded(inner_x, cursor_y, inner_w, search_h,
                             10.0f * u, XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                             XMB_SURF_LOW_B, 0.88f);
    library_draw_search_icon(inner_x + 20.0f * u,
                             cursor_y + search_h * 0.5f, 17.0f * u,
                             XMB_OUTLINE_R, XMB_OUTLINE_G, XMB_OUTLINE_B,
                             0.90f);
    render_draw_text_face_clipped(RENDER_FONT_BODY,
                                  shell_str(SHELL_STR_LIB_SEARCH_PLACEHOLDER),
                                  inner_x + 40.0f * u,
                                  cursor_y + (search_h - (float)render_font_size(
                                      search_scale)) * 0.5f,
                                  search_scale, inner_w - 50.0f * u,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.78f);
    cursor_y += search_h + 24.0f * u;

    /* Filter list (active filter follows L1/R1). */
    render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_LIB_FILTERS),
                          inner_x, cursor_y,
                          label_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                          XMB_PRIMARY_B, 0.85f);
    cursor_y += label_px + 10.0f * u;
    for (int i = 0; i < 3; i++) {
        int active = s->library_view.filter == i;
        float ry = cursor_y + (float)i * row_h;

        if (active) {
            xmb_draw_text_glow_face(RENDER_FONT_BODY_MEDIUM,
                                    filter_names[i], inner_x + 14.0f * u,
                                    ry + (row_h - row_px) * 0.5f, row_scale,
                                    XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                    XMB_GLOW_CYAN_B, 0.20f);
        }
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, filter_names[i],
                              inner_x + 14.0f * u,
                              ry + (row_h - row_px) * 0.5f, row_scale,
                              active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                              active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                              active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                              active ? 1.0f : 0.92f);
        snprintf(buf, sizeof(buf), "%d", counts[i]);
        {
            float bw = render_text_width_face(RENDER_FONT_MONO, buf,
                                              label_scale);
            render_draw_text_face(RENDER_FONT_MONO, buf,
                                  inner_x + inner_w - bw,
                                  ry + (row_h - label_px) * 0.5f,
                                  label_scale,
                                  active ? XMB_PRIMARY_R
                                         : XMB_OUTLINE_R,
                                  active ? XMB_PRIMARY_G
                                         : XMB_OUTLINE_G,
                                  active ? XMB_PRIMARY_B
                                         : XMB_OUTLINE_B, 0.92f);
        }
    }
    cursor_y += row_h * 3.0f + 18.0f * u;

    render_draw_line(inner_x, cursor_y, inner_x + inner_w, cursor_y,
                     1.0f * u, XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                     XMB_OUTLINE_VAR_B, 0.60f);
    cursor_y += 18.0f * u;

    /* Sort: entries are name-sorted; alternate sorts are parked. */
    render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_LIB_SORT),
                          inner_x, cursor_y,
                          label_scale, XMB_PRIMARY_R, XMB_PRIMARY_G,
                          XMB_PRIMARY_B, 0.85f);
    cursor_y += label_px + 10.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM,
                                  shell_str(SHELL_STR_LIB_SORT_TITLE_AZ),
                                  inner_x + 14.0f * u,
                                  cursor_y + (row_h - row_px) * 0.5f,
                                  row_scale, inner_w - 20.0f * u,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 0.90f);
    cursor_y += row_h;
    render_draw_text_face_clipped(RENDER_FONT_BODY, UI_UNAVAILABLE_LABEL,
                                  inner_x + 14.0f * u,
                                  cursor_y + (row_h - row_px) * 0.5f,
                                  row_scale, inner_w - 20.0f * u,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.78f);

    /* Storage and page indicators anchored to the bottom. */
    {
        const char *storage = s->library_view.storage_text[0]
                              ? s->library_view.storage_text
                              : shell_str(SHELL_STR_LIB_STORAGE_UNAVAILABLE);
        float sscale = xmb_font_scale(13.0f, u);
        float spx = (float)render_font_size(sscale);
        float icon_sz = 18.0f * u;
        float sy;

        sy = y + h - pad - spx;
        library_draw_drive_icon(inner_x + icon_sz * 0.5f,
                                sy + spx * 0.5f, icon_sz,
                                XMB_PRIMARY_R, XMB_PRIMARY_G,
                                XMB_PRIMARY_B, 0.95f);
        render_draw_text_face(RENDER_FONT_MONO, storage,
                              inner_x + icon_sz + 8.0f * u, sy, sscale,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.92f);
        if (pages > 1) {
            snprintf(buf, sizeof(buf), shell_str(SHELL_STR_LIB_PAGE_FMT),
                     page + 1, pages, n);
            render_draw_text_face(RENDER_FONT_MONO, buf, inner_x,
                                  sy - spx * 1.6f, sscale,
                                  XMB_OUTLINE_R, XMB_OUTLINE_G,
                                  XMB_OUTLINE_B, 0.85f);
        }
    }
}

static void
library_draw_search_rail(struct playos_shell *s, float u, float x, float y,
                         float w, float h)
{
    float pad = 12.0f * u;
    float btn_sz = w - pad * 2.0f;
    float bx = x + pad;
    float by = y + pad;
    float icon_sz = 22.0f * u;

    render_draw_rect_rounded(x, y, w, h, 18.0f * u,
                             XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                             XMB_SURF_CONT_B, 0.72f);
    render_draw_rect_rounded_lines(x, y, w, h, 18.0f * u, 1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.80f);
    render_draw_rect_rounded(bx, by, btn_sz, btn_sz, 12.0f * u,
                             XMB_SURF_LOW_R, XMB_SURF_LOW_G,
                             XMB_SURF_LOW_B, 0.88f);
    shell_icons_draw_icon(s, SHELL_ICON_SEARCH,
                          bx + (btn_sz - icon_sz) * 0.5f,
                          by + (btn_sz - icon_sz) * 0.5f, icon_sz,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                          0.98f);
    s->library_search_x = bx;
    s->library_search_y = by;
    s->library_search_w = btn_sz;
    s->library_search_h = btn_sz;
    s->library_search_valid = true;
}

static void
library_draw_content(struct playos_shell *s, float u)
{
    struct library_provider provider_local;
    const struct library_provider *provider = &provider_local;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float header_h = 38.0f * u;
    float main_top = safe_y + header_h + 24.0f * u;
    float title_scale = xmb_font_scale(34.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float gap = 20.0f * u;
    float content_w = w - 2.0f * safe_x;
    float footer_bottom = h - safe_y - 12.0f * u;
    float grid_top = main_top + title_px + 22.0f * u;
    float rail_w = 64.0f * u;
    int sidebar_open = s->library_view.sidebar_open;
    int cols = sidebar_open ? 3 : 4;
    int page_size = cols * 2;
    float side_w = content_w * 0.22f;
    float grid_x = sidebar_open ? safe_x + side_w + gap
                                : safe_x + rail_w + gap;
    float grid_w = sidebar_open ? content_w - side_w - gap
                                : content_w - rail_w - gap;
    float card_w = (grid_w - gap * (float)(cols - 1)) / (float)cols;
    float card_h = (footer_bottom - grid_top - gap) * 0.5f;
    float title_card_scale = xmb_font_scale(18.0f, u);
    float sub_card_scale = xmb_font_scale(14.0f, u);
    float card_title_px = (float)render_font_size(title_card_scale);
    float card_sub_px = (float)render_font_size(sub_card_scale);
    float pad_x = 16.0f * u;
    float pad_y = 8.0f * u;
    float info_h = pad_y * 2.0f + card_title_px + 2.0f * u + card_sub_px;
    float cover_h = card_h - info_h;
    int vis[LIBRARY_MAX_ENTRIES];
    int n;
    int counts[3];
    int page, pages, first, show;

    library_live_provider_init(&provider_local, s);
    counts[0] = library_model_count(provider, LIBRARY_FILTER_ALL);
    counts[1] = library_model_count(provider, LIBRARY_FILTER_INSTALLED);
    counts[2] = library_model_count(provider, LIBRARY_FILTER_DEMOS);
    n = library_model_visible(provider, s->library_view.filter, vis, LIBRARY_MAX_ENTRIES);
    if (s->library_view.cursor >= n)
        s->library_view.cursor = n > 0 ? n - 1 : 0;
    if (s->library_view.cursor < 0)
        s->library_view.cursor = 0;

    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_LIB_TITLE),
                          safe_x,
                          main_top, title_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    page = n > 0 ? s->library_view.cursor / page_size : 0;
    pages = (n + page_size - 1) / page_size;
    if (pages < 1)
        pages = 1;

    if (sidebar_open) {
        library_draw_sidebar(s, u, safe_x, grid_top, side_w,
                             footer_bottom - grid_top, counts, n, page, pages);
    } else {
        library_draw_search_rail(s, u, safe_x, grid_top, rail_w,
                                 footer_bottom - grid_top);
    }

    first = page * page_size;
    show = n - first;
    if (show > page_size)
        show = page_size;
    if (n <= 0) {
        const char *msg = shell_str(s->library_view.filter == LIBRARY_FILTER_DEMOS
                                        ? SHELL_STR_LIB_NO_DEMOS
                                        : SHELL_STR_LIB_NO_GAMES);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, msg,
                              grid_x + 24.0f * u, grid_top + 40.0f * u,
                              xmb_font_scale(24.0f, u),
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_LIB_EMPTY_HINT),
                              grid_x + 24.0f * u, grid_top + 86.0f * u,
                              xmb_font_scale(14.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }
    for (int slot = 0; slot < show; slot++) {
        int k = first + slot;
        int ei = vis[k];
        const struct library_entry *e = provider->get(provider->ctx, ei);
        if (!e)
            continue;
        int focused = (k == s->library_view.cursor) && !s->topbar_focus;
        float col = (float)(slot % cols);
        float row = (float)(slot / cols);
        float x = grid_x + col * (card_w + gap);
        float y = grid_top + row * (card_h + gap);
        float rad = 20.0f * u;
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
                           card_h * 0.72f, XMB_GLOW_CYAN_R,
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
        library_draw_cover(s, e, x + 10.0f * u, y + 10.0f * u,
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
}

void
screen_library_view_update(struct playos_shell *s)
{
    struct library_provider provider;
    int vis[LIBRARY_MAX_ENTRIES];
    int n;

    if (s->library_view.storage_text[0] == '\0' ||
        s->elapsed_time >= s->library_view.storage_refresh_at)
        library_storage_refresh(s);

    library_live_provider_init(&provider, s);
    n = library_model_visible(&provider, s->library_view.filter, vis, 16);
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
        s->library_view.sidebar_open = !s->library_view.sidebar_open;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        ui_unavailable_toast(s, shell_str(SHELL_STR_LIB_SORTING_TOAST));
        return;
    }
    if (n <= 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
            shell_topbar_focus_enter(s);
        return;
    }
    if (cursor < 0)
        cursor = 0;
    if (cursor >= n)
        cursor = n - 1;
    {
        int cols = s->library_view.sidebar_open ? 3 : 4;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            cursor = library_model_move(cursor, LIBRARY_MOVE_LEFT, n, cols);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            cursor = library_model_move(cursor, LIBRARY_MOVE_RIGHT, n, cols);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (cursor < cols) {
                shell_topbar_focus_enter(s);
                return;
            }
            cursor = library_model_move(cursor, LIBRARY_MOVE_UP, n, cols);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            cursor = library_model_move(cursor, LIBRARY_MOVE_DOWN, n, cols);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            const struct library_entry *e =
                provider.get(provider.ctx, vis[cursor]);
            int gi = e ? library_live_index(s, e->id) : -1;
            if (gi >= 0) {
                s->selected_game_index = gi;
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                shell_switch_screen(s, SCREEN_GAME_DETAIL);
            } else {
                shell_toast_push(s, shell_str(SHELL_STR_LIB_GAME_NOT_FOUND),
                                 2.2);
            }
            return;
        }
    }
    s->library_view.cursor = cursor;
}


void
screen_library_view_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;

    if (w <= 0 || h <= 0)
        return;
    u = h / 720.0f;
    s->library_search_valid = false;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));
    library_draw_content(s, u);
}

/* Home preview of the real Game Library grid (all games), using the same
 * tile dimensions and card styling as the folded Game Library screen. It is
 * clipped to the Home preview area, so a second row may be only partially
 * visible. */
void
screen_library_view_draw_preview(struct playos_shell *s, float u,
                                 float x, float y, float w, float h,
                                 float alpha)
{
    struct library_provider live;
    const struct library_provider *provider = &live;
    int vis[LIBRARY_MAX_ENTRIES];
    int n;
    library_live_provider_init(&live, s);
    n = library_model_visible(provider, LIBRARY_FILTER_ALL, vis, LIBRARY_MAX_ENTRIES);
    const int cols = 4;
    const int rows = 2;
    float gap = 20.0f * u;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float content_w = (float)s->output_width - 2.0f * safe_x;
    float header_h = 38.0f * u;
    float main_top = safe_y + header_h + 24.0f * u;
    float lib_title_scale = xmb_font_scale(34.0f, u);
    float lib_title_px = (float)render_font_size(lib_title_scale);
    float grid_top = main_top + lib_title_px + 22.0f * u;
    float footer_bottom = (float)s->output_height - safe_y - 12.0f * u;
    float rail_w = 64.0f * u;
    float grid_w = content_w - rail_w - gap;
    float card_w = (grid_w - gap * (float)(cols - 1)) / (float)cols;
    float card_h = (footer_bottom - grid_top - gap) * 0.5f;
    float total_w = card_w * (float)cols + gap * (float)(cols - 1);
    float gx = x + (w - total_w) * 0.5f;
    float gy = y;
    float title_scale = xmb_font_scale(18.0f, u);
    float sub_scale = xmb_font_scale(14.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_px = (float)render_font_size(sub_scale);
    float pad_x = 16.0f * u;
    float pad_y = 8.0f * u;
    float info_h = pad_y * 2.0f + title_px + 2.0f * u + sub_px;
    float cover_h = card_h - info_h;

    if (n <= 0 || w <= 0.0f || h <= 0.0f || alpha <= 0.0f ||
        card_w <= 0.0f || card_h <= 0.0f)
        return;
    if (n > cols * rows)
        n = cols * rows;

    render_begin_scissor((int)x, (int)y, (int)w, (int)h);
    for (int slot = 0; slot < n; slot++) {
        const struct library_entry *e =
            provider->get(provider->ctx, vis[slot]);
        float col = (float)(slot % cols);
        float row = (float)(slot / cols);
        float cx = gx + col * (card_w + gap);
        float cy = gy + row * (card_h + gap);
        float rad = 20.0f * u;
        float op = (e && e->installed ? 0.90f : 0.75f) * alpha;
        float fr = e && e->installed ? XMB_SURF_CONT_R : XMB_SURF_LOW_R;
        float fg = e && e->installed ? XMB_SURF_CONT_G : XMB_SURF_LOW_G;
        float fb = e && e->installed ? XMB_SURF_CONT_B : XMB_SURF_LOW_B;
        float fa = (e && e->installed ? 0.75f : 0.65f) * alpha;
        float ba = (e && e->installed ? 0.80f : 0.60f) * alpha;
        char sub[96];

        if (!e)
            continue;
        render_draw_rect_rounded(cx, cy, card_w, card_h, rad,
                                 fr, fg, fb, fa);
        library_draw_cover(s, e, cx + 10.0f * u, cy + 10.0f * u,
                           card_w - 20.0f * u, cover_h - 10.0f * u, op);
        render_draw_rect_rounded_lines(cx, cy, card_w, card_h, rad,
                                       1.0f * u, XMB_OUTLINE_VAR_R,
                                       XMB_OUTLINE_VAR_G, XMB_OUTLINE_VAR_B,
                                       ba);
        snprintf(sub, sizeof(sub), "%s • %s", e->source, e->size);
        {
            float tx = cx + pad_x;
            float avail = card_w - pad_x * 2.0f - 26.0f * u;
            float ty = cy + cover_h + pad_y;

            render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          e->title, tx, ty, title_scale,
                                          avail, XMB_ON_SURF_R,
                                          XMB_ON_SURF_G, XMB_ON_SURF_B, op);
            render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, sub,
                                          tx, ty + title_px + 2.0f * u,
                                          sub_scale, avail,
                                          XMB_ON_SURF_VAR_R,
                                          XMB_ON_SURF_VAR_G,
                                          XMB_ON_SURF_VAR_B, 0.95f * op);
        }
        {
            float icy = cy + cover_h + info_h * 0.5f;
            float icx = cx + card_w - pad_x - 10.0f * u;

            if (e->installed) {
                render_draw_circle(icx, icy, 4.0f * u, XMB_PRIMARY_R,
                                   XMB_PRIMARY_G, XMB_PRIMARY_B,
                                   0.80f * op);
            } else {
                library_draw_download_icon(icx, icy, 24.0f * u,
                                           XMB_OUTLINE_R, XMB_OUTLINE_G,
                                           XMB_OUTLINE_B, op);
            }
        }
    }
    render_end_scissor();
}

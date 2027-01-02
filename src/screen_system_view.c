/**
 * screen_system_view.c — OpenXMB System & Power screen (Sprint 71)
 *
 * Two-column capsule grid: System actions and Power actions. Actions,
 * labels/values and modals stay in screen_system.c.
 *
 * Rows shrink to fit the viewport so every capsule is fully visible at once
 * (the 1080p System screen used to cut the Power rows in half); when the
 * viewport is genuinely too small the scroll snaps to whole-row boundaries
 * and a capsule is only drawn when it fits completely inside the viewport
 * (S140 follow-up).
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"

#include <stdio.h>
#include <string.h>

#define SYS_VIEW_ROW_H      46.0f
#define SYS_VIEW_ROW_MIN_H  30.0f
#define SYS_VIEW_ROW_GAP     8.0f
#define SYS_VIEW_HEAD_H     22.0f
#define SYS_VIEW_COLS        2

static int
system_modal_active(const struct playos_shell *s)
{
    return s->power_confirm || s->update_restart_confirm ||
           shell_update_modal_visible(&s->update_flow);
}

void
screen_system_view_enter(struct playos_shell *s)
{
    shell_system_view_state_reset(&s->system_view);
    /* Sprint 182: keep the Account row's link state/name current. */
    shell_account_refresh(s);
}

bool
screen_system_view_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

struct system_layout {
    float u, safe_x, safe_y, grid_top, footer_bottom, viewport_h;
    float head_h, row_h, row_gap, pitch, section_gap;
    float sys_rows_top, power_head_y, power_rows_top, content_h;
    float card_w, gap_x;
    int sys_count, power_count, total, sys_rows, power_rows;
};

static void
system_layout_compute(struct playos_shell *s, struct system_layout *L)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float title_px, main_top;
    float sys_bottom;

    memset(L, 0, sizeof(*L));
    if (w <= 0 || h <= 0)
        return;
    L->u = h / 720.0f;
    L->safe_x = XMB_SAFE_X * L->u;
    L->safe_y = XMB_SAFE_Y * L->u;
    title_px = (float)render_font_size(xmb_font_scale(42.0f, L->u));
    main_top = L->safe_y + 62.0f * L->u;
    L->grid_top = main_top + title_px + 36.0f * L->u;
    L->footer_bottom = h - L->safe_y - 40.0f * L->u;
    if (L->footer_bottom <= L->grid_top)
        L->footer_bottom = L->grid_top + 1.0f;
    L->viewport_h = L->footer_bottom - L->grid_top;

    L->sys_count = screen_system_item_count();
    L->power_count = screen_power_item_count();
    L->total = L->sys_count + L->power_count;
    L->sys_rows = (L->sys_count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;
    L->power_rows = (L->power_count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;
    L->head_h = SYS_VIEW_HEAD_H * L->u;
    L->row_gap = SYS_VIEW_ROW_GAP * L->u;
    L->section_gap = 16.0f * L->u;
    L->sys_rows_top = L->head_h + 8.0f * L->u;
    {
        /* Fit every capsule row into the viewport: a partially cut capsule
         * at the bottom edge is never acceptable. The design row height is
         * the cap; the minimum keeps the text legible and lets the snapped
         * scroll take over on tiny viewports. */
        float max_h = SYS_VIEW_ROW_H * L->u;
        float min_h = SYS_VIEW_ROW_MIN_H * L->u;
        int rows = L->sys_rows + L->power_rows;
        int gaps = (L->sys_rows > 1 ? L->sys_rows - 1 : 0) +
                   (L->power_rows > 1 ? L->power_rows - 1 : 0);
        float chrome = 2.0f * (L->head_h + 8.0f * L->u) + L->section_gap;
        float avail = L->viewport_h - chrome - (float)gaps * L->row_gap;
        float fit = rows > 0 ? avail / (float)rows : max_h;

        if (fit < min_h)
            fit = min_h;
        L->row_h = fit < max_h ? fit : max_h;
        L->pitch = L->row_h + L->row_gap;
    }
    sys_bottom = L->sys_rows_top
               + (L->sys_rows > 0 ? (float)L->sys_rows * L->row_h
                                  + (float)(L->sys_rows - 1) * L->row_gap
                                  : 0.0f);
    L->power_head_y = sys_bottom + L->section_gap;
    L->power_rows_top = L->power_head_y + L->head_h + 8.0f * L->u;
    L->content_h = L->power_rows_top
                 + (L->power_rows > 0 ? (float)L->power_rows * L->row_h
                                      + (float)(L->power_rows - 1) * L->row_gap
                                      : 0.0f);
    L->gap_x = 16.0f * L->u;
    L->card_w = (w - 2.0f * L->safe_x - L->gap_x) / 2.0f;
}

static float
system_row_top(const struct system_layout *L, int index, int sys_count)
{
    int is_power = index >= sys_count;
    int local = is_power ? index - sys_count : index;
    int row = local / SYS_VIEW_COLS;

    return (is_power ? L->power_rows_top : L->sys_rows_top) +
           (float)row * L->pitch;
}

/* Scroll positions that put a whole row (or the Power heading) at the top of
 * the viewport. */
static int
system_scroll_stops(const struct system_layout *L, float *stops, int max_stops)
{
    int n = 0;
    int k;

    if (max_stops <= 0)
        return 0;
    stops[n++] = 0.0f;
    for (k = 1; k < L->sys_rows && n < max_stops; k++)
        stops[n++] = L->sys_rows_top + (float)k * L->pitch;
    if (L->power_rows > 0 && n < max_stops)
        stops[n++] = L->power_head_y;
    for (k = 1; k < L->power_rows && n < max_stops; k++)
        stops[n++] = L->power_rows_top + (float)k * L->pitch;
    return n;
}

/* Snap a desired scroll offset to the closest stop that keeps the focused
 * capsule fully inside the viewport, so scrolling never parks mid-row. */
static float
system_scroll_snap(const struct system_layout *L, int cursor, int sys_count,
                   float desired)
{
    float stops[64];
    float max = L->content_h - L->viewport_h;
    float row_top;
    float best = 0.0f;
    float best_dist = -1.0f;
    int n, i;

    if (max < 0.0f)
        max = 0.0f;
    if (max <= 0.0f)
        return 0.0f;
    if (cursor < 0 || cursor >= L->total)
        cursor = 0;
    row_top = system_row_top(L, cursor, sys_count);
    n = system_scroll_stops(L, stops, 64);
    for (i = 0; i < n; i++) {
        float s = stops[i] > max ? max : stops[i];
        float dist = s > desired ? s - desired : desired - s;
        int row_ok = row_top >= s - 0.5f &&
                     row_top + L->row_h <= s + L->viewport_h + 0.5f;

        if (!row_ok)
            dist += 1000000.0f;
        if (best_dist < 0.0f || dist < best_dist) {
            best_dist = dist;
            best = s;
        }
    }
    return best;
}

static void
system_scroll_to_cursor(struct playos_shell *s, const struct system_layout *L,
                        int cursor)
{
    float top, bottom, margin, scroll, max;

    if (L->total <= 0 || L->viewport_h <= 0.0f)
        return;
    top = system_row_top(L, cursor, L->sys_count);
    bottom = top + L->row_h;
    margin = 6.0f * L->u;
    scroll = s->system_view.scroll;
    if (top - margin < scroll)
        scroll = top - margin;
    if (bottom + margin > scroll + L->viewport_h)
        scroll = bottom + margin - L->viewport_h;
    if (scroll < 0.0f)
        scroll = 0.0f;
    max = L->content_h - L->viewport_h;
    if (max < 0.0f)
        max = 0.0f;
    if (scroll > max)
        scroll = max;
    s->system_view.scroll = system_scroll_snap(L, cursor, L->sys_count, scroll);
}

void
screen_system_view_update(struct playos_shell *s)
{
    struct system_layout L;
    int sys_count, power_count, total, cursor;

    if (system_modal_active(s)) {
        screen_system_update_modal(s);
        return;
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    sys_count = screen_system_item_count();
    power_count = screen_power_item_count();
    total = sys_count + power_count;
    cursor = s->system_view.cursor;
    if (cursor < 0)
        cursor = 0;
    if (total > 0 && cursor >= total)
        cursor = total - 1;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        int is_power = cursor >= sys_count;
        int base = is_power ? sys_count : 0;
        int local = cursor - base;
        if (local % SYS_VIEW_COLS > 0) {
            cursor--;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        int is_power = cursor >= sys_count;
        int count = is_power ? power_count : sys_count;
        int base = is_power ? sys_count : 0;
        int local = cursor - base;
        if (local % SYS_VIEW_COLS == 0 && local + 1 < count) {
            cursor++;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        int is_power = cursor >= sys_count;
        int count = is_power ? power_count : sys_count;
        int base = is_power ? sys_count : 0;
        int local = cursor - base;
        int row = local / SYS_VIEW_COLS;
        int col = local % SYS_VIEW_COLS;
        int rows = (count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;

        if (row > 0) {
            local -= SYS_VIEW_COLS;
            if (local >= count)
                local = count - 1;
            cursor = base + local;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (is_power && sys_count > 0) {
            int t = ((sys_count - 1) / SYS_VIEW_COLS) * SYS_VIEW_COLS + col;
            if (t >= sys_count)
                t = sys_count - 1;
            cursor = t;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else {
            shell_topbar_focus_enter(s);
            return;
        }
        (void)rows;
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        int is_power = cursor >= sys_count;
        int count = is_power ? power_count : sys_count;
        int base = is_power ? sys_count : 0;
        int local = cursor - base;
        int row = local / SYS_VIEW_COLS;
        int col = local % SYS_VIEW_COLS;
        int rows = (count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;

        if (row + 1 < rows) {
            local += SYS_VIEW_COLS;
            if (local >= count)
                local = count - 1;
            cursor = base + local;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (!is_power && power_count > 0) {
            int t = col < power_count ? col : power_count - 1;
            cursor = sys_count + t;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        if (cursor < sys_count)
            screen_system_activate(s, cursor);
        else
            screen_power_activate(s, cursor - sys_count);
    }
    s->system_view.cursor = cursor;
    system_layout_compute(s, &L);
    system_scroll_to_cursor(s, &L, cursor);
}

static void
draw_group_heading(const char *text, float x, float y, float u)
{
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, text, x, y,
                          xmb_font_scale(15.0f, u),
                          XMB_OUTLINE_R, XMB_OUTLINE_G, XMB_OUTLINE_B, 0.95f);
}

static void
draw_item_card(struct playos_shell *s, float u, float x, float y, float w,
               float h, const char *label, const char *value, int focused)
{
    float radius = 12.0f * u;
    float pad = 16.0f * u;
    float label_scale = xmb_font_scale(17.0f, u);
    float val_scale = xmb_font_scale(13.0f, u);
    float label_px = (float)render_font_size(label_scale);
    float val_px = (float)render_font_size(val_scale);
    float val_w = value && value[0]
                ? render_text_width_face(RENDER_FONT_MONO, value, val_scale)
                : 0.0f;
    float avail = w - 2.0f * pad - (val_w > 0.0f ? val_w + 12.0f * u : 0.0f);

    if (focused) {
        xmb_draw_glow(x + w * 0.5f, y + h * 0.5f, h * 0.85f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.30f);
        render_draw_rect_rounded(x, y, w, h, radius,
                                 XMB_SURF_HIGH_R, XMB_SURF_HIGH_G,
                                 XMB_SURF_HIGH_B, 0.88f);
        render_draw_rect_rounded_lines(x, y, w, h, radius, 2.0f * u,
                                       XMB_FOCUS_R, XMB_FOCUS_G,
                                       XMB_FOCUS_B, 1.0f);
    } else {
        render_draw_rect_rounded(x, y, w, h, radius,
                                 XMB_SURF_CONT_R, XMB_SURF_CONT_G,
                                 XMB_SURF_CONT_B, 0.55f);
        render_draw_rect_rounded_lines(x, y, w, h, radius, 1.0f * u,
                                       XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                       XMB_OUTLINE_VAR_B, 0.70f);
    }

    if (focused)
        xmb_draw_text_glow_face(RENDER_FONT_BODY_MEDIUM, label,
                                x + pad, y + (h - label_px) * 0.5f,
                                label_scale, XMB_GLOW_CYAN_R,
                                XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.22f);
    render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, label,
                                  x + pad, y + (h - label_px) * 0.5f,
                                  label_scale, avail,
                                  focused ? XMB_ON_SURF_R
                                          : XMB_ON_SURF_VAR_R,
                                  focused ? XMB_ON_SURF_G
                                          : XMB_ON_SURF_VAR_G,
                                  focused ? XMB_ON_SURF_B
                                          : XMB_ON_SURF_VAR_B,
                                  1.0f);
    if (value && value[0]) {
        render_draw_text_face(RENDER_FONT_MONO, value,
                              x + w - pad - val_w,
                              y + (h - val_px) * 0.5f, val_scale,
                              focused ? XMB_PRIMARY_R : XMB_OUTLINE_R,
                              focused ? XMB_PRIMARY_G : XMB_OUTLINE_G,
                              focused ? XMB_PRIMARY_B : XMB_OUTLINE_B,
                              0.96f);
    }
    (void)s;
}

void
screen_system_view_draw(struct playos_shell *s)
{
    struct system_layout L;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float title_px, main_top, scroll;
    int cursor;

    if (w <= 0 || h <= 0)
        return;
    system_layout_compute(s, &L);
    if (L.u <= 0.0f)
        return;
    cursor = s->system_view.cursor;
    if (cursor < 0)
        cursor = 0;
    if (L.total > 0 && cursor >= L.total)
        cursor = L.total - 1;
    scroll = s->system_view.scroll;
    if (scroll < 0.0f)
        scroll = 0.0f;
    {
        float max = L.content_h - L.viewport_h;
        if (max < 0.0f)
            max = 0.0f;
        if (scroll > max)
            scroll = max;
    }
    scroll = system_scroll_snap(&L, cursor, L.sys_count, scroll);

    title_px = (float)render_font_size(xmb_font_scale(42.0f, L.u));
    main_top = L.safe_y + 62.0f * L.u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, L.u);
    xmb_draw_topbar(s, L.u, shell_topbar_selected_nav(s));

    render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_SYSTEM), L.safe_x,
                          main_top, xmb_font_scale(42.0f, L.u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, shell_str(SHELL_STR_UPDATES_DEVICE_AND_POWER),
                          L.safe_x, main_top + title_px + 6.0f * L.u,
                          xmb_font_scale(15.0f, L.u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    render_begin_scissor(0, (int)L.grid_top, (int)w, (int)L.viewport_h);
    /* A section heading is only drawn when its first capsule row fits
     * completely in the viewport (no orphan heading, no half capsule). */
    {
        float sys0 = L.grid_top + L.sys_rows_top - scroll;
        float pow0 = L.grid_top + L.power_rows_top - scroll;

        if (L.sys_count > 0 && sys0 >= L.grid_top - 0.5f &&
            sys0 + L.row_h <= L.footer_bottom + 0.5f)
            draw_group_heading("System", L.safe_x,
                               L.grid_top + 0.0f - scroll, L.u);
        if (L.power_count > 0 && pow0 >= L.grid_top - 0.5f &&
            pow0 + L.row_h <= L.footer_bottom + 0.5f)
            draw_group_heading("Power", L.safe_x,
                               L.grid_top + L.power_head_y - scroll, L.u);
    }

    for (int i = 0; i < L.total; i++) {
        int is_power = (i >= L.sys_count);
        int local = is_power ? i - L.sys_count : i;
        int row = local / SYS_VIEW_COLS;
        int col = local % SYS_VIEW_COLS;
        float x = L.safe_x + (float)col * (L.card_w + L.gap_x);
        float y = L.grid_top
                + (is_power ? L.power_rows_top : L.sys_rows_top)
                + (float)row * L.pitch - scroll;
        char value[96] = {0};
        const char *label;

        /* Draw a capsule only when it is fully inside the viewport. */
        if (y < L.grid_top - 0.5f || y + L.row_h > L.footer_bottom + 0.5f)
            continue;
        if (is_power) {
            label = screen_power_item_label(local);
            screen_power_item_value(s, local, value, sizeof(value));
        } else {
            label = screen_system_item_label(local);
            screen_system_item_value(s, local, value, sizeof(value));
        }
        draw_item_card(s, L.u, x, y, L.card_w, L.row_h,
                       label, value, i == cursor && !s->topbar_focus);
    }
    render_end_scissor();

    screen_system_draw_modal(s);
}

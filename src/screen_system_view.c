/**
 * screen_system_view.c — OpenXMB System & Power screen (Sprint 71)
 *
 * Flat 13-row, two-column grid: System actions 0..9 and Power actions 0..2.
 * Actions, labels/values and modals stay in screen_system.c.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"

#include <stdio.h>
#include <string.h>

#define SYS_VIEW_ROW_H      46.0f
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
}

bool
screen_system_view_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_system_view_update(struct playos_shell *s)
{
    int sys_count = screen_system_item_count();
    int power_count = screen_power_item_count();
    int total = sys_count + power_count;
    int cursor = s->system_view.cursor;

    if (system_modal_active(s)) {
        screen_system_update_modal(s);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    if (cursor < 0)
        cursor = 0;
    if (cursor >= total)
        cursor = total - 1;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        if (cursor % SYS_VIEW_COLS > 0)
            cursor--;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        if (cursor + 1 < total && cursor % SYS_VIEW_COLS == 0)
            cursor++;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        if (cursor < SYS_VIEW_COLS) {
            shell_topbar_focus_enter(s);
            return;
        }
        cursor -= SYS_VIEW_COLS;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        if (cursor + SYS_VIEW_COLS < total)
            cursor += SYS_VIEW_COLS;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        if (cursor < sys_count)
            screen_system_activate(s, cursor);
        else
            screen_power_activate(s, cursor - sys_count);
    }
    s->system_view.cursor = cursor;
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
    static const struct xmb_hint_item hints[2] = {
        { "A", "Select", 0, 1 },
        { "B", "Back", 0, 0 },
    };
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;
    float safe_x, safe_y, main_top, title_px;
    float grid_top, sys_rows_top, power_head_y, power_rows_top;
    float gap_x, card_w, pitch, row_draw_h;
    int sys_count, power_count, total, cursor;

    if (w <= 0 || h <= 0)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;
    title_px = (float)render_font_size(xmb_font_scale(42.0f, u));
    sys_count = screen_system_item_count();
    power_count = screen_power_item_count();
    total = sys_count + power_count;
    cursor = s->system_view.cursor;
    if (cursor < 0)
        cursor = 0;
    if (cursor >= total)
        cursor = total - 1;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, shell_topbar_selected_nav(s));

    main_top = safe_y + 62.0f * u;
    render_draw_text_face(RENDER_FONT_DISPLAY, "System", safe_x,
                          main_top, xmb_font_scale(42.0f, u),
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY, "Updates, device and power",
                          safe_x, main_top + title_px + 6.0f * u,
                          xmb_font_scale(15.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    grid_top = main_top + title_px + 36.0f * u;
    {
        int sys_rows = (sys_count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;
        int power_rows = (power_count + SYS_VIEW_COLS - 1) / SYS_VIEW_COLS;
        int total_rows = sys_rows + power_rows;
        int total_gaps = (sys_rows > 0 ? sys_rows - 1 : 0)
                       + (power_rows > 0 ? power_rows - 1 : 0);
        float head_h = SYS_VIEW_HEAD_H * u;
        float row_gap = SYS_VIEW_ROW_GAP * u;
        float row_h = SYS_VIEW_ROW_H * u;
        float fixed = (head_h + 8.0f * u) * 2.0f + 16.0f * u;
        float base_rows = (float)total_rows * row_h
                        + (float)total_gaps * row_gap;
        float footer_bottom = h - safe_y - 12.0f * u;
        float avail = footer_bottom - grid_top;

        if (total_rows > 0 && avail > fixed + base_rows) {
            float extra = avail - fixed - base_rows;
            float add_row = extra * 0.6f / (float)total_rows;
            float add_gap = total_gaps > 0
                          ? extra * 0.4f / (float)total_gaps
                          : 0.0f;

            row_h += add_row;
            row_gap += add_gap;
        }
        if (row_h > 70.0f * u)
            row_h = 70.0f * u;
        sys_rows_top = grid_top + head_h + 8.0f * u;
        pitch = row_h + row_gap;
        row_draw_h = row_h;
        {
            float sys_bottom = sys_rows_top
                             + (float)sys_rows * row_h
                             + (float)(sys_rows - 1) * row_gap;
            power_head_y = sys_bottom + 16.0f * u;
            power_rows_top = power_head_y + head_h + 8.0f * u;
        }
        gap_x = 16.0f * u;
        card_w = (w - 2.0f * safe_x - gap_x) / 2.0f;
    }

    draw_group_heading("System", safe_x, grid_top, u);
    draw_group_heading("Power", safe_x, power_head_y, u);

    for (int i = 0; i < total; i++) {
        int is_power = (i >= sys_count);
        int local = is_power ? i - sys_count : i;
        int row = local / SYS_VIEW_COLS;
        int col = local % SYS_VIEW_COLS;
        float x = safe_x + (float)col * (card_w + gap_x);
        float y = (is_power ? power_rows_top : sys_rows_top)
                + (float)row * pitch;
        char value[96] = {0};
        const char *label;

        if (is_power) {
            label = screen_power_item_label(local);
            screen_power_item_value(s, local, value, sizeof(value));
        } else {
            label = screen_system_item_label(local);
            screen_system_item_value(s, local, value, sizeof(value));
        }
        draw_item_card(s, u, x, y, card_w, row_draw_h,
                       label, value, i == cursor && !s->topbar_focus);
    }

    xmb_draw_hint_row(s, u, hints, 2);
    screen_system_draw_modal(s);
}

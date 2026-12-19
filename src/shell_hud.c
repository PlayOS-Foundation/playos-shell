/**
 * shell_hud.c — S60 top status HUD rendering
 *
 * Draws the translucent top strip from the pure hud_model slots. Fields are
 * real state only; no fabricated wattage; drop order follows Decision 7.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_theme.h"
#include "hud_model.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "shell_tokens.h"
#include "layout_math.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static float
hud_scale(struct playos_shell *s)
{
    return ui_font_scale((float)s->output_height, UI_FONT_HUD_FRAC);
}

static float
battery_glyph_draw(float x, float y, float scale, int pct, int charging,
                   const struct shell_theme *t)
{
    float bw = scale * 9.0f;
    float bh = scale * 4.6f;
    float outline_a = 0.78f;

    render_draw_rect_lines(x, y, bw, bh, 1.2f,
                           t->text_r, t->text_g, t->text_b, outline_a);
    render_draw_rect(x + bw, y + bh * 0.25f, scale * 1.4f, bh * 0.5f,
                     t->text_r, t->text_g, t->text_b, outline_a);

    if (pct > 0) {
        float fr, fg, fb;
        if (pct <= 15)      { fr = 0.92f; fg = 0.31f; fb = 0.24f; }
        else if (pct <= 30) { fr = 0.92f; fg = 0.74f; fb = 0.27f; }
        else                { fr = 0.35f; fg = 0.82f; fb = 0.47f; }
        float fill_w = (bw - 2.0f) * (float)(pct > 100 ? 100 : pct) / 100.0f;
        render_draw_rect(x + 1.0f, y + 1.0f, fill_w, bh - 2.0f,
                         fr, fg, fb, 1.0f);
    }

    if (charging) {
        float cx = x + bw * 0.45f;
        float cr = 0.98f, cg = 0.90f, cb = 0.47f;
        render_draw_triangle(cx + scale * 1.8f, y + bh * 0.10f,
                             cx - scale * 0.9f, y + bh * 0.55f,
                             cx + scale * 0.7f, y + bh * 0.55f,
                             cr, cg, cb, 1.0f);
        render_draw_triangle(cx + scale * 1.8f, y + bh * 0.10f,
                             cx + scale * 0.7f, y + bh * 0.55f,
                             cx - scale * 0.2f, y + bh * 0.95f,
                             cr, cg, cb, 1.0f);
    }

    return bw + scale * 3.0f;
}

static float
slot_width(const struct hud_slot *sl, float scale, const struct playos_shell *s,
           bool net_text_hidden)
{
    switch (sl->id) {
    case HUD_SLOT_BRAND:
        return render_text_width_bold(sl->text, scale);
    case HUD_SLOT_BATTERY:
        return scale * 9.0f + scale * 3.0f +
               render_text_width(sl->text, scale);
    case HUD_SLOT_USER: {
        float font_px = (float)render_font_size(scale);
        return font_px * 0.72f + font_px * 0.30f +
               render_text_width(sl->text, scale);
    }
    case HUD_SLOT_NETWORK: {
        float font_px = (float)render_font_size(scale);
        float w = font_px * 1.10f;
        if (!net_text_hidden) {
            w += font_px * 0.28f + render_text_width(sl->text, scale);
        }
        return w;
    }
    case HUD_SLOT_THERMAL: {
        float font_px = (float)render_font_size(scale);
        return render_text_width(sl->text, scale) + font_px * 0.8f;
    }
    default:
        (void)s;
        return render_text_width(sl->text, scale);
    }
}

void
shell_hud_draw(struct playos_shell *s)
{
    if (!s || s->status_bar_mode == SHELL_STATUS_BAR_OFF)
        return;

    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    if (w <= 0 || h <= 0)
        return;

    char time_text[16] = {0};
    char date_text[64] = {0};
    int have_clock = shell_clock_text(time_text, sizeof(time_text),
                                      date_text, sizeof(date_text));

    struct hud_input in;
    memset(&in, 0, sizeof(in));
    in.status_mode = s->status_bar_mode;
    in.power_valid = s->power_info_valid;
    in.battery_percent = s->power_info.battery_percent;
    in.power_state = (int)s->power_info.power_state;
    in.thermal_state = (int)s->power_info.thermal_state;
    in.active_profile = (int)s->power_info.active_profile;
    in.net_state = net_state(s);
    in.net_ssid = net_ssid(s);
    in.clock_valid = have_clock != 0;
    in.clock_text = time_text;
    in.date_text = date_text;
    in.display_valid = s->display_info_valid;
    in.refresh_hz = (float)s->display_refresh_hz;
    in.user_name = (s->profile_signed_in && s->profile_name[0])
                   ? s->profile_name : NULL;

    struct hud_model m;
    hud_model_build(&in, &m);

    float fh = (float)h;
    float fw = (float)w;
    float bar_h = layout_hud_height(fh, s->status_bar_mode);
    if (bar_h < 1.0f)
        return;
    float scale = hud_scale(s);
    float font_px = (float)render_font_size(scale);
    float edge = fw * UI_SIDE_MARGIN_FRAC;
    float gap_in = h * 0.012f;
    float gap_cluster = h * 0.028f;

    /* Fit slots: drop by priority (date -> user -> SSID text -> profile ->
     * refresh -> clock). Priority 0 slots and the network icon never drop. */
    bool drop_left[3] = { false, false, false };
    bool drop_right[8] = { false, false, false, false, false, false, false, false };
    bool net_text_hidden = false;
    bool net_text_dropped = false;

    for (;;) {
        float lw = 0.0f;
        for (int i = 0; i < m.left_count; i++) {
            if (drop_left[i])
                continue;
            if (lw > 0.0f)
                lw += gap_in;
            lw += slot_width(&m.left[i], scale, s, false);
        }
        float rw = 0.0f;
        for (int i = 0; i < m.right_count; i++) {
            if (drop_right[i])
                continue;
            if (rw > 0.0f)
                rw += gap_in;
            rw += slot_width(&m.right[i], scale, s, net_text_hidden);
        }
        if (lw + rw + gap_cluster <= fw - edge * 2.0f)
            break;

        int best_prio = 100;
        int best_side = -1;
        int best_idx = -1;
        bool best_net_text = false;
        for (int i = 0; i < m.left_count; i++) {
            if (drop_left[i] || m.left[i].priority <= 0)
                continue;
            if (m.left[i].priority < best_prio) {
                best_prio = m.left[i].priority;
                best_side = 0;
                best_idx = i;
                best_net_text = false;
            }
        }
        for (int i = 0; i < m.right_count; i++) {
            if (drop_right[i] || m.right[i].priority <= 0)
                continue;
            if (m.right[i].id == HUD_SLOT_NETWORK && !net_text_dropped) {
                if (m.right[i].priority < best_prio) {
                    best_prio = m.right[i].priority;
                    best_side = 1;
                    best_idx = i;
                    best_net_text = true;
                }
                continue;
            }
            if (m.right[i].priority < best_prio) {
                best_prio = m.right[i].priority;
                best_side = 1;
                best_idx = i;
                best_net_text = false;
            }
        }
        if (best_side < 0)
            break;
        if (best_net_text) {
            net_text_hidden = true;
            net_text_dropped = true;
        } else if (best_side == 0) {
            drop_left[best_idx] = true;
        } else {
            drop_right[best_idx] = true;
        }
    }

    /* Strip background + hairline. */
    render_draw_rect(0.0f, 0.0f, fw, bar_h,
                     t->bg_r * 0.55f, t->bg_g * 0.55f, t->bg_b * 0.55f,
                     0.78f);
    render_draw_rect(0.0f, bar_h - 1.0f, fw, 1.0f,
                     t->dim_r, t->dim_g, t->dim_b, 0.20f);

    float text_y = (bar_h - font_px) * 0.5f;
    if (text_y < 0.0f)
        text_y = 0.0f;

    /* Left cluster. */
    float x = edge;
    for (int i = 0; i < m.left_count; i++) {
        if (drop_left[i])
            continue;
        const struct hud_slot *sl = &m.left[i];
        if (x > edge)
            x += gap_in;
        float wslot = slot_width(sl, scale, s, false);
        if (sl->id == HUD_SLOT_BRAND) {
            render_draw_text_bold_clipped(sl->text, x, text_y, scale,
                                          wslot + 1.0f,
                                          t->text_r, t->text_g, t->text_b,
                                          0.98f);
        } else if (sl->id == HUD_SLOT_CLOCK) {
            render_draw_text_clipped(sl->text, x, text_y, scale, wslot + 1.0f,
                                     t->text_r, t->text_g, t->text_b, 0.92f);
        } else {
            render_draw_text_clipped(sl->text, x, text_y, scale, wslot + 1.0f,
                                     t->dim_r, t->dim_g, t->dim_b, 0.90f);
        }
        x += wslot;
    }

    /* Right cluster: compute total then draw left-to-right. */
    float rtotal = 0.0f;
    for (int i = 0; i < m.right_count; i++) {
        if (drop_right[i])
            continue;
        if (rtotal > 0.0f)
            rtotal += gap_in;
        rtotal += slot_width(&m.right[i], scale, s, net_text_hidden);
    }
    float rx = fw - edge - rtotal;
    for (int i = 0; i < m.right_count; i++) {
        if (drop_right[i])
            continue;
        const struct hud_slot *sl = &m.right[i];
        float wslot = slot_width(sl, scale, s, net_text_hidden);
        if (rx > fw - edge - rtotal)
            rx += gap_in;

        switch (sl->id) {
        case HUD_SLOT_USER: {
            float chip = font_px * 0.72f;
            float ur, ug, ub;
            shell_profile_color_rgb(s->profile_color, &ur, &ug, &ub);
            render_draw_rect_rounded(rx, text_y + (font_px - chip) * 0.5f,
                                     chip, chip, chip * 0.5f,
                                     ur, ug, ub, 1.0f);
            float tx = rx + chip + font_px * 0.30f;
            render_draw_text_clipped(sl->text, tx, text_y, scale,
                                     rx + wslot - tx + 1.0f,
                                     t->text_r, t->text_g, t->text_b, 0.95f);
            break;
        }
        case HUD_SLOT_NETWORK: {
            float isz = font_px * 1.10f;
            shell_icons_draw_category_icon(SHELL_THEME_SLOT_NETWORK, rx,
                                    text_y + (font_px - isz) * 0.5f,
                                    isz, 0.92f);
            if (!net_text_hidden) {
                float tx = rx + isz + font_px * 0.28f;
                render_draw_text_clipped(sl->text, tx, text_y, scale,
                                         rx + wslot - tx + 1.0f,
                                         t->text_r, t->text_g, t->text_b,
                                         0.88f);
            }
            break;
        }
        case HUD_SLOT_THERMAL: {
            float tr, tg, tb;
            if (s->power_info.thermal_state == PLAYOS_THERMAL_WARM) {
                tr = 1.00f; tg = 0.85f; tb = 0.30f;
            } else if (s->power_info.thermal_state == PLAYOS_THERMAL_HOT) {
                tr = 1.00f; tg = 0.55f; tb = 0.20f;
            } else {
                tr = 1.00f; tg = 0.25f; tb = 0.25f;
            }
            float pad = font_px * 0.40f;
            float ch = font_px * 1.10f;
            float cy = (bar_h - ch) * 0.5f;
            render_draw_rect_rounded(rx, cy, wslot, ch, ch * 0.5f,
                                     tr, tg, tb, 0.20f);
            render_draw_rect_rounded_lines(rx, cy, wslot, ch, ch * 0.5f,
                                           1.0f, tr, tg, tb, 0.70f);
            render_draw_text(sl->text, rx + pad, text_y, scale,
                             tr, tg, tb, 1.0f);
            break;
        }
        case HUD_SLOT_BATTERY: {
            int pct = s->power_info_valid
                      ? s->power_info.battery_percent : -1;
            int charging = s->power_info_valid &&
                s->power_info.power_state == PLAYOS_POWER_STATE_CHARGING;
            float gw = battery_glyph_draw(rx,
                                          text_y + (font_px - scale * 4.6f) * 0.5f,
                                          scale, pct, charging, t);
            render_draw_text_clipped(sl->text, rx + gw, text_y, scale,
                                     rx + wslot - (rx + gw) + 1.0f,
                                     t->text_r, t->text_g, t->text_b, 0.90f);
            break;
        }
        default:
            render_draw_text_clipped(sl->text, rx, text_y, scale,
                                     wslot + 1.0f,
                                     t->dim_r, t->dim_g, t->dim_b, 0.88f);
            break;
        }
        rx += wslot;
    }
}

static void
login_time_12h(const char *in, char *out, size_t outsz)
{
    const char *p = in;
    const char *tilde = "";
    int hh = 0, mm = 0;

    if (!in || !in[0]) {
        snprintf(out, outsz, "--:--");
        return;
    }
    if (*p == '~') {
        tilde = "~";
        p++;
    }
    if (sscanf(p, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh <= 23) {
        const char *ampm = hh >= 12 ? "PM" : "AM";
        int h12 = hh % 12;
        if (h12 == 0)
            h12 = 12;
        snprintf(out, outsz, "%s%d:%02d %s", tilde, h12, mm, ampm);
    } else {
        snprintf(out, outsz, "%s", in);
    }
}

static float
login_battery_width(float icon_size)
{
    return icon_size * 0.90f;
}

static float
login_tracked_width(const char *text, float scale, float tracking)
{
    float total = 0.0f;
    char ch[2] = {0, 0};

    if (!text)
        return 0.0f;
    for (const char *p = text; *p; p++) {
        ch[0] = *p;
        total += render_text_width_face(RENDER_FONT_MONO, ch, scale) + tracking;
    }
    if (total > tracking)
        total -= tracking;
    return total;
}

static void
login_draw_tracked(const char *text, float x, float y, float scale,
                   float tracking, float r, float g, float b, float a)
{
    char ch[2] = {0, 0};

    if (!text)
        return;
    for (const char *p = text; *p; p++) {
        float cw;
        ch[0] = *p;
        render_draw_text_face(RENDER_FONT_MONO, ch, x, y, scale,
                              r, g, b, a);
        cw = render_text_width_face(RENDER_FONT_MONO, ch, scale);
        x += cw + tracking;
    }
}

static void
login_battery_icon(float x, float y, float icon_size, int pct)
{
    float bw = icon_size * 0.78f;
    float bh = icon_size * 0.46f;
    float by = y + (icon_size - bh) * 0.5f;

    render_draw_rect_rounded_lines(x, by, bw, bh, bh * 0.20f,
                                   icon_size * 0.075f,
                                   XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                                   0.92f);
    render_draw_rect(x + bw, by + bh * 0.25f, icon_size * 0.09f,
                     bh * 0.50f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                     0.92f);
    if (pct > 0) {
        float p = pct > 100 ? 100.0f : (float)pct;
        float inset = icon_size * 0.07f;
        float fw = (bw - inset * 2.0f) * p / 100.0f;
        if (fw > 0.0f)
            render_draw_rect_rounded(x + inset, by + inset,
                                     fw, bh - inset * 2.0f,
                                     bh * 0.10f,
                                     XMB_ON_SURF_R, XMB_ON_SURF_G,
                                     XMB_ON_SURF_B, 0.88f);
    }
}

float
shell_hud_draw_brand(struct playos_shell *s, float bx, float y, float u)
{
    float pad_x = 16.0f * u;
    float icon_sz = 22.0f * u;
    float pill_h = 38.0f * u;
    float bscale = xmb_font_scale(14.0f, u);
    float bpx = (float)render_font_size(bscale);
    float tracking = 1.4f * u;
    float tw = login_tracked_width("PLAYOS", bscale, tracking);
    float bw = pad_x * 2.0f + icon_sz + 8.0f * u + tw;

    (void)s;
    render_draw_rect_rounded(bx, y, bw, pill_h, pill_h * 0.5f,
                             XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                             XMB_GLASS_PILL_B, 0.60f);
    render_draw_rect_rounded_lines(bx, y, bw, pill_h, pill_h * 0.5f,
                                   1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.60f);
    shell_icons_draw_icon(NULL, SHELL_ICON_GAMES,
                          bx + pad_x,
                          y + (pill_h - icon_sz) * 0.5f, icon_sz,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                          0.96f);
    login_draw_tracked("PLAYOS",
                       bx + pad_x + icon_sz + 8.0f * u,
                       y + (pill_h - bpx) * 0.5f,
                       bscale, tracking,
                       XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 0.96f);
    return bw;
}

float
shell_hud_draw_telemetry(struct playos_shell *s, float right_x, float y,
                         float u)
{
    struct login_item {
        int kind;            /* 0 text, 1 dot, 2 wifi, 3 battery+text */
        const char *text;
        int primary;
        float width;
    };
    enum { LI_TEXT, LI_DOT, LI_WIFI, LI_BATT };
    float icon_sz = 22.0f * u;
    float tscale = xmb_font_scale(16.0f, u);
    float font_px = (float)render_font_size(tscale);
    float gap = 16.0f * u;
    float pad_x = 16.0f * u;
    float pill_h = 38.0f * u;
    char time_raw[16] = {0};
    char date_text[64] = {0};
    char time_text[24];
    char batt_text[24];
    char ref_text[24];
    struct login_item items[8];
    int n = 0;
    float content_w = 0.0f;
    float pill_w;
    float x;

    if (!s)
        return 0.0f;
    if (!shell_clock_text(time_raw, sizeof(time_raw),
                          date_text, sizeof(date_text)))
        snprintf(time_raw, sizeof(time_raw), "--:--");
    login_time_12h(time_raw, time_text, sizeof(time_text));

    int pct = -1;
    if (s->power_info_valid)
        pct = s->power_info.battery_percent;
    if (pct >= 0)
        snprintf(batt_text, sizeof(batt_text), "%d%%", pct);
    else
        snprintf(batt_text, sizeof(batt_text), "--");

    items[n].kind = LI_TEXT;
    items[n].text = time_text;
    items[n].primary = 0;
    items[n].width = render_text_width_face(RENDER_FONT_MONO, time_text,
                                            tscale);
    n++;
    items[n].kind = LI_DOT;
    items[n].text = NULL;
    items[n].primary = 0;
    items[n].width = 4.0f * u;
    n++;
    items[n].kind = LI_WIFI;
    items[n].text = NULL;
    items[n].primary = 0;
    items[n].width = icon_sz;
    n++;
    items[n].kind = LI_BATT;
    items[n].text = batt_text;
    items[n].primary = 0;
    items[n].width = render_text_width_face(RENDER_FONT_MONO, batt_text,
                                            tscale)
                    + 4.0f * u + login_battery_width(icon_sz);
    n++;
    items[n].kind = LI_DOT;
    items[n].text = NULL;
    items[n].primary = 0;
    items[n].width = 4.0f * u;
    n++;
    if (s->power_info_valid) {
        const char *prof = hud_perf_name(s->power_info.active_profile);
        if (prof && prof[0]) {
            items[n].kind = LI_TEXT;
            items[n].text = prof;
            items[n].primary = 0;
            items[n].width = render_text_width_face(RENDER_FONT_MONO, prof,
                                                    tscale);
            n++;
        }
    }
    if (s->display_info_valid && s->display_refresh_hz > 0.5f) {
        int hz = (int)(s->display_refresh_hz + 0.5f);
        if (hz >= 1 && hz <= 480) {
            snprintf(ref_text, sizeof(ref_text), "%dHz", hz);
            items[n].kind = LI_TEXT;
            items[n].text = ref_text;
            items[n].primary = 1;
            items[n].width = render_text_width_face(RENDER_FONT_MONO,
                                                    ref_text, tscale);
            n++;
        }
    }
    for (int i = 0; i < n; i++) {
        if (i)
            content_w += gap;
        content_w += items[i].width;
    }
    pill_w = content_w + pad_x * 2.0f;
    x = right_x - pill_w;
    render_draw_rect_rounded(x, y, pill_w, pill_h, pill_h * 0.5f,
                             XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                             XMB_GLASS_PILL_B, 0.70f);
    render_draw_rect_rounded_lines(x, y, pill_w, pill_h, pill_h * 0.5f,
                                   1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.80f);

    {
        float content_y = y + (pill_h - font_px) * 0.5f;
        float sx = x + pad_x;
        const char *ns = net_state(s);
        int net_connected = ns && strcmp(ns, "connected") == 0;

        for (int i = 0; i < n; i++) {
            if (i > 0)
                sx += gap;
            if (items[i].kind == LI_DOT) {
                render_draw_circle(sx + 2.0f * u, y + pill_h * 0.5f,
                                   2.0f * u,
                                   XMB_OUTLINE_R, XMB_OUTLINE_G,
                                   XMB_OUTLINE_B, 1.0f);
            } else if (items[i].kind == LI_WIFI) {
                shell_icons_draw_icon(NULL, SHELL_ICON_NETWORK, sx,
                                      y + (pill_h - icon_sz) * 0.5f,
                                      icon_sz,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B,
                                      net_connected ? 0.96f : 0.45f);
            } else if (items[i].kind == LI_BATT) {
                float tw = render_text_width_face(RENDER_FONT_MONO,
                                                  items[i].text, tscale);
                render_draw_text_face(RENDER_FONT_MONO, items[i].text, sx,
                                      content_y, tscale,
                                      XMB_ON_SURF_R, XMB_ON_SURF_G,
                                      XMB_ON_SURF_B, 0.96f);
                login_battery_icon(sx + tw + 4.0f * u,
                                   y + (pill_h - icon_sz) * 0.5f,
                                   icon_sz, pct);
            } else {
                float r = items[i].primary ? XMB_PRIMARY_R : XMB_ON_SURF_R;
                float g_c = items[i].primary ? XMB_PRIMARY_G : XMB_ON_SURF_G;
                float b_c = items[i].primary ? XMB_PRIMARY_B : XMB_ON_SURF_B;
                render_draw_text_face(RENDER_FONT_MONO, items[i].text, sx,
                                      content_y, tscale, r, g_c, b_c, 0.96f);
            }
            sx += items[i].width;
        }
    }
    return x;
}

void
shell_hud_draw_login(struct playos_shell *s)
{
    float fw, fh, u;
    if (!s)
        return;
    fw = (float)s->output_width;
    fh = (float)s->output_height;
    if (fw <= 0.0f || fh <= 0.0f)
        return;
    u = fh / 720.0f;
    (void)shell_hud_draw_brand(s, 48.0f * u, 32.0f * u, u);
    (void)shell_hud_draw_telemetry(s, fw - 48.0f * u, 32.0f * u, u);
}

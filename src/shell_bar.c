/**
 * shell_bar.c — unified Shell status Bar (Time, Wi-Fi, Battery, Profile, Hz)
 *
 * One renderer and one visibility model for every screen: Login, XMB top bar
 * and classic screens all call shell_bar_draw_status(). Off hides the whole
 * status cluster; per-item flags select which items appear.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_bar.h"
#include "hud_model.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "shell_tokens.h"
#include "shell_strings.h"

#include <stdio.h>
#include <string.h>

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
    return icon_size * 1.00f;
}

static void
login_battery_icon(float x, float y, float icon_size, int pct)
{
    float bw = icon_size * 0.88f;
    float bh = icon_size * 0.56f;
    float by = y + (icon_size - bh) * 0.5f;

    render_draw_rect_rounded_lines(x, by, bw, bh, bh * 0.20f,
                                   icon_size * 0.09f,
                                   XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                                   0.92f);
    render_draw_rect(x + bw, by + bh * 0.22f, icon_size * 0.10f,
                     bh * 0.56f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                     0.92f);
    if (pct > 0) {
        float p = pct > 100 ? 100.0f : (float)pct;
        float inset = icon_size * 0.08f;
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
shell_bar_draw_status(struct playos_shell *s, float right_x, float y, float u)
{
    struct login_item {
        int kind;            /* 0 text, 1 dot, 2 wifi, 3 battery+text */
        const char *text;
        int primary;
        float width;
    };
    enum { LI_TEXT, LI_DOT, LI_WIFI, LI_BATT };
    float icon_sz = 28.0f * u;
    float tscale = xmb_font_scale(18.0f, u);
    float font_px = (float)render_font_size(tscale);
    float gap = 14.0f * u;
    float pad_x = 18.0f * u;
    float pill_h = 42.0f * u;
    char time_raw[16] = {0};
    char date_text[64] = {0};
    char time_text[24];
    char batt_text[24];
    char ref_text[24];
    struct login_item items[8];
    int n = 0;

    if (!s || s->status_bar_mode == SHELL_STATUS_BAR_OFF)
        return right_x;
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
        snprintf(batt_text, sizeof(batt_text), "%s",
                 shell_str(SHELL_STR_DASH));

    {
        int have_time = s->status_time && s->status_bar_mode != SHELL_STATUS_BAR_OFF;
        int have_wifi = s->status_wifi && s->status_bar_mode != SHELL_STATUS_BAR_OFF;
        int have_batt = s->status_battery && s->status_bar_mode != SHELL_STATUS_BAR_OFF;
        int have_prof = 0;
        int have_hz = 0;
        bool group_a, group_b;
        const char *prof = NULL;

        if (s->status_profile && s->status_bar_mode != SHELL_STATUS_BAR_OFF &&
            s->power_info_valid) {
            prof = hud_perf_name(s->power_info.active_profile);
            if (prof && prof[0])
                have_prof = 1;
        }
        if (s->status_hz && s->status_bar_mode != SHELL_STATUS_BAR_OFF &&
            s->display_info_valid && s->display_refresh_hz > 0.5f) {
            int hz = (int)(s->display_refresh_hz + 0.5f);
            if (hz >= 1 && hz <= 480) {
                snprintf(ref_text, sizeof(ref_text), "%dHz", hz);
                have_hz = 1;
            }
        }
        group_a = have_time || have_wifi || have_batt;
        group_b = have_prof || have_hz;
        if (!group_a && !group_b)
            return right_x;

        if (have_time) {
            items[n++] = (struct login_item){ LI_TEXT, time_text, 0,
                render_text_width_face(RENDER_FONT_MONO, time_text, tscale) };
        }
        if (have_time && have_wifi) {
            items[n++] = (struct login_item){ LI_DOT, NULL, 0, 5.0f * u };
        }
        if (have_wifi) {
            items[n++] = (struct login_item){ LI_WIFI, NULL, 0, icon_sz };
        }
        if (have_batt) {
            items[n++] = (struct login_item){ LI_BATT, batt_text, 0,
                render_text_width_face(RENDER_FONT_MONO, batt_text, tscale)
                    + 6.0f * u + login_battery_width(icon_sz) };
        }
        if (group_a && group_b) {
            items[n++] = (struct login_item){ LI_DOT, NULL, 0, 5.0f * u };
        }
        if (have_prof) {
            items[n++] = (struct login_item){ LI_TEXT, prof, 0,
                render_text_width_face(RENDER_FONT_MONO, prof, tscale) };
        }
        if (have_hz) {
            items[n++] = (struct login_item){ LI_TEXT, ref_text, 1,
                render_text_width_face(RENDER_FONT_MONO, ref_text, tscale) };
        }
    }
    for (int i = 0; i < n; i++) {
        if (i)
            content_w += gap;
        content_w += items[i].width;
    }
    pill_w = content_w + pad_x * 2.0f;
    x = right_x - pill_w;
    {
        float content_y = y + (pill_h - font_px) * 0.5f;
        float sx = x + pad_x;
        const char *ns = net_state(s);
        int net_connected = ns && strcmp(ns, "connected") == 0;

        for (int i = 0; i < n; i++) {
            if (i > 0)
                sx += gap;
            if (items[i].kind == LI_DOT) {
                render_draw_circle(sx + 2.5f * u, y + pill_h * 0.5f,
                                   2.5f * u,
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
                login_battery_icon(sx + tw + 6.0f * u,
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


/**
 * screen_home.c — OpenXMB Home (PS5) scene (Sprint 60 follow-up)
 *
 * Horizontal game cover-tile launcher with hero details and quick-launch
 * subcards over the PS5 wave/particle background. Real library data only;
 * classic Media Bar is kept behind the Network pill for System/Power access.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "login_design.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "hud_model.h"
#include "ui_tokens.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#define HOME_TILE_UNSEL   160.0f
#define HOME_TILE_SEL     192.0f
#define HOME_TILE_GAP     24.0f
#define HOME_SUBCARD_MAXW 768.0f
#define HOME_SUBCARD_GAP  16.0f

static struct {
    int    list[64];
    int    count;
    int    tile;          /* index in list */
    float  tile_pos;      /* eased continuous tile index */
    float  scroll;        /* eased row scroll */
    float  scroll_target;
    int    focus;         /* 0 = tiles, 1 = subcards, 2 = top nav */
    int    sub;           /* 0 Launch, 1 Favorite, 2 Performance */
    int    nav;           /* 0 Games, 1 Media, 2 Network, 3 Settings */
    int    legacy;        /* 1 = classic Media Bar view (Network/System) */
    long   play_seconds;
    long   last_epoch;
    int    meta_game;
    Texture2D glow_tex;
    bool   glow_done;
    bool   initialized;
} g;

static float
home_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void
home_glow_ensure(void)
{
    if (g.glow_done)
        return;
    g.glow_done = true;
    {
        Image img = GenImageGradientRadial(256, 256, 0.0f, WHITE, BLANK);
        g.glow_tex = LoadTextureFromImage(img);
        UnloadImage(img);
    }
}

static void
home_draw_glow_ellipse(float cx, float cy, float rx, float ry,
                       float r, float g_out, float b, float a)
{
    if (g.glow_tex.id == 0 || rx <= 0.0f || ry <= 0.0f)
        return;
    DrawTexturePro(g.glow_tex,
                   (Rectangle){ 0.0f, 0.0f, (float)g.glow_tex.width,
                                (float)g.glow_tex.height },
                   (Rectangle){ cx - rx, cy - ry, rx * 2.0f, ry * 2.0f },
                   (Vector2){ 0.0f, 0.0f }, 0.0f,
                   (Color){ (unsigned char)(r * 255.0f),
                            (unsigned char)(g_out * 255.0f),
                            (unsigned char)(b * 255.0f),
                            (unsigned char)(home_clampf(a, 0.0f, 1.0f)
                                            * 255.0f) });
}

static void
home_draw_glow(float cx, float cy, float radius, float r, float g_out,
               float b, float a)
{
    home_draw_glow_ellipse(cx, cy, radius, radius, r, g_out, b, a);
}

/* ── Data helpers ─────────────────────────────────────────────────────── */

static void
home_rebuild_list(struct playos_shell *s, int keep_id)
{
    char want[128] = {0};

    if (keep_id && g.tile >= 0 && g.tile < g.count) {
        int gi = g.list[g.tile];
        if (gi >= 0 && gi < s->game_count)
            snprintf(want, sizeof(want), "%s", s->game_ids[gi]);
    }
    g.count = 0;
    for (int i = 0; i < s->library.count && g.count < 64; i++) {
        if (s->library.rows[i].group != LIB_GROUP_ALL)
            continue;
        if (s->library.rows[i].game < 0)
            continue;
        g.list[g.count++] = s->library.rows[i].game;
    }
    if (g.count == 0 && s->game_count > 0 && !s->library.filter[0]) {
        for (int i = 0; i < s->game_count && i < 64; i++)
            g.list[g.count++] = i;
    }
    if (g.count == 0) {
        g.tile = 0;
        g.tile_pos = 0.0f;
        return;
    }
    if (want[0]) {
        for (int i = 0; i < g.count; i++) {
            if (s->game_ids[g.list[i]][0] &&
                strcmp(s->game_ids[g.list[i]], want) == 0) {
                g.tile = i;
                return;
            }
        }
    }
    if (g.tile < 0)
        g.tile = 0;
    if (g.tile >= g.count)
        g.tile = g.count - 1;
}

static int
home_selected_game(struct playos_shell *s)
{
    if (g.count <= 0 || g.tile < 0 || g.tile >= g.count)
        return -1;
    (void)s;
    return g.list[g.tile];
}

static void
home_duration_text(long secs, char *out, size_t outsz)
{
    if (secs < 60)
        snprintf(out, outsz, "%ld sec", secs);
    else if (secs < 3600)
        snprintf(out, outsz, "%ld min", secs / 60);
    else
        snprintf(out, outsz, "%ldh %ldm", secs / 3600,
                 (secs % 3600) / 60);
}

static void
home_last_played_text(long epoch, char *out, size_t outsz)
{
    time_t when = (time_t)epoch;
    time_t now = time(NULL);
    struct tm wt, nt;
    char clock[32];

    if (epoch <= 0) {
        out[0] = '\0';
        return;
    }
    if (!localtime_r(&when, &wt) || !localtime_r(&now, &nt)) {
        snprintf(out, outsz, "recently");
        return;
    }
    strftime(clock, sizeof(clock), "%I:%M %p", &wt);
    if (clock[0] == '0' && clock[1] != '\0')
        memmove(clock, clock + 1, strlen(clock));
    if (wt.tm_year == nt.tm_year && wt.tm_yday == nt.tm_yday)
        snprintf(out, outsz, "Today, %s", clock);
    else if (wt.tm_year == nt.tm_year && wt.tm_yday + 1 == nt.tm_yday)
        snprintf(out, outsz, "Yesterday, %s", clock);
    else {
        char date[32];
        strftime(date, sizeof(date), "%b %d", &wt);
        snprintf(out, outsz, "%s, %s", date, clock);
    }
}

static void
home_upper(char *text)
{
    for (char *p = text; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'a' && c <= 'z')
            *p = (char)(c - 'a' + 'A');
    }
}

static void
home_update_meta(struct playos_shell *s, int gi)
{
    if (gi == g.meta_game)
        return;
    g.meta_game = gi;
    g.play_seconds = 0;
    g.last_epoch = 0;
    if (gi >= 0 && gi < s->game_count)
        shell_playtime_get(s->game_ids[gi], &g.play_seconds,
                           &g.last_epoch);
}

static void
home_build_meta(struct playos_shell *s, int gi, char *out, size_t outsz)
{
    char dur[32];
    char lastbuf[64];
    const char *ver = (gi >= 0) ? s->game_versions[gi] : "";

    home_update_meta(s, gi);
    if (g.last_epoch > 0) {
        home_duration_text(g.play_seconds, dur, sizeof(dur));
        home_last_played_text(g.last_epoch, lastbuf, sizeof(lastbuf));
        snprintf(out, outsz, "PlayOS • v%s • %s played • Last played %s",
                 ver, dur, lastbuf);
    } else {
        snprintf(out, outsz, "PlayOS • v%s • Not played yet", ver);
    }
    home_upper(out);
}

static void
home_launch_selected(struct playos_shell *s)
{
    int gi = home_selected_game(s);
    const char *game_id;

    if (gi < 0)
        return;
    game_id = s->game_ids[gi];
#ifdef PLAYOS_TRUSTED_IPC
    PLAYOS_LOG_I("shell", "home: launching '%s' via IPC", game_id);
    if (playos_trusted_launch_game(-1, game_id) == 0) {
        snprintf(s->session_game_id, sizeof(s->session_game_id), "%s",
                 game_id);
        s->game_running = true;
    } else {
        PLAYOS_LOG_E("shell", "home: launch failed for '%s'", game_id);
        shell_toast_push(s, "Could not launch game", 3.0);
    }
#else
    PLAYOS_LOG_W("shell", "home: launch requested for '%s' (IPC unavailable)",
                 game_id);
#endif
}

static void
home_activate_sub(struct playos_shell *s)
{
    int gi = home_selected_game(s);

    if (gi < 0)
        return;
    if (g.sub == 0) {
        home_launch_selected(s);
    } else if (g.sub == 1) {
        library_favorite_toggle(s, gi);
    } else {
        s->settings_pending_tab = SHELL_TAB_POWER;
        shell_switch_screen(s, SCREEN_SETTINGS);
    }
}

/* ── Layout helper ────────────────────────────────────────────────────── */

static float
home_tile_base(int i, float tile_pos, float u)
{
    float f = home_clampf(1.0f - fabsf((float)i - tile_pos), 0.0f, 1.0f);
    return (HOME_TILE_UNSEL + (HOME_TILE_SEL - HOME_TILE_UNSEL) * f) * u;
}

static void
home_update_scroll(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u = h / 720.0f;
    float safe_x = LD_SAFE_X * u;
    float gap = HOME_TILE_GAP * u;
    float x = 0.0f;
    float sel_left = 0.0f, sel_right = 0.0f;
    float target;

    for (int i = 0; i < g.count; i++) {
        float tw = home_tile_base(i, g.tile_pos, u);
        if (i == g.tile) {
            sel_left = x;
            sel_right = x + tw;
        }
        x += tw + gap;
    }
    if (g.count <= 0) {
        g.scroll_target = 0.0f;
        return;
    }
    {
        float dmin = sel_right - (w - safe_x);
        float dmax = sel_left - safe_x;
        target = 0.0f;
        if (dmin > 0.0f)
            target = dmin;
        if (target > dmax)
            target = dmax;
        if (target < 0.0f)
            target = 0.0f;
    }
    g.scroll_target = target;
    if (s->reduce_motion) {
        g.scroll = target;
        g.tile_pos = (float)g.tile;
    }
}

/* ── Background ───────────────────────────────────────────────────────── */

static void
home_draw_waves(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float design_w = w / u;
    float base = h * 0.54f;
    float time = (float)s->bg_anim_time * 0.48f;

    for (int i = 0; i < 12; i++) {
        float amp = (62.0f + (float)i * 4.0f) * u;
        float phase = time + (float)i * 0.20f;
        float offset = base + ((float)i - 6.0f) * 12.0f * u;
        float alpha = 0.08f + (float)(i % 3) * 0.045f;
        float lw = (i == 5 ? 2.2f : 1.3f) * u;
        float px = 0.0f, py = 0.0f;
        const int segs = 140;

        for (int k = 0; k <= segs; k++) {
            float xd = design_w * (float)k / (float)segs;
            float y = offset
                    + sinf(xd * 0.0031f + phase) * amp
                    + cosf(xd * 0.0031f * 0.5f - phase * 0.7f)
                      * amp * 0.45f;
            float xs = xd * u;
            if (k > 0)
                render_draw_line(px, py, xs, y, lw,
                                 LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                                 LD_GLOW_CYAN_B, alpha);
            px = xs;
            py = y;
        }
    }
    {
        float at = (float)s->bg_anim_time;
        for (int i = 0; i < 28; i++) {
            float pr = ((float)(i % 3)) * 0.7f + 0.8f;
            float pa = 0.12f + (float)(i % 4) * 0.06f;
            float vx = 0.15f + (float)(i % 3) * 0.08f;
            float pxx = fmodf((float)((i * 97) % 1280) + at * 60.0f * vx,
                              1280.0f);
            float pyy = (float)((i * 53) % 720);
            render_draw_circle(pxx * u, pyy * u, pr * u,
                               LD_PRIMARY_R, LD_PRIMARY_G, LD_PRIMARY_B,
                               pa);
        }
    }
}

static void
home_draw_background(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    render_draw_rect_gradient_v(0.0f, 0.0f, w, h * 0.5f,
                                LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B,
                                1.0f,
                                LD_BG_MID_R, LD_BG_MID_G, LD_BG_MID_B, 1.0f);
    render_draw_rect_gradient_v(0.0f, h * 0.5f, w, h * 0.5f,
                                LD_BG_MID_R, LD_BG_MID_G, LD_BG_MID_B, 1.0f,
                                LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B,
                                1.0f);
    home_draw_waves(s, u);
    home_glow_ensure();
    home_draw_glow_ellipse(w * 0.5f, h * 0.5f, 410.0f * u, 220.0f * u,
                           LD_GLOW_CYAN_R, LD_GLOW_CYAN_G, LD_GLOW_CYAN_B,
                           0.18f);
    home_draw_glow_ellipse(w * 0.5f, h * 0.5f, 300.0f * u, 170.0f * u,
                           LD_GLOW_CYAN_R, LD_GLOW_CYAN_G, LD_GLOW_CYAN_B,
                           0.10f);
}

/* ── Drawing helpers ──────────────────────────────────────────────────── */

static void
home_draw_chevron(float x, float y, float size, float thick,
                  float r, float g_out, float b, float a)
{
    render_draw_line(x, y, x + size * 0.55f, y + size * 0.5f, thick,
                     r, g_out, b, a);
    render_draw_line(x + size * 0.55f, y + size * 0.5f, x,
                     y + size, thick, r, g_out, b, a);
}

static void
home_draw_play_circle(struct playos_shell *s, float cx, float cy, float size,
                      float r, float g_out, float b, float a)
{
    float rr = size * 0.46f;
    float t = size * 0.075f;
    float isz = size * 0.56f;

    DrawRing((Vector2){ cx, cy }, rr - t * 0.5f, rr + t * 0.5f,
             0.0f, 360.0f, 32,
             (Color){ (unsigned char)(home_clampf(r, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(g_out, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(b, 0, 1) * 255.0f),
                      (unsigned char)(home_clampf(a, 0, 1) * 255.0f) });
    shell_icons_draw_icon(s, SHELL_ICON_LAUNCH,
                          cx - isz * 0.5f + size * 0.02f,
                          cy - isz * 0.5f, isz, r, g_out, b, a);
}

static void
home_draw_tile(struct playos_shell *s, int gi, int idx, float cx, float cy,
               float u, float focus, int first_tile_alpha)
{
    float f = home_clampf(focus, 0.0f, 1.0f);
    float base_sz = (HOME_TILE_UNSEL + (HOME_TILE_SEL - HOME_TILE_UNSEL)
                     * f) * u;
    float cs = 1.0f + 0.05f * f;
    float su = u * cs;
    float sz = base_sz * cs;
    float left = cx - sz * 0.5f;
    float top = cy - sz * 0.5f;
    float radius = LD_CARD_RADIUS * su;
    float op_base = 0.80f;
    float card_a = (op_base + (1.0f - op_base) * f);
    float fill_r = ui_lerpf(LD_SURF_CONT_R, LD_SURF_HIGH_R, f);
    float fill_g = ui_lerpf(LD_SURF_CONT_G, LD_SURF_HIGH_G, f);
    float fill_b = ui_lerpf(LD_SURF_CONT_B, LD_SURF_HIGH_B, f);
    float br = ui_lerpf(LD_OUTLINE_VAR_R, LD_FOCUS_R, f);
    float bg_c = ui_lerpf(LD_OUTLINE_VAR_G, LD_FOCUS_G, f);
    float bb = ui_lerpf(LD_OUTLINE_VAR_B, LD_FOCUS_B, f);
    float bt = (1.0f + f) * su;

    (void)first_tile_alpha;
    if (f > 0.01f) {
        home_glow_ensure();
        home_draw_glow(cx, cy, sz * 0.78f,
                       LD_GLOW_CYAN_R, LD_GLOW_CYAN_G, LD_GLOW_CYAN_B,
                       0.45f * f);
        for (int k = 1; k <= 6; k++) {
            float grow = 3.5f * su * f * (float)k;
            render_draw_rect_rounded(left - grow, top - grow,
                                     sz + 2.0f * grow, sz + 2.0f * grow,
                                     radius + grow,
                                     LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                                     LD_GLOW_CYAN_B, 0.022f * f);
        }
    }
    render_draw_rect_rounded(left, top, sz, sz, radius,
                             fill_r, fill_g, fill_b, 0.95f * card_a);
    {
        float pad = 12.0f * su;
        float isz = sz - pad * 2.0f;
        if (!screen_library_draw_icon(s, gi, left + pad, top + pad, isz,
                                      card_a)) {
            char initial[2] = {0};
            float iscale = ld_font_scale(64.0f, su);
            float ipx = (float)render_font_size(iscale);
            float iw;
            initial[0] = (s->game_names[gi][0]) ? s->game_names[gi][0] : '?';
            iw = render_text_width_face(RENDER_FONT_DISPLAY, initial,
                                        iscale);
            render_draw_text_face(RENDER_FONT_DISPLAY, initial,
                                  cx - iw * 0.5f, cy - ipx * 0.5f,
                                  iscale, LD_ON_SURF_R, LD_ON_SURF_G,
                                  LD_ON_SURF_B, card_a);
        }
    }
    render_draw_rect_rounded_lines(left, top, sz, sz, radius, bt,
                                   br, bg_c, bb,
                                   ui_lerpf(0.80f * card_a, 1.0f, f));
}

static void
home_draw_topbar(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float safe_x = LD_SAFE_X * u;
    float safe_y = LD_SAFE_Y * u;
    float pill_h = 38.0f * u;
    float brand_w = shell_hud_draw_brand(s, safe_x, safe_y, u);
    float x = safe_x + brand_w + 24.0f * u;
    static const char *const nav[3] = { "Games", "Media", "Network" };
    float nav_scale = ld_font_scale(17.0f, u);
    float nav_px = (float)render_font_size(nav_scale);
    float tele_x = shell_hud_draw_telemetry(s, w - safe_x, safe_y, u);
    float settings_sz = 38.0f * u;
    float settings_x = tele_x - 16.0f * u - settings_sz;
    float settings_y = safe_y;
    float user_x;

    for (int i = 0; i < 3; i++) {
        float tw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          nav[i], nav_scale);
        float bw = tw + 32.0f * u;
        float by = safe_y + (pill_h - 34.0f * u) * 0.5f;
        float bh = 34.0f * u;
        int active = (i == 0);
        int selected = (g.focus == 2 && g.nav == i);

        if (active) {
            render_draw_rect_rounded(x, by, bw, bh, bh * 0.5f,
                                     LD_SURF_HIGH_R, LD_SURF_HIGH_G,
                                     LD_SURF_HIGH_B, 0.85f);
            render_draw_rect_rounded_lines(x, by, bw, bh, bh * 0.5f,
                                           1.0f * u, LD_FOCUS_R,
                                           LD_FOCUS_G, LD_FOCUS_B, 0.60f);
        }
        if (selected) {
            render_draw_rect_rounded_lines(x - 2.0f * u, by - 2.0f * u,
                                           bw + 4.0f * u, bh + 4.0f * u,
                                           bh * 0.5f + 2.0f * u,
                                           1.5f * u, LD_FOCUS_R,
                                           LD_FOCUS_G, LD_FOCUS_B, 0.90f);
        }
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, nav[i],
                              x + 16.0f * u,
                              by + (bh - nav_px) * 0.5f,
                              nav_scale,
                              active ? LD_ON_SURF_R : LD_ON_SURF_VAR_R,
                              active ? LD_ON_SURF_G : LD_ON_SURF_VAR_G,
                              active ? LD_ON_SURF_B : LD_ON_SURF_VAR_B,
                              active ? 1.0f : 0.95f);
        x += bw + 16.0f * u;
    }

    /* Settings circle button. */
    {
        float r = settings_sz * 0.5f;
        int selected = (g.focus == 2 && g.nav == 3);
        float isz = 22.0f * u;
        render_draw_rect_rounded(settings_x, settings_y, settings_sz,
                                 settings_sz, r,
                                 LD_GLASS_PILL_R, LD_GLASS_PILL_G,
                                 LD_GLASS_PILL_B, 0.70f);
        render_draw_rect_rounded_lines(settings_x, settings_y, settings_sz,
                                       settings_sz, r,
                                       selected ? 1.5f * u : 1.0f * u,
                                       selected ? LD_FOCUS_R : LD_OUTLINE_VAR_R,
                                       selected ? LD_FOCUS_G : LD_OUTLINE_VAR_G,
                                       selected ? LD_FOCUS_B : LD_OUTLINE_VAR_B,
                                       selected ? 0.95f : 0.80f);
        shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                              settings_x + (settings_sz - isz) * 0.5f,
                              settings_y + (settings_sz - isz) * 0.5f,
                              isz, LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                              LD_ON_SURF_VAR_B, 0.95f);
    }

    /* Active user mini pill. */
    {
        const char *pname = (s->profile_signed_in && s->profile_name[0])
                          ? s->profile_name : "Guest";
        float uscale = ld_font_scale(15.0f, u);
        float upx = (float)render_font_size(uscale);
        float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, pname,
                                          uscale);
        float avatar = 28.0f * u;
        float uw = 16.0f * u * 2.0f + avatar + 8.0f * u + tw;
        float ux, uy = safe_y;
        float isz = 18.0f * u;

        user_x = settings_x - 16.0f * u - uw;
        ux = user_x;
        render_draw_rect_rounded(ux, uy, uw, pill_h, pill_h * 0.5f,
                                 LD_GLASS_PILL_R, LD_GLASS_PILL_G,
                                 LD_GLASS_PILL_B, 0.70f);
        render_draw_rect_rounded_lines(ux, uy, uw, pill_h, pill_h * 0.5f,
                                       1.0f * u,
                                       LD_OUTLINE_VAR_R, LD_OUTLINE_VAR_G,
                                       LD_OUTLINE_VAR_B, 0.80f);
        DrawCircleSector((Vector2){ ux + 16.0f * u + avatar * 0.5f,
                                    uy + pill_h * 0.5f },
                         avatar * 0.5f, 0.0f, 360.0f, 32,
                         (Color){ (unsigned char)(LD_GLOW_CYAN_R * 255.0f),
                                  (unsigned char)(LD_GLOW_CYAN_G * 255.0f),
                                  (unsigned char)(LD_GLOW_CYAN_B * 255.0f),
                                  64 });
        DrawRing((Vector2){ ux + 16.0f * u + avatar * 0.5f,
                            uy + pill_h * 0.5f },
                 avatar * 0.5f - 0.8f * u, avatar * 0.5f + 0.8f * u,
                 0.0f, 360.0f, 32,
                 (Color){ (unsigned char)(LD_FOCUS_R * 255.0f),
                          (unsigned char)(LD_FOCUS_G * 255.0f),
                          (unsigned char)(LD_FOCUS_B * 255.0f), 179 });
        shell_icons_draw_icon(s, SHELL_ICON_GAMES,
                              ux + 16.0f * u + avatar * 0.5f - isz * 0.5f,
                              uy + pill_h * 0.5f - isz * 0.5f,
                              isz, LD_FOCUS_R, LD_FOCUS_G, LD_FOCUS_B,
                              0.98f);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, pname,
                              ux + 16.0f * u + avatar + 8.0f * u,
                              uy + (pill_h - upx) * 0.5f,
                              uscale, LD_ON_SURF_R, LD_ON_SURF_G,
                              LD_ON_SURF_B, 0.98f);
    }
    (void)safe_y;
}

static float
home_footer_label_width(float u, const char *label)
{
    return render_text_width_face(RENDER_FONT_BODY_MEDIUM, label,
                                  ld_font_scale(17.0f, u));
}

static float
home_footer_badge_width(float u, const char *badge, int pill)
{
    float tw = render_text_width_face(RENDER_FONT_MONO, badge,
                                      ld_font_scale(15.0f, u));
    if (pill)
        return tw + 16.0f * u;
    return LD_HINT_CIRCLE * u;
}

static float
home_footer_item_width(float u, const char *badge, const char *label,
                       int pill)
{
    return home_footer_badge_width(u, badge, pill) + 10.0f * u
         + home_footer_label_width(u, label);
}

static void
home_draw_footer_item(float x, float cy, float u,
                      const char *badge, const char *label,
                      int primary, int pill,
                      float label_r, float label_g, float label_b)
{
    float h = LD_HINT_CIRCLE * u;
    float r = h * 0.5f;
    float border = 1.0f * u;
    float lscale = ld_font_scale(15.0f, u);
    float lpx = (float)render_font_size(lscale);
    float lab_scale = ld_font_scale(17.0f, u);
    float lab_px = (float)render_font_size(lab_scale);
    float bw = home_footer_badge_width(u, badge, pill);
    float tw = render_text_width_face(RENDER_FONT_MONO, badge, lscale);
    float bcx = x + bw * 0.5f;

    if (pill) {
        render_draw_rect_rounded_lines(x, cy - h * 0.5f, bw, h,
                                       h * 0.5f, border,
                                       LD_OUTLINE_R, LD_OUTLINE_G,
                                       LD_OUTLINE_B, 1.0f);
    } else {
        if (primary) {
            DrawCircleSector((Vector2){ x + r, cy }, r - border,
                             0.0f, 360.0f, 32,
                             (Color){ (unsigned char)(LD_PRIMARY_R * 255.0f),
                                      (unsigned char)(LD_PRIMARY_G * 255.0f),
                                      (unsigned char)(LD_PRIMARY_B * 255.0f),
                                      51 });
        }
        DrawRing((Vector2){ x + r, cy }, r - border * 1.5f,
                 r - border * 0.5f, 0.0f, 360.0f, 32,
                 (Color){ (unsigned char)((primary ? LD_FOCUS_R
                                                    : LD_OUTLINE_R) * 255.0f),
                          (unsigned char)((primary ? LD_FOCUS_G
                                                    : LD_OUTLINE_G) * 255.0f),
                          (unsigned char)((primary ? LD_FOCUS_B
                                                    : LD_OUTLINE_B) * 255.0f),
                          255 });
    }
    render_draw_text_face(RENDER_FONT_MONO, badge,
                          bcx - tw * 0.5f, cy - lpx * 0.50f, lscale,
                          primary ? LD_FOCUS_R : LD_ON_SURF_R,
                          primary ? LD_FOCUS_G : LD_ON_SURF_G,
                          primary ? LD_FOCUS_B : LD_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          x + bw + 10.0f * u,
                          cy - lab_px * 0.50f, lab_scale,
                          label_r, label_g, label_b, 1.0f);
}

static void
home_draw_footer(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float safe_x = LD_SAFE_X * u;
    float cy = h - LD_SAFE_Y * u - LD_HINT_CIRCLE * 0.5f * u;
    float gap = 28.0f * u;
    float total = home_footer_item_width(u, "A", "Select", 0) + gap
                + home_footer_item_width(u, "B", "Back", 0) + gap
                + home_footer_item_width(u, "Y", "Options", 0) + gap
                + home_footer_item_width(u, "L1/R1", "Switch Game", 1);
    float x = (w - total) * 0.5f;
    const char *model = playos_system_device_model();
    const char *caption = (model && (strstr(model, "ROG") ||
                                     strstr(model, "Ally")))
                        ? "PLAYOS / ROG ALLY" : "PLAYOS";

    if (x < safe_x)
        x = safe_x;
    home_draw_footer_item(safe_x, cy, u, "X", "Search", 0, 0,
                          LD_ON_SURF_R, LD_ON_SURF_G, LD_ON_SURF_B);
    home_draw_footer_item(x, cy, u, "A", "Select", 1, 0,
                          LD_ON_SURF_R, LD_ON_SURF_G, LD_ON_SURF_B);
    x += home_footer_item_width(u, "A", "Select", 0) + gap;
    home_draw_footer_item(x, cy, u, "B", "Back", 0, 0,
                          LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                          LD_ON_SURF_VAR_B);
    x += home_footer_item_width(u, "B", "Back", 0) + gap;
    home_draw_footer_item(x, cy, u, "Y", "Options", 0, 0,
                          LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                          LD_ON_SURF_VAR_B);
    x += home_footer_item_width(u, "Y", "Options", 0) + gap;
    home_draw_footer_item(x, cy, u, "L1/R1", "Switch Game", 0, 1,
                          LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                          LD_ON_SURF_VAR_B);
    {
        float cs = ld_font_scale(13.0f, u);
        float cpx = (float)render_font_size(cs);
        float cw = render_text_width_face(RENDER_FONT_MONO, caption, cs);
        float cx = w - safe_x - cw;
        if (cx > safe_x)
            render_draw_text_face(RENDER_FONT_MONO, caption, cx,
                                  cy - cpx * 0.50f, cs,
                                  LD_OUTLINE_R, LD_OUTLINE_G,
                                  LD_OUTLINE_B, 0.95f);
    }
}

static void
home_draw_subcards(struct playos_shell *s, float u, float x_left,
                   float y_top, float total_w, float h)
{
    int gi = home_selected_game(s);
    float gap = HOME_SUBCARD_GAP * u;
    float cw = (total_w - gap * 2.0f) / 3.0f;
    float pad = 16.0f * u;
    float icon_sz = 30.0f * u;
    float title_scale = ld_font_scale(18.0f, u);
    float sub_scale = ld_font_scale(14.0f, u);
    float title_px = (float)render_font_size(title_scale);
    float sub_px = (float)render_font_size(sub_scale);
    float rad = 16.0f * u;
    char subtitle[96];
    const char *title;
    const char *perf;
    char ref[24] = {0};

    if (gi < 0)
        return;
    perf = s->power_info_valid
         ? hud_perf_name(s->power_info.active_profile) : "Balanced";
    if (s->display_info_valid && s->display_refresh_hz > 0)
        snprintf(ref, sizeof(ref), " • %dHz", s->display_refresh_hz);

    for (int i = 0; i < 3; i++) {
        float cx = x_left + (float)i * (cw + gap);
        int selected = (i == g.sub);
        float op = selected ? 1.0f : 0.92f;
        float fr = selected ? LD_SURF_HIGH_R : LD_SURF_CONT_R;
        float fg = selected ? LD_SURF_HIGH_G : LD_SURF_CONT_G;
        float fb = selected ? LD_SURF_HIGH_B : LD_SURF_CONT_B;
        float fa = selected ? 0.80f : 0.65f;
        float br = selected ? LD_FOCUS_R : LD_OUTLINE_VAR_R;
        float bgc = selected ? LD_FOCUS_G : LD_OUTLINE_VAR_G;
        float bb = selected ? LD_FOCUS_B : LD_OUTLINE_VAR_B;
        float ba = selected ? 0.60f : 0.70f;
        float icr, icg, icb;
        float cr, cg, cb;

        if (selected) {
            for (int k = 1; k <= 4; k++) {
                float grow = 3.0f * u * (float)k;
                render_draw_rect_rounded(cx - grow, y_top - grow,
                                         cw + 2.0f * grow,
                                         h + 2.0f * grow,
                                         rad + grow,
                                         LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                                         LD_GLOW_CYAN_B, 0.022f);
            }
        }
        render_draw_rect_rounded(cx, y_top, cw, h, rad,
                                 fr, fg, fb, fa);
        render_draw_rect_rounded_lines(cx, y_top, cw, h, rad,
                                       1.0f * u, br, bgc, bb, ba);

        if (i == 0) {
            title = "Launch";
            snprintf(subtitle, sizeof(subtitle), "Start game");
        } else if (i == 1) {
            title = "Favorite";
            snprintf(subtitle, sizeof(subtitle), "%s",
                     library_is_favorite(s, gi) ? "In Favorites"
                                                : "Add to Favorites");
        } else {
            title = "Performance";
            snprintf(subtitle, sizeof(subtitle), "%s%s", perf, ref);
        }

        icr = selected ? LD_FOCUS_R : LD_ON_SURF_VAR_R;
        icg = selected ? LD_FOCUS_G : LD_ON_SURF_VAR_G;
        icb = selected ? LD_FOCUS_B : LD_ON_SURF_VAR_B;
        if (i == 0) {
            home_draw_play_circle(s, cx + pad + icon_sz * 0.5f,
                                  y_top + h * 0.5f, icon_sz,
                                  icr, icg, icb, op);
        } else if (i == 1) {
            shell_icons_draw_icon(s, SHELL_ICON_FAVORITE,
                                  cx + pad, y_top + (h - icon_sz) * 0.5f,
                                  icon_sz, icr, icg, icb, op);
        } else {
            shell_icons_draw_icon(s, SHELL_ICON_SETTINGS,
                                  cx + pad, y_top + (h - icon_sz) * 0.5f,
                                  icon_sz, icr, icg, icb, op);
        }
        {
            float tx = cx + pad + icon_sz + 16.0f * u;
            float avail = cx + cw - pad - 22.0f * u - tx;
            float block_h = title_px + 2.0f * u + sub_px;
            float ty = y_top + (h - block_h) * 0.5f;
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          title, tx, ty, title_scale,
                                          avail, LD_ON_SURF_R,
                                          LD_ON_SURF_G, LD_ON_SURF_B, op);
            render_draw_text_face_clipped(RENDER_FONT_BODY, subtitle, tx,
                                          ty + title_px + 2.0f * u,
                                          sub_scale, avail,
                                          LD_ON_SURF_VAR_R,
                                          LD_ON_SURF_VAR_G,
                                          LD_ON_SURF_VAR_B, 0.95f * op);
        }
        cr = selected ? LD_PRIMARY_R : LD_ON_SURF_VAR_R;
        cg = selected ? LD_PRIMARY_G : LD_ON_SURF_VAR_G;
        cb = selected ? LD_PRIMARY_B : LD_ON_SURF_VAR_B;
        home_draw_chevron(cx + cw - pad - 10.0f * u,
                          y_top + h * 0.5f - 7.0f * u, 14.0f * u,
                          2.0f * u, cr, cg, cb, 0.95f * op);
    }
}

/* ── Enter / update / draw ────────────────────────────────────────────── */

void
screen_home_enter(struct playos_shell *s)
{
    screen_library_load(s, false);
    if (!g.initialized) {
        g.tile = 0;
        g.tile_pos = 0.0f;
        g.focus = 0;
        g.sub = 0;
        g.nav = 0;
        g.scroll = 0.0f;
        g.meta_game = -1;
        g.initialized = true;
    }
    g.legacy = 0;
    home_rebuild_list(s, g.meta_game >= 0);
    if (s->selected_game_index >= 0 &&
        s->selected_game_index < s->game_count) {
        for (int i = 0; i < g.count; i++) {
            if (g.list[i] == s->selected_game_index) {
                g.tile = i;
                break;
            }
        }
    }
    if (g.tile >= g.count)
        g.tile = g.count > 0 ? g.count - 1 : 0;
    if (g.tile < 0)
        g.tile = 0;
    g.tile_pos = (float)g.tile;
    g.scroll = 0.0f;
    g.scroll_target = 0.0f;
    home_update_scroll(s);
    g.scroll = g.scroll_target;
    g.meta_game = -1;
    if (home_selected_game(s) >= 0)
        home_update_meta(s, home_selected_game(s));
    PLAYOS_LOG_I("shell", "home: %d games, selected %d",
                 g.count, home_selected_game(s));
}

void
screen_home_enter_legacy(struct playos_shell *s, int category)
{
    screen_library_load(s, false);
    g.legacy = 1;
    media_bar_enter(s, category);
}

bool
screen_home_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return !g.legacy;
}

bool
screen_home_busy(const struct playos_shell *s)
{
    if (g.legacy)
        return false;
    if (s && s->reduce_motion)
        return false;
    if (fabsf(g.tile_pos - (float)g.tile) > 0.002f)
        return true;
    if (fabsf(g.scroll - g.scroll_target) > 0.5f)
        return true;
    return false;
}

void
screen_home_update(struct playos_shell *s)
{
    float dt;
    int gi;

    if (s->is_suspended)
        return;

    if (g.legacy) {
        media_bar_update(s);
        if (s->media_bar.category == MEDIA_BAR_GAMES)
            g.legacy = 0;
        return;
    }

    if (s->library_search_inflight) {
        char before[LIBRARY_MAX_FILTER + 1];
        snprintf(before, sizeof(before), "%s", s->library.filter);
        library_search_poll(s);
        if (strcmp(before, s->library.filter) != 0) {
            home_rebuild_list(s, 1);
            if (home_selected_game(s) >= 0)
                s->selected_game_index = home_selected_game(s);
        }
        return;
    }

    dt = (float)s->frame_time;
    if (!(dt > 0.0f) || dt > 0.1f)
        dt = 1.0f / 60.0f;
    if (s->reduce_motion) {
        g.tile_pos = (float)g.tile;
    } else {
        g.tile_pos += ((float)g.tile - g.tile_pos)
                    * (1.0f - expf(-dt / 0.09f));
    }
    if (g.count > 0) {
        if (g.tile < 0)
            g.tile = g.count - 1;
        if (g.tile >= g.count)
            g.tile = 0;
    }
    home_update_scroll(s);
    if (!s->reduce_motion)
        g.scroll += (g.scroll_target - g.scroll)
                  * (1.0f - expf(-dt / 0.09f));
    else
        g.scroll = g.scroll_target;

    gi = home_selected_game(s);
    if (gi >= 0)
        home_update_meta(s, gi);

    if (g.count <= 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
            library_search_clear(s);
        return;
    }

    if (g.focus == 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            g.tile = (g.tile + g.count - 1) % g.count;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            g.tile = (g.tile + 1) % g.count;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            g.focus = 1;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            g.focus = 2;
            g.nav = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            s->selected_game_index = home_selected_game(s);
            shell_switch_screen(s, SCREEN_GAME_DETAIL);
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            library_search_start(s);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            s->settings_pending_tab = -1;
            shell_switch_screen(s, SCREEN_SETTINGS);
            return;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            if (s->library.filter[0]) {
                library_search_clear(s);
                home_rebuild_list(s, 1);
            } else {
                s->users_from_switch = 1;
                shell_switch_screen(s, SCREEN_USERS);
            }
            return;
        }
    } else if (g.focus == 1) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            g.sub = (g.sub + 2) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            g.sub = (g.sub + 1) % 3;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            home_activate_sub(s);
            return;
        }
    } else if (g.focus == 2) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
            g.nav = (g.nav + 3) % 4;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
            g.nav = (g.nav + 1) % 4;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.focus = 0;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (g.nav == 0) {
                g.focus = 0;
            } else if (g.nav == 1) {
                shell_switch_screen(s, SCREEN_GALLERY);
                return;
            } else if (g.nav == 2) {
                g.legacy = 1;
                media_bar_enter(s, MEDIA_BAR_NETWORK);
                return;
            } else {
                s->settings_pending_tab = -1;
                shell_switch_screen(s, SCREEN_SETTINGS);
                return;
            }
        }
    }
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SELECT)) {
        library_search_start(s);
    }
}

void
screen_home_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u;
    int gi;

    if (g.legacy) {
        media_bar_draw(s);
        return;
    }
    if (w <= 0 || h <= 0)
        return;

    u = h / 720.0f;
    render_begin_frame(LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B, 1.0f);
    home_draw_background(s, u);

    home_draw_topbar(s, u);

    {
        float safe_x = LD_SAFE_X * u;
        float safe_y = LD_SAFE_Y * u;
        float header_h = 38.0f * u;
        float footer_h = LD_HINT_CIRCLE * u;
        float header_bottom = safe_y + header_h;
        float footer_top = h - safe_y - footer_h;
        float main_cy = (header_bottom + footer_top) * 0.5f;
        float meta_scale = ld_font_scale(15.0f, u);
        float title_scale = ld_font_scale(42.0f, u);
        float meta_px = (float)render_font_size(meta_scale);
        float title_px = (float)render_font_size(title_scale);
        float gap_xs = 4.0f * u;
        float gap_main = 32.0f * u;
        float gap_section = 24.0f * u;
        float tile_h = HOME_TILE_SEL * u;
        float sub_h = 66.0f * u;
        float hero_h = meta_px + gap_xs + title_px;
        float stage_h = tile_h + gap_main + hero_h + gap_section + sub_h;
        float stage_top = main_cy - stage_h * 0.5f;
        float tile_cy = stage_top + tile_h * 0.5f;
        float hero_top = stage_top + tile_h + gap_main;
        float sub_top = hero_top + hero_h + gap_section;
        float gap_tiles = HOME_TILE_GAP * u;
        float x_cursor = safe_x - g.scroll;
        char meta[256];

        /* Cover-tile row. */
        for (int i = 0; i < g.count; i++) {
            float base_w = home_tile_base(i, g.tile_pos, u);
            float focus = home_clampf(1.0f - fabsf((float)i - g.tile_pos),
                                      0.0f, 1.0f);
            float cs = 1.0f + 0.05f * focus;
            float draw_w = base_w * cs;
            float cx = x_cursor + base_w * 0.5f;

            if (cx + draw_w * 0.5f >= 0.0f && cx - draw_w * 0.5f <= w)
                home_draw_tile(s, g.list[i], i, cx, tile_cy, u, focus, 1);
            x_cursor += base_w + gap_tiles;
        }

        gi = home_selected_game(s);
        if (gi < 0) {
            const char *msg = s->library.filter[0]
                            ? "No games match your search"
                            : "No games installed";
            float scale = ld_font_scale(28.0f, u);
            float px = (float)render_font_size(scale);
            float tw = render_text_width_face(RENDER_FONT_DISPLAY, msg,
                                              scale);
            render_draw_text_face(RENDER_FONT_DISPLAY, msg,
                                  (w - tw) * 0.5f,
                                  tile_cy - px * 0.5f, scale,
                                  LD_ON_SURF_R, LD_ON_SURF_G,
                                  LD_ON_SURF_B, 0.90f);
        } else {
            float dot_r = 4.0f * u;
            float dot_cx = safe_x + dot_r;
            float dot_cy = hero_top + meta_px * 0.5f;
            float meta_x = safe_x + 16.0f * u;

            home_build_meta(s, gi, meta, sizeof(meta));
            home_glow_ensure();
            home_draw_glow(dot_cx, dot_cy, 12.0f * u,
                           LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                           LD_GLOW_CYAN_B, 0.55f);
            render_draw_circle(dot_cx, dot_cy, dot_r,
                               LD_FOCUS_R, LD_FOCUS_G, LD_FOCUS_B, 1.0f);
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM, meta, meta_x,
                                  hero_top, meta_scale,
                                  LD_PRIMARY_R, LD_PRIMARY_G,
                                  LD_PRIMARY_B, 0.98f);
            render_draw_text_face_clipped(RENDER_FONT_DISPLAY,
                                          s->game_names[gi],
                                          safe_x, hero_top + meta_px
                                                   + gap_xs,
                                          title_scale,
                                          w - 2.0f * safe_x,
                                          LD_ON_SURF_R, LD_ON_SURF_G,
                                          LD_ON_SURF_B, 1.0f);
            {
                float total_w = HOME_SUBCARD_MAXW * u;
                if (total_w > w - 2.0f * safe_x)
                    total_w = w - 2.0f * safe_x;
                home_draw_subcards(s, u, safe_x, sub_top, total_w, sub_h);
            }
        }
    }

    home_draw_footer(s, u);
}

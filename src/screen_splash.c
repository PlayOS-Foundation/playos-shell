/**
 * screen_splash.c — PlayOS boot splash overlay (PS5 / OpenXMB style)
 *
 * Drawn over the login picker for a short hold, then cross-faded out to the
 * picker. Driven by s->splash state and s->elapsed_time; the login screen is
 * already prepared underneath so the fade reveals it without a screen switch.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "shell_svg.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SPLASH_HOLD_SECONDS 1.80
#define SPLASH_FADE_SECONDS 0.55

static Texture2D s_logo_tex;
static bool s_logo_tried;

static void
splash_logo_ensure(void)
{
    static const char *const paths[] = {
        "/usr/share/playos-shell/assets/xmb/boot/playos-logo.svg",
        "assets/xmb/boot/playos-logo.svg",
    };

    if (s_logo_tried)
        return;
    s_logo_tried = true;
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        struct shell_svg_image svg = { 0 };
        Image image = { 0 };
        if (access(paths[i], F_OK) != 0)
            continue;
        if (shell_svg_rasterize(paths[i], 512, 410, &svg) != 0) {
            PLAYOS_LOG_W("shell", "boot splash: SVG logo failed (%s)", paths[i]);
            continue;
        }
        image.data = svg.rgba;
        image.width = svg.width;
        image.height = svg.height;
        image.mipmaps = 1;
        image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        s_logo_tex = LoadTextureFromImage(image);
        shell_svg_image_free(&svg);
        if (s_logo_tex.id != 0)
            break;
    }
}

static float
splash_alpha_now(const struct playos_shell *s)
{
    double t;
    float f;

    if (!s || !s->splash.active)
        return 0.0f;
    if (!s->splash.fading)
        return 1.0f;
    t = (s->elapsed_time - s->splash.fade_started_at) / SPLASH_FADE_SECONDS;
    if (t <= 0.0)
        return 1.0f;
    if (t >= 1.0)
        return 0.0f;
    f = (float)t;
    return 1.0f - f * f * (3.0f - 2.0f * f);
}

void
screen_splash_enter(struct playos_shell *s)
{
    if (!s)
        return;
    shell_splash_state_reset(&s->splash);
    s->splash.active = true;
    s->splash.started_at = s->elapsed_time;
}

void
screen_splash_update(struct playos_shell *s)
{
    double now;

    if (!s || !s->splash.active)
        return;
    now = s->elapsed_time;

    if (!s->splash.fading &&
        shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        s->splash.fading = true;
        s->splash.fade_started_at = now;
    }
    if (!s->splash.fading &&
        now - s->splash.started_at >= SPLASH_HOLD_SECONDS) {
        s->splash.fading = true;
        s->splash.fade_started_at = now;
    }
    if (s->splash.fading &&
        now - s->splash.fade_started_at >= SPLASH_FADE_SECONDS) {
        s->splash.active = false;
        s->screen_change_until = now + PLAYOS_SCREEN_CHANGE_FULL_RATE_S;
    }
}

bool
screen_splash_busy(const struct playos_shell *s)
{
    return s && s->splash.active;
}

static void
splash_draw_waves(struct playos_shell *s, float u, float alpha)
{
    static const struct {
        float amp, freq, speed, ybase, a, width;
    } ribbons[3] = {
        { 46.0f, 0.0028f, 0.7f, 0.56f, 0.22f, 1.8f },
        { 64.0f, 0.0021f, 0.5f, 0.62f, 0.14f, 1.2f },
        { 34.0f, 0.0036f, 0.9f, 0.51f, 0.10f, 1.0f },
    };
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float dw = w / u;
    float dh = h / u;
    float t = (float)(s->elapsed_time - s->splash.started_at) * 0.48f;

    for (int r = 0; r < 3; r++) {
        float ybase = dh * ribbons[r].ybase;
        float px = 0.0f, py = 0.0f;
        for (float x = 0.0f; x <= dw; x += 12.0f) {
            float y = ybase
                    + sinf(x * ribbons[r].freq + t * ribbons[r].speed)
                      * ribbons[r].amp
                    + cosf(x * 0.0014f - t * 0.4f)
                      * (ribbons[r].amp * 0.45f);
            if (x > 0.0f)
                render_draw_line(px * u, py * u, x * u, y * u,
                                 ribbons[r].width * u,
                                 XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                 XMB_GLOW_CYAN_B,
                                 ribbons[r].a * alpha);
            px = x;
            py = y;
        }
    }

    for (int i = 0; i < 34; i++) {
        float r = (float)(i % 3) + 0.8f;
        float pa = 0.12f + (float)(i % 5) * 0.05f;
        float vx = 0.12f + (float)(i % 4) * 0.04f;
        float vy = -0.05f + (float)(i % 3) * 0.03f;
        float px = fmodf((float)((i * 97) % 1280) + t * 60.0f * vx,
                         1280.0f);
        float py = fmodf((float)((i * 53) % 720) + t * 60.0f * vy,
                         720.0f);
        if (px < 0.0f)
            px += 1280.0f;
        if (py < 0.0f)
            py += 720.0f;
        render_draw_circle(px * u, py * u, r * u,
                           0.564706f, 0.811765f, 1.0f, pa * alpha);
    }
}

static void
splash_draw_hint(struct playos_shell *s, float u, float alpha)
{
    const char *label = "Continue to Sign In";
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float lscale = xmb_font_scale(11.0f, u);
    float lpx = (float)render_font_size(lscale);
    float tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label, lscale);
    float circle = 20.0f * u;
    float pill_h = 26.0f * u;
    float pad_x = 14.0f * u;
    float gap = 8.0f * u;
    float safe_x = XMB_SAFE_X * u;
    float safe_y = XMB_SAFE_Y * u;
    float pill_w = pad_x * 2.0f + circle + gap + tw;
    float x = w - safe_x - pill_w;
    float y = h - safe_y - pill_h;
    float bcx = x + pad_x + circle * 0.5f;
    float bcy = y + pill_h * 0.5f;
    float ascale = xmb_font_scale(10.0f, u);
    float apx = (float)render_font_size(ascale);
    float aw = render_text_width_face(RENDER_FONT_MONO, "A", ascale);

    render_draw_rect_rounded(x, y, pill_w, pill_h, pill_h * 0.5f,
                             XMB_GLASS_PILL_R, XMB_GLASS_PILL_G,
                             XMB_GLASS_PILL_B, 0.60f * alpha);
    render_draw_rect_rounded_lines(x, y, pill_w, pill_h, pill_h * 0.5f,
                                   1.0f * u,
                                   XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                   XMB_OUTLINE_VAR_B, 0.70f * alpha);
    render_draw_circle(bcx, bcy, circle * 0.5f,
                       XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                       0.20f * alpha);
    render_draw_circle_lines(bcx, bcy, circle * 0.5f,
                             XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, alpha);
    render_draw_text_face(RENDER_FONT_MONO, "A",
                          bcx - aw * 0.5f, bcy - apx * 0.5f, ascale,
                          XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, alpha);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          x + pad_x + circle + gap, bcy - lpx * 0.5f,
                          lscale, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, alpha);
}

void
screen_splash_draw(struct playos_shell *s)
{
    float w, h, u, cx, cy, logo_w, logo_h, alpha;

    if (!s || !s->splash.active)
        return;
    alpha = splash_alpha_now(s);
    if (alpha <= 0.0f)
        return;
    w = (float)s->output_width;
    h = (float)s->output_height;
    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;

    render_draw_rect_gradient_v(0.0f, 0.0f, w, h * 0.5f,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                alpha,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B,
                                alpha);
    render_draw_rect_gradient_v(0.0f, h * 0.5f, w, h * 0.5f,
                                XMB_BG_MID_R, XMB_BG_MID_G, XMB_BG_MID_B,
                                alpha,
                                XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B,
                                alpha);
    splash_draw_waves(s, u, alpha);

    cx = w * 0.5f;
    cy = h * 0.5f;
    xmb_draw_glow_ellipse(cx, cy, 420.0f * u, 230.0f * u,
                          XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                          0.18f * alpha);
    xmb_draw_glow_ellipse(cx, cy, 280.0f * u, 150.0f * u,
                          XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                          0.10f * alpha);

    logo_w = 180.0f * u;
    logo_h = 144.0f * u;
    splash_logo_ensure();
    if (s_logo_tex.id != 0) {
        xmb_draw_glow(cx, cy, 130.0f * u,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.42f * alpha);
        DrawTexturePro(s_logo_tex,
                       (Rectangle){ 0.0f, 0.0f, (float)s_logo_tex.width,
                                    (float)s_logo_tex.height },
                       (Rectangle){ cx - logo_w * 0.5f,
                                    cy - logo_h * 0.5f,
                                    logo_w, logo_h },
                       (Vector2){ 0.0f, 0.0f }, 0.0f,
                       (Color){ 255, 255, 255,
                                (unsigned char)(alpha * 255.0f) });
    } else {
        float lscale = xmb_font_scale(36.0f, u);
        float lpx = (float)render_font_size(lscale);
        float tw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                                          "PLAYOS", lscale);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, "PLAYOS",
                              cx - tw * 0.5f, cy - lpx * 0.5f, lscale,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, alpha);
    }

    splash_draw_hint(s, u, alpha);
}

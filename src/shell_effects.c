/**
 * shell_effects.c — shared ambient effects component (waves + stars)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_effects.h"
#include "shell_theme.h"
#include "shell_tokens.h"

#include <math.h>
#include <string.h>

int
shell_effects_enabled(const struct playos_shell *s)
{
    return s && s->waves_stars;
}

static void
classic_ribbon(struct playos_shell *s, float base_y_frac, float amp_frac,
               float wavelength_frac, float phase, float thick_frac,
               float r, float g, float b, float alpha)
{
    int w = s->output_width;
    int h = s->output_height;
    const int segments = 16;
    float time = (float)s->bg_anim_time;
    float px = 0.0f, py = 0.0f;

    for (int i = 0; i <= segments; i++) {
        float t = (float)i / (float)segments;
        float x = -w * 0.06f + t * (float)w * 1.12f;
        float u = x / ((float)w * wavelength_frac);
        float y = ((float)h) * base_y_frac
                + ((float)h) * amp_frac
                  * sinf(u * 6.2831853f + phase + time * 0.55f)
                + ((float)h) * amp_frac * 0.35f
                  * sinf(u * 11.3f - phase * 0.7f + time * 0.32f);
        if (i > 0) {
            float a = alpha * (0.55f + 0.45f * sinf(t * 3.14159f));
            render_draw_line(px, py, x, y,
                             ((float)h) * thick_frac, r, g, b, a);
        }
        px = x;
        py = y;
    }
}

void
shell_effects_draw_xmb_waves(struct playos_shell *s, float u,
                             const struct xmb_backdrop_cfg *cfg)
{
    float w, h, design_w, base, time;
    int count;

    if (!shell_effects_enabled(s) || !cfg)
        return;
    count = cfg->wave_count;
    if (u <= 0.0f)
        count = 0;

    w = (float)s->output_width;
    h = (float)s->output_height;
    design_w = w / u;
    base = h * cfg->wave_base_frac;
    time = (float)s->bg_anim_time * 0.48f;

    for (int i = 0; i < count; i++) {
        float amp = (62.0f + (float)i * 4.0f) * u;
        float phase = time + (float)i * 0.20f;
        float offset = base
                     + ((float)i - (float)count * 0.5f) * cfg->wave_spacing * u;
        float alpha = cfg->wave_alpha_base
                    + (float)(i % 3) * cfg->wave_alpha_step;
        float lw = (i == cfg->wave_highlight ? 2.2f : 1.3f) * u;
        float px = 0.0f, py = 0.0f;
        const int segs = 140;

        for (int k = 0; k <= segs; k++) {
            float xd = design_w * (float)k / (float)segs;
            float y = offset
                    + sinf(xd * cfg->wave_freq_a + phase) * amp
                    + cosf(xd * cfg->wave_freq_a * cfg->wave_freq_b_scale
                           - phase * cfg->wave_phase_mul) * amp * 0.45f;
            float xs = xd * u;
            if (k > 0)
                render_draw_line(px, py, xs, y, lw,
                                 cfg->wave_r, cfg->wave_g, cfg->wave_b,
                                 alpha);
            px = xs;
            py = y;
        }
    }

    if (cfg->particle_count > 0) {
        float at = (float)s->bg_anim_time;
        for (int i = 0; i < cfg->particle_count; i++) {
            float pr = ((float)(i % 3)) * 0.7f + 0.8f;
            float pa = 0.12f + (float)(i % 4) * 0.06f;
            float vx = 0.15f + (float)(i % 3) * 0.08f;
            float pxx = fmodf((float)((i * 97) % 1280) + at * 60.0f * vx,
                              1280.0f);
            float pyy = (float)((i * 53) % 720);
            render_draw_circle(pxx * u, pyy * u, pr * u,
                               XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                               pa);
        }
    }
}

void
shell_effects_draw_classic_waves(struct playos_shell *s)
{
    const struct shell_theme *t;
    const bool subdued = strcmp(shell_theme_id(), "dark") == 0 ||
                         strcmp(shell_theme_id(), "midnight") == 0;
    float dim = subdued ? 0.62f : 1.0f;
    float ar, ag, ab, fr, fg, fb;

    if (!shell_effects_enabled(s))
        return;
    if (strcmp(shell_theme_id(), "high-contrast") == 0 ||
        strcmp(shell_theme_id(), "oled") == 0)
        return;
    t = shell_theme_get();
    ar = ui_lerpf(t->bg_r, t->accent_r, 0.65f);
    ag = ui_lerpf(t->bg_g, t->accent_g, 0.65f);
    ab = ui_lerpf(t->bg_b, t->accent_b, 0.65f);
    fr = ui_lerpf(t->bg_r, t->focus_r, 0.72f);
    fg = ui_lerpf(t->bg_g, t->focus_g, 0.72f);
    fb = ui_lerpf(t->bg_b, t->focus_b, 0.72f);

    classic_ribbon(s, 0.78f, 0.060f, 1.10f, 0.2f, 0.030f,
                   ar, ag, ab, 0.14f * dim);
    classic_ribbon(s, 0.70f, 0.075f, 0.92f, 1.6f, 0.022f,
                   fr, fg, fb, 0.10f * dim);
    classic_ribbon(s, 0.86f, 0.050f, 1.35f, 3.0f, 0.016f,
                   ar, ag, ab, 0.11f * dim);
}

void
shell_effects_draw_splash(struct playos_shell *s, float u, float alpha)
{
    static const struct {
        float amp, freq, speed, ybase, a, width;
    } ribbons[3] = {
        { 46.0f, 0.0028f, 0.7f, 0.56f, 0.22f, 1.8f },
        { 64.0f, 0.0021f, 0.5f, 0.62f, 0.14f, 1.2f },
        { 34.0f, 0.0036f, 0.9f, 0.51f, 0.10f, 1.0f },
    };
    float w, h, dw, dh, t;

    if (!shell_effects_enabled(s) || alpha <= 0.0f)
        return;
    w = (float)s->output_width;
    h = (float)s->output_height;
    dw = w / u;
    dh = h / u;
    t = shell_motion_enabled(s)
        ? (float)(s->elapsed_time - s->splash.started_at) * 0.48f
        : 0.0f;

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
                           XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                           pa * alpha);
    }
}

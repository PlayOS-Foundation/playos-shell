/**
 * xmb_ui.h — shared OpenXMB render helpers (Sprint 68)
 *
 * Shared backdrop/glow/wave/footer-item primitives extracted from the login
 * picker and Home screen. Per-screen presets preserve their exact rendering.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_XMB_UI_H
#define PLAYOS_XMB_UI_H

#include "raylib.h"
#include "shell_tokens.h"

struct playos_shell;

struct xmb_backdrop_cfg {
    int   wave_count;
    float wave_base_frac;
    float wave_spacing;
    float wave_freq_a;
    float wave_freq_b_scale;
    float wave_phase_mul;
    float wave_alpha_base;
    float wave_alpha_step;
    float wave_r, wave_g, wave_b;
    int   wave_highlight;
    int   particle_count;
    int   glow_layer_count;
    struct {
        float rx, ry, alpha;
    } glow_layers[2];
};

struct xmb_footer_item_cfg {
    int   pill;
    int   primary;
    int   ring_style;        /* 0 = Home, 1 = Users */
    int   adaptive_segments; /* 0 = 32 (Home), 1 = clamp(32,192,r*1.1) */
    float label_r, label_g, label_b;
};

struct xmb_hint_item {
    const char *badge;
    const char *label;
    int pill;
    int primary;
};

void xmb_draw_hint_row(struct playos_shell *s, float u,
                       const struct xmb_hint_item *items, int count);

void xmb_glow_ensure(void);
Texture2D xmb_glow_texture(void);
void xmb_ui_unload(void);

void xmb_draw_glow_ellipse(float cx, float cy, float rx, float ry,
                           float r, float g, float b, float a);
void xmb_draw_glow(float cx, float cy, float radius,
                   float r, float g, float b, float a);
void xmb_draw_backdrop(struct playos_shell *s, float u,
                       const struct xmb_backdrop_cfg *cfg);
void xmb_draw_backdrop_at(struct playos_shell *s, float u,
                          const struct xmb_backdrop_cfg *cfg,
                          float glow_cx, float glow_cy);
void xmb_draw_home_backdrop(struct playos_shell *s, float u);
void xmb_draw_home_backdrop_at(struct playos_shell *s, float u,
                               float glow_cx, float glow_cy);
void xmb_draw_topbar(struct playos_shell *s, float u, int selected_nav);
/* Glowing capsule backfill used behind focused top-bar/tab items. */
void xmb_draw_selection_backfill(float x, float y, float w, float h,
                                 float radius, float u, float pulse);
void xmb_draw_text_glow_face(int face, const char *text, float x, float y,
                             float scale, float r, float g, float b,
                             float alpha);
void xmb_draw_home_footer(struct playos_shell *s, float u, const char *a_label,
                          const char *y_label, const char *lr_label);

float xmb_footer_measure_badge(float u, const char *badge, int pill);
float xmb_footer_measure_label(float u, const char *label);
float xmb_footer_measure_item(float u, const char *badge, const char *label,
                              int pill);
void xmb_draw_footer_item(float x, float cy, float u,
                          const char *badge, const char *label,
                          const struct xmb_footer_item_cfg *cfg);

#endif /* PLAYOS_XMB_UI_H */

/**
 * shell_tokens.h — the shell's single palette, typography and layout-role header
 * (Sprint 72; merges Sprint 60 ui_tokens.h and Sprint 68 xmb_tokens.h)
 *
 * Two geometry idioms:
 *   - OpenXMB design units: XMB_* metrics on the 1280x720 reference canvas,
 *     scaled with u = output_height / 720 via xmb_font_scale().
 *   - Classic fractional roles: UI_* roles as fractions of the output size via
 *     ui_font_scale() and layout_math.c.
 *
 * Dynamic theme palettes (blue/dark/high-contrast/oled/midnight, accents) live
 * in shell_theme.c; this header holds fixed design/semantic constants and pure
 * helpers only (no raylib dependency).
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_TOKENS_H
#define PLAYOS_SHELL_TOKENS_H

/* ── Active OpenXMB palette (sRGB 0..1, driven by shell_theme palettes) ── */
struct xmb_colors {
    float bg_deep_r, bg_deep_g, bg_deep_b;
    float bg_mid_r, bg_mid_g, bg_mid_b;
    float glass_pill_r, glass_pill_g, glass_pill_b;
    float glow_cyan_r, glow_cyan_g, glow_cyan_b;
    float focus_r, focus_g, focus_b;
    float on_surf_r, on_surf_g, on_surf_b;
    float on_surf_var_r, on_surf_var_g, on_surf_var_b;
    float outline_r, outline_g, outline_b;
    float outline_var_r, outline_var_g, outline_var_b;
    float surf_cont_r, surf_cont_g, surf_cont_b;
    float surf_low_r, surf_low_g, surf_low_b;
    float surf_high_r, surf_high_g, surf_high_b;
    float primary_r, primary_g, primary_b;
    float wave_r, wave_g, wave_b;
};

const struct xmb_colors *xmb_colors(void);

#define XMB_BG_DEEP_R     (xmb_colors()->bg_deep_r)
#define XMB_BG_DEEP_G     (xmb_colors()->bg_deep_g)
#define XMB_BG_DEEP_B     (xmb_colors()->bg_deep_b)
#define XMB_BG_MID_R      (xmb_colors()->bg_mid_r)
#define XMB_BG_MID_G      (xmb_colors()->bg_mid_g)
#define XMB_BG_MID_B      (xmb_colors()->bg_mid_b)
#define XMB_GLASS_PILL_R  (xmb_colors()->glass_pill_r)
#define XMB_GLASS_PILL_G  (xmb_colors()->glass_pill_g)
#define XMB_GLASS_PILL_B  (xmb_colors()->glass_pill_b)
#define XMB_GLOW_CYAN_R   (xmb_colors()->glow_cyan_r)
#define XMB_GLOW_CYAN_G   (xmb_colors()->glow_cyan_g)
#define XMB_GLOW_CYAN_B   (xmb_colors()->glow_cyan_b)
#define XMB_FOCUS_R       (xmb_colors()->focus_r)
#define XMB_FOCUS_G       (xmb_colors()->focus_g)
#define XMB_FOCUS_B       (xmb_colors()->focus_b)
#define XMB_ON_SURF_R     (xmb_colors()->on_surf_r)
#define XMB_ON_SURF_G     (xmb_colors()->on_surf_g)
#define XMB_ON_SURF_B     (xmb_colors()->on_surf_b)
#define XMB_ON_SURF_VAR_R (xmb_colors()->on_surf_var_r)
#define XMB_ON_SURF_VAR_G (xmb_colors()->on_surf_var_g)
#define XMB_ON_SURF_VAR_B (xmb_colors()->on_surf_var_b)
#define XMB_OUTLINE_R     (xmb_colors()->outline_r)
#define XMB_OUTLINE_G     (xmb_colors()->outline_g)
#define XMB_OUTLINE_B     (xmb_colors()->outline_b)
#define XMB_OUTLINE_VAR_R (xmb_colors()->outline_var_r)
#define XMB_OUTLINE_VAR_G (xmb_colors()->outline_var_g)
#define XMB_OUTLINE_VAR_B (xmb_colors()->outline_var_b)
#define XMB_SURF_CONT_R   (xmb_colors()->surf_cont_r)
#define XMB_SURF_CONT_G   (xmb_colors()->surf_cont_g)
#define XMB_SURF_CONT_B   (xmb_colors()->surf_cont_b)
#define XMB_SURF_LOW_R    (xmb_colors()->surf_low_r)
#define XMB_SURF_LOW_G    (xmb_colors()->surf_low_g)
#define XMB_SURF_LOW_B    (xmb_colors()->surf_low_b)
#define XMB_SURF_HIGH_R   (xmb_colors()->surf_high_r)
#define XMB_SURF_HIGH_G   (xmb_colors()->surf_high_g)
#define XMB_SURF_HIGH_B   (xmb_colors()->surf_high_b)
#define XMB_PRIMARY_R     (xmb_colors()->primary_r)
#define XMB_PRIMARY_G     (xmb_colors()->primary_g)
#define XMB_PRIMARY_B     (xmb_colors()->primary_b)
#define XMB_WAVE_R        (xmb_colors()->wave_r)
#define XMB_WAVE_G        (xmb_colors()->wave_g)
#define XMB_WAVE_B        (xmb_colors()->wave_b)

/* OpenXMB design-space metrics (1280x720 reference). */
#define XMB_SAFE_X        48.0f
#define XMB_SAFE_Y        32.0f
#define XMB_MAIN_LEFT     32.0f
#define XMB_ROW_PAD_X     24.0f
#define XMB_ROW_PAD_Y     8.0f
#define XMB_SEL_PAD_Y     16.0f
#define XMB_AVATAR_UNSEL  80.0f
#define XMB_AVATAR_SEL    104.0f
#define XMB_ROW_GAP       24.0f
#define XMB_ROW_PITCH     140.0f   /* sel_half + gap + unsel_half */
#define XMB_SELECTED_W    448.0f
#define XMB_CORNER_ARM    14.0f
#define XMB_CORNER_THICK  2.0f
#define XMB_HINT_CIRCLE   34.0f
#define XMB_CARD_W        192.0f
#define XMB_CARD_H        256.0f
#define XMB_CARD_SEL_W    240.0f
#define XMB_CARD_SEL_H    288.0f
#define XMB_CARD_RADIUS   24.0f
#define XMB_CARD_PITCH    246.0f   /* selected half + gap + side half */

/* P2-S6: shared topbar metrics (design units, scale with xmb_px). */
#define XMB_TOPBAR_PILL_H        42.0f
#define XMB_TOPBAR_NAV_H         34.0f
#define XMB_TOPBAR_NAV_PAD_X     16.0f
#define XMB_TOPBAR_GAP           16.0f
#define XMB_TOPBAR_RADIUS         6.0f
#define XMB_TOPBAR_SETTINGS_ICON 24.0f
#define XMB_TOPBAR_AVATAR        30.0f
#define XMB_TOPBAR_AVATAR_ICON   20.0f
#define XMB_TOPBAR_USER_GAP       8.0f
#define XMB_TOPBAR_GLOW_INNER     1.8f
#define XMB_TOPBAR_GLOW_OUTER     3.2f

/* Scale a design-unit token by the renderer's u (H/720). */
static inline float
xmb_px(float design_px, float u)
{
    return design_px * u;
}

/* render_draw_text scale (render_font_size multiplies scale by 7). */
static inline float
xmb_font_scale(float design_px, float u)
{
    if (design_px < 17.0f)
        design_px += (17.0f - design_px) * 0.42f;
    return design_px * u / 7.0f;
}

/* ── Classic fractional layout/typography roles (Sprint 60) ───────────── */
#define UI_TOP_HUD_FRAC        0.060f
#define UI_TOP_SAFE_OFF_FRAC   0.020f
#define UI_BOTTOM_HINT_FRAC    0.065f
#define UI_SIDE_MARGIN_FRAC    0.030f
#define UI_CONTENT_PAD_FRAC    0.020f
#define UI_CARD_RADIUS_FRAC    0.018f
#define UI_FOCUS_SCALE         1.05f
/* P2-S6: classic chrome multiplier and pixel floors. */
#define UI_MODAL_RADIUS_FACTOR 1.8f
#define UI_HUD_MIN_PX          24.0f
#define UI_SDF_AA_PAD_PX        2.0f

/* Typography roles as fractions of output height (pixel size = frac * H). */
#define UI_FONT_DISPLAY_FRAC   0.044f
#define UI_FONT_HEADER_FRAC    0.030f
#define UI_FONT_FOCUS_FRAC     0.026f
#define UI_FONT_BODY_FRAC      0.022f
#define UI_FONT_META_FRAC      0.018f
#define UI_FONT_HUD_FRAC       0.017f

/* Vertical rail (classic layout). */
#define UI_RAIL_LEFT_FRAC      0.040f
#define UI_RAIL_RIGHT_FRAC     0.230f
#define UI_RAIL_FIRST_CY_FRAC  0.200f
#define UI_RAIL_SPAN_FRAC      0.512f
#define UI_RAIL_ICON_ACTIVE_FRAC 0.095f
#define UI_RAIL_ICON_DIM_FRAC    0.062f

/* Right content area. */
#define UI_CONTENT_LEFT_FRAC   0.260f
#define UI_CONTENT_RIGHT_FRAC  0.960f
#define UI_CONTENT_FOCUS_X_FRAC 0.600f
#define UI_CONTENT_FOCUS_Y_FRAC 0.500f
#define UI_GAME_CARD_W_FRAC    0.240f
#define UI_GAME_CARD_H_FRAC    0.300f
#define UI_CATEGORY_CARD_W_FRAC 0.320f
#define UI_CATEGORY_CARD_H_FRAC 0.240f

static inline float
ui_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float
ui_lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

/* Convert a typography role fraction of height into the shell's draw scale
 * (render_font_size multiplies scale by 7 to get nominal pixel size). */
static inline float
ui_font_scale(float h, float frac)
{
    return (h * frac) / 7.0f;
}

/* ── Semantic status/colour roles (fixed, tuned for dark backdrops) ───── */
#define SHELL_COLOR_DANGER_R   1.00f
#define SHELL_COLOR_DANGER_G   0.45f
#define SHELL_COLOR_DANGER_B   0.45f
#define SHELL_COLOR_SUCCESS_R  0.50f
#define SHELL_COLOR_SUCCESS_G  1.00f
#define SHELL_COLOR_SUCCESS_B  0.50f
#define SHELL_COLOR_WARN_R     1.00f
#define SHELL_COLOR_WARN_G     0.75f
#define SHELL_COLOR_WARN_B     0.20f
#define SHELL_COLOR_SURFACE_R  0.10f
#define SHELL_COLOR_SURFACE_G  0.12f
#define SHELL_COLOR_SURFACE_B  0.18f
#define SHELL_COLOR_SCRIM_R    0.00f
#define SHELL_COLOR_SCRIM_G    0.00f
#define SHELL_COLOR_SCRIM_B    0.00f
#define SHELL_SCRIM_ALPHA      0.55f

#endif /* PLAYOS_SHELL_TOKENS_H */

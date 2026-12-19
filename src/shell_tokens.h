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

/* ── OpenXMB palette (fixed, sRGB 0..1) ───────────────────────────────── */
#define XMB_BG_DEEP_R     0.023529f
#define XMB_BG_DEEP_G     0.078431f
#define XMB_BG_DEEP_B     0.180392f
#define XMB_BG_MID_R      0.043137f
#define XMB_BG_MID_G      0.145098f
#define XMB_BG_MID_B      0.313725f
#define XMB_GLASS_PILL_R  0.050980f
#define XMB_GLASS_PILL_G  0.141176f
#define XMB_GLASS_PILL_B  0.282353f
#define XMB_GLOW_CYAN_R   0.219608f
#define XMB_GLOW_CYAN_G   0.713725f
#define XMB_GLOW_CYAN_B   1.000000f
#define XMB_FOCUS_R       0.901961f
#define XMB_FOCUS_G       0.949020f
#define XMB_FOCUS_B       1.000000f
#define XMB_ON_SURF_R     0.929412f
#define XMB_ON_SURF_G     0.945098f
#define XMB_ON_SURF_B     0.968627f
#define XMB_ON_SURF_VAR_R 0.745098f
#define XMB_ON_SURF_VAR_G 0.784314f
#define XMB_ON_SURF_VAR_B 0.823529f
#define XMB_OUTLINE_R     0.541176f
#define XMB_OUTLINE_G     0.690196f
#define XMB_OUTLINE_B     0.807843f
#define XMB_OUTLINE_VAR_R 0.137255f
#define XMB_OUTLINE_VAR_G 0.290196f
#define XMB_OUTLINE_VAR_B 0.396078f
#define XMB_SURF_CONT_R   0.058824f
#define XMB_SURF_CONT_G   0.152941f
#define XMB_SURF_CONT_B   0.321569f
#define XMB_SURF_LOW_R    0.043137f
#define XMB_SURF_LOW_G    0.125490f
#define XMB_SURF_LOW_B    0.266667f
#define XMB_SURF_HIGH_R   0.082353f
#define XMB_SURF_HIGH_G   0.196078f
#define XMB_SURF_HIGH_B   0.388235f
#define XMB_PRIMARY_R     0.564706f
#define XMB_PRIMARY_G     0.811765f
#define XMB_PRIMARY_B     1.000000f
#define XMB_WAVE_R        0.298039f
#define XMB_WAVE_G        0.760784f
#define XMB_WAVE_B        1.000000f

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
#define UI_FOCUS_SCALE_MOTION  1.05f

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

/**
 * ui_tokens.h — S60 shared layout, typography and visual tokens
 *
 * All dimensions are fractions of the output size, never hardcoded pixels.
 * Pure helpers (no raylib) so layout math stays unit-testable on the host.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UI_TOKENS_H
#define PLAYOS_UI_TOKENS_H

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

/* Vertical rail (Home/Media Bar). */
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

#endif /* PLAYOS_UI_TOKENS_H */

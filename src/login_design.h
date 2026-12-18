/**
 * login_design.h — OpenXMB login screen design tokens (2026-12-18)
 *
 * Colours and design-space metrics from the supplied HTML prototype. The
 * prototype is a 1280x720 canvas; callers scale design pixels with u = H/720.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_LOGIN_DESIGN_H
#define PLAYOS_LOGIN_DESIGN_H

/* Palette (sRGB 0..1). */
#define LD_BG_DEEP_R     0.023529f
#define LD_BG_DEEP_G     0.078431f
#define LD_BG_DEEP_B     0.180392f
#define LD_BG_MID_R      0.043137f
#define LD_BG_MID_G      0.145098f
#define LD_BG_MID_B      0.313725f
#define LD_GLASS_PILL_R  0.050980f
#define LD_GLASS_PILL_G  0.141176f
#define LD_GLASS_PILL_B  0.282353f
#define LD_GLOW_CYAN_R   0.219608f
#define LD_GLOW_CYAN_G   0.713725f
#define LD_GLOW_CYAN_B   1.000000f
#define LD_FOCUS_R       0.901961f
#define LD_FOCUS_G       0.949020f
#define LD_FOCUS_B       1.000000f
#define LD_ON_SURF_R     0.929412f
#define LD_ON_SURF_G     0.945098f
#define LD_ON_SURF_B     0.968627f
#define LD_ON_SURF_VAR_R 0.745098f
#define LD_ON_SURF_VAR_G 0.784314f
#define LD_ON_SURF_VAR_B 0.823529f
#define LD_OUTLINE_R     0.541176f
#define LD_OUTLINE_G     0.690196f
#define LD_OUTLINE_B     0.807843f
#define LD_OUTLINE_VAR_R 0.137255f
#define LD_OUTLINE_VAR_G 0.290196f
#define LD_OUTLINE_VAR_B 0.396078f
#define LD_SURF_CONT_R   0.058824f
#define LD_SURF_CONT_G   0.152941f
#define LD_SURF_CONT_B   0.321569f
#define LD_SURF_LOW_R    0.043137f
#define LD_SURF_LOW_G    0.125490f
#define LD_SURF_LOW_B    0.266667f
#define LD_SURF_HIGH_R   0.082353f
#define LD_SURF_HIGH_G   0.196078f
#define LD_SURF_HIGH_B   0.388235f
#define LD_PRIMARY_R     0.564706f
#define LD_PRIMARY_G     0.811765f
#define LD_PRIMARY_B     1.000000f
#define LD_WAVE_R        0.298039f
#define LD_WAVE_G        0.760784f
#define LD_WAVE_B        1.000000f

/* Design-space metrics (1280x720 reference). */
#define LD_SAFE_X        48.0f
#define LD_SAFE_Y        32.0f
#define LD_MAIN_LEFT     32.0f
#define LD_ROW_PAD_X     24.0f
#define LD_ROW_PAD_Y     8.0f
#define LD_SEL_PAD_Y     16.0f
#define LD_AVATAR_UNSEL  80.0f
#define LD_AVATAR_SEL    104.0f
#define LD_ROW_GAP       24.0f
#define LD_ROW_PITCH     140.0f   /* sel_half + gap + unsel_half */
#define LD_SELECTED_W    448.0f
#define LD_CORNER_ARM    14.0f
#define LD_CORNER_THICK  2.0f
#define LD_HINT_CIRCLE   34.0f
#define LD_CARD_W        192.0f
#define LD_CARD_H        256.0f
#define LD_CARD_SEL_W    240.0f
#define LD_CARD_SEL_H    288.0f
#define LD_CARD_RADIUS   24.0f
#define LD_CARD_PITCH    246.0f   /* selected half + gap + side half */

/* render_draw_text scale (render_font_size multiplies scale by 7). */
static inline float
ld_font_scale(float design_px, float u)
{
    return design_px * u / 7.0f;
}

#endif /* PLAYOS_LOGIN_DESIGN_H */

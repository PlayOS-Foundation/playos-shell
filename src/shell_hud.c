/**
 * shell_hud.c — S60 top HUD wrappers (unified Shell Bar since S80)
 *
 * Classic screens and Login draw the same right-aligned status cluster
 * through shell_bar.c; the XMB top bar calls it directly.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_hud.h"
#include "shell_bar.h"
#include "shell_tokens.h"
#include "layout_math.h"

void
shell_hud_draw(struct playos_shell *s)
{
    int w, h;
    float u, band, pill_h, y;

    if (!s || s->status_bar_mode == SHELL_STATUS_BAR_OFF)
        return;
    w = s->output_width;
    h = s->output_height;
    if (w <= 0 || h <= 0)
        return;
    u = (float)h / 720.0f;
    band = layout_hud_height((float)h, s->status_bar_mode);
    pill_h = 42.0f * u;
    y = (band - pill_h) * 0.5f;
    if (y < 0.0f)
        y = 0.0f;
    (void)shell_bar_draw_status(s, (float)w - XMB_SAFE_X * u, y, u);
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
    (void)shell_bar_draw_status(s, fw - XMB_SAFE_X * u, XMB_SAFE_Y * u, u);
}

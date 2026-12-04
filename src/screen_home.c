/**
 * screen_home.c — PlayOS Media Bar root scene (Sprint 28)
 *
 * The root owns the category rail and the Games column. Other categories
 * temporarily route to the existing Settings tabs; Sprint 29 converts them.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "playos/playos_logging.h"

void
screen_home_enter(struct playos_shell *s)
{
    /* Load the manifest data once; the Games column reads the same arrays as
     * the legacy library screen. Re-entering HOME keeps the current category
     * so Settings/Detail round-trips return to the right place. */
    screen_library_load(s, false);
    media_bar_theme_load();
    media_bar_enter(s, -1);
    PLAYOS_LOG_I("shell", "media_bar: category %d (%s), games %d",
                 s->media_bar.category,
                 media_bar_category_label(s->media_bar.category),
                 s->game_count);
}

void
screen_home_update(struct playos_shell *s)
{
    media_bar_update(s);
}

void
screen_home_draw(struct playos_shell *s)
{
    media_bar_draw(s);
}

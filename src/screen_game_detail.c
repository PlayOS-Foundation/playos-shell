/**
 * screen_game_detail.c — Game detail / launch screen for PlayOS Shell
 *
 * Shows the selected game's title and a "Launch" option.
 * Sends LaunchGame to playos-init via trusted IPC on /run/playos/control.sock.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "playos/playos_logging.h"

#include <stdio.h>
#include <string.h>

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

/* ── Enter ─────────────────────────────────────────────────────────────── */

static void
format_size(long bytes, char *out, size_t out_sz)
{
    if (bytes < 0) {
        snprintf(out, out_sz, "--");
    } else if (bytes < 1024) {
        snprintf(out, out_sz, "%ld B", bytes);
    } else if (bytes < 1024L * 1024L) {
        snprintf(out, out_sz, "%.1f KB", (double)bytes / 1024.0);
    } else if (bytes < 1024L * 1024L * 1024L) {
        snprintf(out, out_sz, "%.1f MB",
                 (double)bytes / (1024.0 * 1024.0));
    } else {
        snprintf(out, out_sz, "%.2f GB",
                 (double)bytes / (1024.0 * 1024.0 * 1024.0));
    }
}

void
screen_game_detail_enter(struct playos_shell *s)
{
    int idx = s->selected_game_index;
    const char *display_name = s->game_names[idx];
    const char *id = s->game_ids[idx];

    PLAYOS_LOG_I("shell", "game_detail: viewing '%s' (id: %s)",
                 display_name[0] ? display_name : id, id);

    if (!s->game_size_valid || s->game_size_index != idx) {
        s->game_size_bytes = screen_library_game_size(id);
        s->game_size_index = idx;
        s->game_size_valid = (s->game_size_bytes >= 0);
    }

    shell_playtime_get(id, &s->game_played_seconds, &s->game_last_epoch);
}

/* ── Update ────────────────────────────────────────────────────────────── */

void
screen_game_detail_update(struct playos_shell *s)
{
    /* Defensive: this screen must never act on input while a game owns the
     * screen. The main loop already skips screen updates when suspended, but B
     * here terminates a running game, so the guard is repeated locally. */
    if (s->is_suspended)
        return;

    /* A: Launch */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        const char *game_id = s->game_ids[s->selected_game_index];
#ifdef PLAYOS_TRUSTED_IPC
        PLAYOS_LOG_I("shell", "game_detail: launching '%s' via IPC", game_id);

        /* playos_trusted_launch_game() opens its own connection
         * (connect→send→recv→close). Do NOT pre-open a second connection
         * via playos_trusted_connect() — the single-connection IPC server
         * would block reading the unused fd and delay (or deadlock) the
         * real launch request. */
        int ret = playos_trusted_launch_game(-1, game_id);
        if (ret == 0) {
            PLAYOS_LOG_I("shell", "game_detail: launch accepted for '%s'",
                         game_id);
            /* S33: fallback id if the GameStarted payload is unreadable. */
            snprintf(s->session_game_id, sizeof(s->session_game_id),
                     "%s", game_id);
            /* init has already spawned the game by the time the LaunchGameAck
             * returns, so it is safe to treat the game as running here. */
            s->game_running = true;
        } else {
            PLAYOS_LOG_E("shell", "game_detail: launch failed for '%s'",
                         game_id);
        }
#else
        PLAYOS_LOG_W("shell", "game_detail: launch requested for '%s' "
                     "(IPC not available)", game_id);
#endif
        /* Stay on this screen */
    }

    /* Y: toggle favourite (S35). */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH))
        library_favorite_toggle(s, s->selected_game_index);

    /* B: back to the Media Bar Games column. If a game is running, tell init
     * to terminate it first — otherwise the game keeps running and its
     * foregrounded surface stays on top of the shell. */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
#ifdef PLAYOS_TRUSTED_IPC
        if (s->game_running) {
            PLAYOS_LOG_I("shell", "game_detail: terminating running game");
            playos_trusted_terminate_game(-1);
            s->game_running = false;
        }
#endif
        s->current_screen = SCREEN_HOME;
        screen_home_enter(s);
        return;
    }
}

/* ── Draw ──────────────────────────────────────────────────────────────── */

void
screen_game_detail_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    const struct media_bar_theme *t = media_bar_theme_get();
    int idx = s->selected_game_index;
    const char *name = s->game_names[idx];
    const char *version = s->game_versions[idx];
    const char *desc = s->game_descriptions[idx];
    float base = (float)h / 240.0f * s->dpi_scale;
    float panel_x = (float)w * 0.16f;
    float panel_y = (float)h * 0.16f;
    float panel_w = (float)w * 0.68f;
    float panel_h = (float)h * 0.62f;
    float icon = (float)h * 0.22f;
    float title_scale = base * 0.85f;
    float body_scale = base * 0.50f;
    float hint_scale = base * 0.42f;
    float desc_x, desc_y;

    /* Keep the rail and Games column visible behind a modal detail card: the
     * detail is a zoomed panel, not a separate visual world. */
    media_bar_draw(s);

    render_draw_rect(0.0f, 0.0f, (float)w, (float)h,
                     t->bg_r, t->bg_g, t->bg_b, 0.55f);
    render_draw_rect(panel_x, panel_y, panel_w, panel_h,
                     0.055f, 0.085f, 0.150f, 0.97f);
    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_GAMES, &ar, &ag, &ab);
        render_draw_rect(panel_x, panel_y, panel_w, (float)h * 0.004f,
                         ar, ag, ab, 0.90f);
    }

    if (!name[0])
        name = s->game_ids[idx];

    render_draw_text_bold(name, panel_x + base * 2.0f,
                          panel_y + base * 2.0f,
                          title_scale, t->text_r, t->text_g, t->text_b,
                          1.0f);

    if (version[0]) {
        char ver[128];
        snprintf(ver, sizeof(ver), "v%s", version);
        render_draw_text(ver, panel_x + base * 2.0f,
                         panel_y + base * 2.0f + title_scale * 10.0f,
                         body_scale * 0.8f, t->dim_r, t->dim_g, t->dim_b,
                         1.0f);
    }

    if (!screen_library_draw_icon(s, idx,
                                  panel_x + base * 2.0f,
                                  panel_y + base * 7.0f,
                                  icon, 1.0f)) {
        render_draw_rect(panel_x + base * 2.0f, panel_y + base * 7.0f,
                         icon, icon, 0.14f, 0.20f, 0.30f, 1.0f);
        render_draw_text("?", panel_x + base * 2.0f + icon * 0.38f,
                         panel_y + base * 7.0f + icon * 0.30f,
                         icon / 62.0f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
    }

    if (!desc[0])
        desc = "No description available.";

    desc_x = panel_x + base * 4.0f + icon;
    desc_y = panel_y + base * 7.0f;
    render_begin_scissor((int)desc_x, (int)panel_y,
                         (int)(panel_x + panel_w - desc_x),
                         (int)panel_h);
    render_draw_text(desc, desc_x, desc_y, body_scale,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_end_scissor();

    /* S33: usage metadata under the icon. */
    {
        char played[48], last[48], size_text[32];
        float my = panel_y + base * 7.0f + icon + base * 1.5f;
        float step = base * 4.6f;
        float label_x = panel_x + base * 2.0f;
        float value_x = panel_x + base * 15.0f;
        float ms = body_scale * 0.9f;

        shell_playtime_format_played(s->game_played_seconds,
                                     played, sizeof(played));
        shell_playtime_format_last(s->game_last_epoch, last, sizeof(last));
        format_size(s->game_size_bytes, size_text, sizeof(size_text));

        render_draw_text("Played", label_x, my, ms,
                         t->dim_r, t->dim_g, t->dim_b, 0.9f);
        render_draw_text(played, value_x, my, ms,
                         t->text_r, t->text_g, t->text_b, 1.0f);
        render_draw_text("Last played", label_x, my + step, ms,
                         t->dim_r, t->dim_g, t->dim_b, 0.9f);
        render_draw_text(last, value_x, my + step, ms,
                         t->text_r, t->text_g, t->text_b, 1.0f);
        render_draw_text("Size", label_x, my + step * 2.0f, ms,
                         t->dim_r, t->dim_g, t->dim_b, 0.9f);
        render_draw_text(size_text, value_x, my + step * 2.0f, ms,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    }

    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_GAMES, &ar, &ag, &ab);
        render_draw_text("A: Launch", panel_x + base * 2.0f,
                         panel_y + panel_h - base * 5.0f, body_scale,
                         ar, ag, ab, 1.0f);
    }
    render_draw_text(library_is_favorite(s, s->selected_game_index)
                         ? "Y: Unfavorite" : "Y: Favorite",
                     panel_x + base * 14.0f,
                     panel_y + panel_h - base * 5.0f, hint_scale,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
    render_draw_text("B: Back to Games",
                     panel_x + base * 26.0f,
                     panel_y + panel_h - base * 5.0f, hint_scale,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

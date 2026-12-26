/**
 * screen_game_detail.c — Game detail / launch screen for PlayOS Shell
 *
 * Shows the selected game's title and a "Launch" option.
 * Sends LaunchGame to playos-init via trusted IPC on /run/playos/control.sock.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "playos/playos_logging.h"
#include "cloud_data.h"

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

    s->gd_cloud_cursor = 0;
    s->gd_cloud_has_trophies = 0;
    s->gd_cloud_has_boards = 0;
    memset(&s->gd_cloud_summary, 0, sizeof(s->gd_cloud_summary));
    {
        struct cloud_game_data data;
        const char *pid = s->profile_id[0] ? s->profile_id : "default";
        if (cloud_data_load_game(pid, id, &data) == 0) {
            s->gd_cloud_summary = data.summary;
            s->gd_cloud_has_trophies = data.summary.total > 0;
            s->gd_cloud_has_boards = data.summary.boards > 0;
        }
    }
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

    int cloud_rows = (s->gd_cloud_has_trophies ? 1 : 0) +
                     (s->gd_cloud_has_boards ? 1 : 0);
    int total_rows = 1 + cloud_rows;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        s->gd_cloud_cursor = (s->gd_cloud_cursor + total_rows - 1) % total_rows;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        s->gd_cloud_cursor = (s->gd_cloud_cursor + 1) % total_rows;
        shell_ui_tone_play(s, SHELL_TONE_MOVE);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) &&
        s->gd_cloud_cursor == 0) {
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
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        int row = s->gd_cloud_cursor;
        if (row == 1 && s->gd_cloud_has_trophies) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_switch_screen(s, SCREEN_TROPHIES);
            return;
        }
        if (s->gd_cloud_has_trophies)
            row--;
        if (row == 1 && s->gd_cloud_has_boards) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            shell_switch_screen(s, SCREEN_LEADERBOARD);
            return;
        }
    }

    /* Y: toggle favourite (S35). */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH))
        library_favorite_toggle(s, s->selected_game_index);

    /* B: back to Home. If a game is running, tell init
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
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
}

/* ── Draw ──────────────────────────────────────────────────────────────── */

static void
draw_wrapped_text(const char *text, float x, float y, float max_w,
                  float line_h, float scale, float max_y,
                  float r, float g, float b, float a)
{
    if (!text || !text[0])
        return;
    char line[512];
    size_t line_len = 0;
    float cy = y;
    const char *p = text;

    while (*p && cy + line_h <= max_y) {
        while (*p == ' ')
            p++;
        const char *word = p;
        while (*p && *p != ' ' && *p != '\n')
            p++;
        size_t wlen = (size_t)(p - word);

        char candidate[512];
        size_t cand_len = line_len;
        if (cand_len > 0) {
            if (cand_len + 1 >= sizeof(candidate))
                cand_len = sizeof(candidate) - 2;
            memcpy(candidate, line, cand_len);
            candidate[cand_len++] = ' ';
        }
        size_t copy_w = wlen;
        if (cand_len + copy_w >= sizeof(candidate))
            copy_w = sizeof(candidate) - 1 - cand_len;
        memcpy(candidate + cand_len, word, copy_w);
        cand_len += copy_w;
        candidate[cand_len] = '\0';

        if (line_len > 0 && render_text_width(candidate, scale) > max_w) {
            line[line_len] = '\0';
            render_draw_text_clipped(line, x, cy, scale, max_w,
                                     r, g, b, a);
            cy += line_h;
            line_len = 0;
            if (cy + line_h > max_y)
                break;
            copy_w = wlen;
            if (copy_w >= sizeof(line) - 1)
                copy_w = sizeof(line) - 2;
            memcpy(line, word, copy_w);
            line_len = copy_w;
            line[line_len] = '\0';
        } else {
            memcpy(line, candidate, cand_len);
            line_len = cand_len;
            line[line_len] = '\0';
        }

        if (*p == '\n') {
            render_draw_text_clipped(line, x, cy, scale, max_w, r, g, b, a);
            cy += line_h;
            line_len = 0;
            p++;
        }
    }
    if (line_len > 0 && cy + line_h <= max_y + 1.0f)
        render_draw_text_clipped(line, x, cy, scale, max_w, r, g, b, a);
}

void
screen_game_detail_draw(struct playos_shell *s)
{
    int w = s->output_width;
    int h = s->output_height;
    const struct shell_theme *t = shell_theme_get();
    int idx = s->selected_game_index;
    const char *name = s->game_names[idx];
    const char *version = s->game_versions[idx];
    const char *desc = s->game_descriptions[idx];
    float fw = (float)w;
    float fh = (float)h;
    float ar, ag, ab;
    ui_rect safe;
    float radius = fh * UI_CARD_RADIUS_FRAC;

    if (fw <= 0.0f || fh <= 0.0f)
        return;

    shell_accent_rgb(SHELL_THEME_SLOT_GAMES, &ar, &ag, &ab);
    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);

    if (!name[0])
        name = s->game_ids[idx];

    /* ── Hero card ────────────────────────────────────────────────────── */
    float hero_y = safe.y + fh * 0.010f;
    float hero_h = fh * 0.335f;
    float pad = hero_h * 0.085f;
    ui_glass_panel(safe.x, hero_y, safe.w, hero_h, radius, true, 1.0f);

    float icon = hero_h * 0.62f;
    float ix = safe.x + pad;
    float iy = hero_y + (hero_h - icon) * 0.5f;
    if (!screen_library_draw_icon(s, idx, ix, iy, icon, 1.0f)) {
        render_draw_rect_rounded(ix, iy, icon, icon, radius * 0.6f,
                                 ui_lerpf(t->bg_r, ar, 0.35f),
                                 ui_lerpf(t->bg_g, ag, 0.35f),
                                 ui_lerpf(t->bg_b, ab, 0.35f), 0.95f);
        render_draw_text("?", ix + icon * 0.38f, iy + icon * 0.30f,
                         icon / 62.0f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
    }

    float text_x = ix + icon + pad;
    float text_w = safe.x + safe.w - text_x - pad;
    float title_scale = ui_font_scale(fh, UI_FONT_DISPLAY_FRAC);
    float title_px = (float)render_font_size(title_scale);
    float title_y = hero_y + hero_h * 0.16f;

    render_draw_text_bold_clipped(name, text_x, title_y, title_scale,
                                  text_w, t->text_r, t->text_g, t->text_b,
                                  1.0f);
    render_draw_rect_rounded(text_x, title_y + title_px * 1.22f,
                             fw * 0.055f, fh * 0.0045f, fh * 0.0022f,
                             ar, ag, ab, 0.90f);

    /* Chips: version, size, favourite. */
    float chip_y = title_y + title_px * 1.50f;
    float chip_scale = ui_font_scale(fh, UI_FONT_META_FRAC);
    float chip_x = text_x;
    if (version[0]) {
        char ver[128];
        snprintf(ver, sizeof(ver), "v%s", version);
        ui_chip_draw(ver, chip_x, chip_y, chip_scale, ar, ag, ab, 0.95f);
        chip_x += render_text_width(ver, chip_scale) +
                  (float)render_font_size(chip_scale) * 1.25f;
    }
    {
        char size_text[32];
        format_size(s->game_size_bytes, size_text, sizeof(size_text));
        if (strcmp(size_text, "--") != 0) {
            ui_chip_draw(size_text, chip_x, chip_y, chip_scale,
                         t->text_r, t->text_g, t->text_b, 0.85f);
            chip_x += render_text_width(size_text, chip_scale) +
                      (float)render_font_size(chip_scale) * 1.25f;
        }
    }
    if (chip_x + fw * 0.14f < safe.x + safe.w - pad) {
        const char *fav = library_is_favorite(s, idx) ? "Favorite" : "Not favorite";
        ui_chip_draw(fav, chip_x, chip_y, chip_scale,
                     ar * 0.5f + t->text_r * 0.5f,
                     ag * 0.5f + t->text_g * 0.5f,
                     ab * 0.5f + t->text_b * 0.5f, 0.80f);
    }

    /* ── Description panel ────────────────────────────────────────────── */
    int cloud_rows = (s->gd_cloud_has_trophies ? 1 : 0) +
                     (s->gd_cloud_has_boards ? 1 : 0);
    float desc_y = hero_y + hero_h + fh * 0.022f;
    float desc_h = fh * (cloud_rows ? 0.21f : 0.285f);
    ui_glass_panel(safe.x, desc_y, safe.w, desc_h, radius, false, 0.85f);

    if (!desc[0])
        desc = "No description available.";
    float body_scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
    float body_px = (float)render_font_size(body_scale);
    float dpad = desc_h * 0.09f;
    float desc_text_w = safe.w - dpad * 2.0f;
    float desc_text_y = desc_y + dpad;
    render_begin_scissor((int)(safe.x + dpad), (int)desc_text_y,
                         (int)desc_text_w,
                         (int)(desc_h - dpad * 1.4f));
    draw_wrapped_text(desc, safe.x + dpad, desc_text_y, desc_text_w,
                      body_px * 1.35f, body_scale,
                      desc_y + desc_h - dpad * 0.5f,
                      t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_end_scissor();

    /* ── Cloud actions panel (S113): only when the manifest defines them ── */
    float cloud_y = desc_y + desc_h + fh * 0.018f;
    float cloud_h = 0.0f;
    if (cloud_rows > 0) {
        cloud_h = fh * 0.135f;
        ui_glass_panel(safe.x, cloud_y, safe.w, cloud_h, radius, false, 0.82f);
        float pad = cloud_h * 0.14f;
        float row_h = (cloud_h - pad * 1.2f) / (float)cloud_rows;
        for (int r = 0; r < cloud_rows; r++) {
            int is_trophy = s->gd_cloud_has_trophies && r == 0;
            int focused = (s->gd_cloud_cursor == r + 1);
            float ry = cloud_y + pad * 0.6f + (float)r * row_h;
            float scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
            float px = (float)render_font_size(scale);
            char value[128];
            if (is_trophy) {
                snprintf(value, sizeof(value), "%d/%d unlocked - %d pts",
                         s->gd_cloud_summary.unlocked,
                         s->gd_cloud_summary.total,
                         s->gd_cloud_summary.points);
            } else if (s->gd_cloud_summary.has_best) {
                char best[64];
                cloud_format_score(s->gd_cloud_summary.best, NULL,
                                   best, sizeof(best));
                snprintf(value, sizeof(value), "%d boards - best %s",
                         s->gd_cloud_summary.boards, best);
            } else {
                snprintf(value, sizeof(value), "%d boards",
                         s->gd_cloud_summary.boards);
            }
            if (focused) {
                render_draw_rect_rounded(safe.x + pad * 0.5f,
                                         ry - pad * 0.35f,
                                         safe.w - pad, row_h + pad * 0.2f,
                                         radius * 0.6f,
                                         ar, ag, ab, 0.18f);
                render_draw_rect_rounded_lines(safe.x + pad * 0.5f,
                                               ry - pad * 0.35f,
                                               safe.w - pad, row_h + pad * 0.2f,
                                               radius * 0.6f, 1.5f,
                                               ar, ag, ab, 0.95f);
            }
            render_draw_text(is_trophy ? "Trophies" : "Leaderboards",
                             safe.x + pad, ry, scale,
                             t->text_r, t->text_g, t->text_b, 1.0f);
            float vw = render_text_width(value, scale);
            render_draw_text(value, safe.x + safe.w - pad - vw, ry,
                             scale * 0.86f,
                             focused ? ar : t->dim_r,
                             focused ? ag : t->dim_g,
                             focused ? ab : t->dim_b, 0.98f);
            (void)px;
        }
    }

    /* ── Stats panel ──────────────────────────────────────────────────── */
    float stats_y = cloud_y + (cloud_rows > 0 ? cloud_h + fh * 0.018f : 0.0f);
    float stats_h = safe.y + safe.h - stats_y;
    if (stats_h < fh * 0.08f)
        stats_h = fh * 0.08f;
    ui_glass_panel(safe.x, stats_y, safe.w, stats_h, radius, false, 0.78f);

    {
        char played[48], last[48], size_text[32];
        const char *labels[3] = { "Played", "Last played", "Size" };
        const char *values[3];
        float meta_scale = ui_font_scale(fh, UI_FONT_META_FRAC);
        float val_scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
        float col_w = safe.w / 3.0f;
        float lpad = dpad;

        shell_playtime_format_played(s->game_played_seconds,
                                     played, sizeof(played));
        shell_playtime_format_last(s->game_last_epoch, last, sizeof(last));
        format_size(s->game_size_bytes, size_text, sizeof(size_text));
        values[0] = played;
        values[1] = last;
        values[2] = size_text;

        for (int i = 0; i < 3; i++) {
            float cx = safe.x + (float)i * col_w + lpad;
            float maxw = col_w - lpad * 1.4f;
            float ly = stats_y + stats_h * 0.21f;
            float vy = stats_y + stats_h * 0.48f;
            render_draw_text(labels[i], cx, ly, meta_scale,
                             t->dim_r, t->dim_g, t->dim_b, 0.85f);
            render_draw_text_clipped(values[i], cx, vy, val_scale, maxw,
                                     t->text_r, t->text_g, t->text_b, 0.98f);
        }
    }

    /* ── Bottom hint bar ──────────────────────────────────────────────── */
    struct ui_hint hints[3];
    int hn = 0;
    hints[hn++] = (struct ui_hint){ "A",
        cloud_rows > 0 ? "Select" : "Launch" };
    hints[hn++] = (struct ui_hint){ "Y",
        library_is_favorite(s, idx) ? "Unfavorite" : "Favorite" };
    hints[hn++] = (struct ui_hint){ "B", "Back to Games" };
    ui_hint_bar_draw(s, hints, hn);
}

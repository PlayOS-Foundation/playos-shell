/**
 * screen_gallery.c — screenshot gallery (Sprint 38)
 *
 * Rail-less panel opened from System → Screenshots. Newest-first 3×2 pages,
 * one full-size texture for the viewer, six thumbnail slots, confirmed delete.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "ui_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "gallery_scan.h"

#include "raylib.h"
#include "playos/playos_logging.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define GALLERY_MAX      512
#define GALLERY_PER_PAGE 6

static char g_gallery_dir[360] = "/data/screenshots";

static struct {
    struct gallery_entry entries[GALLERY_MAX];
    int  count;
    int  cursor;
    int  truncated;
    int  confirm;
    int  viewing;

    Texture2D thumb[GALLERY_PER_PAGE];
    bool      thumb_ok[GALLERY_PER_PAGE];
    int       thumb_page;      /* -1 = empty */

    Texture2D full;
    bool      full_ok;
    int       full_index;
} g;

static void
gallery_path(const char *name, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s/%s", g_gallery_dir, name);
}

static void
unload_thumbs(void)
{
    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        if (g.thumb_ok[i])
            UnloadTexture(g.thumb[i]);
        g.thumb_ok[i] = false;
    }
    g.thumb_page = -1;
}

static void
load_page(void)
{
    int page = gallery_page_for(g.cursor);

    if (page == g.thumb_page)
        return;
    unload_thumbs();

    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        int idx = page * GALLERY_PER_PAGE + i;
        if (idx >= g.count)
            break;

        char path[320];
        gallery_path(g.entries[idx].name, path, sizeof(path));
        g.thumb[i] = LoadTexture(path);
        g.thumb_ok[i] = IsTextureValid(g.thumb[i]);
    }
    g.thumb_page = page;
}

static void
unload_full(void)
{
    if (g.full_ok)
        UnloadTexture(g.full);
    g.full_ok = false;
    g.full_index = -1;
}

static void
load_full(int index)
{
    if (index < 0 || index >= g.count)
        return;
    if (g.full_ok && g.full_index == index)
        return;

    unload_full();
    char path[320];
    gallery_path(g.entries[index].name, path, sizeof(path));
    g.full = LoadTexture(path);
    g.full_ok = IsTextureValid(g.full);
    g.full_index = index;
}

static void
rescan(void)
{
    g.count = gallery_scan(g_gallery_dir, g.entries, GALLERY_MAX, &g.truncated);
    if (g.count < 0)
        g.count = 0;
    g.cursor = gallery_clamp(g.cursor, g.count);
    unload_thumbs();
    if (g.count > 0)
        load_page();
}

void
screen_gallery_enter(struct playos_shell *s)
{
    if (shell_profile_subdir(s, "screenshots", g_gallery_dir,
                             sizeof(g_gallery_dir)) != 0)
        snprintf(g_gallery_dir, sizeof(g_gallery_dir), "/data/screenshots");

    unload_thumbs();
    unload_full();
    memset(&g, 0, sizeof(g));
    g.thumb_page = -1;
    g.full_index = -1;

    rescan();
    g.cursor = 0;
    if (g.count > 0)
        load_page();

    PLAYOS_LOG_I("gallery", "opened: %d screenshot(s)%s", g.count,
                 g.truncated ? " (truncated)" : "");
}

void
screen_gallery_update(struct playos_shell *s)
{
    if (s->is_suspended)
        return;

    if (g.confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            char path[320];
            gallery_path(g.entries[g.cursor].name, path, sizeof(path));
            if (unlink(path) == 0) {
                shell_toast_push(s, "Screenshot deleted", 3.0);
                g.confirm = 0;
                rescan();
            } else {
                shell_toast_push(s, "Delete failed", 3.0);
                g.confirm = 0;
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.confirm = 0;
        }
        return;
    }

    if (g.viewing) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) &&
            g.cursor > 0) {
            g.cursor--;
            load_full(g.cursor);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) &&
            g.cursor + 1 < g.count) {
            g.cursor++;
            load_full(g.cursor);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.viewing = 0;
            unload_full();
            load_page();
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        unload_thumbs();
        unload_full();
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    if (g.count <= 0)
        return;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        g.cursor = gallery_clamp(g.cursor - 1, g.count);
        load_page();
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        g.cursor = gallery_clamp(g.cursor + 1, g.count);
        load_page();
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        g.cursor = gallery_clamp(g.cursor - 3, g.count);
        load_page();
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        g.cursor = gallery_clamp(g.cursor + 3, g.count);
        load_page();
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        if (gallery_page_for(g.cursor) > 0)
            g.cursor = (gallery_page_for(g.cursor) - 1) * GALLERY_PER_PAGE;
        load_page();
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        int pages = gallery_page_count(g.count);
        int page = gallery_page_for(g.cursor);
        if (page + 1 < pages)
            g.cursor = (page + 1) * GALLERY_PER_PAGE;
        load_page();
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        g.viewing = 1;
        load_full(g.cursor);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH))
        g.confirm = 1;
}

static void
draw_grid(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float margin = w * 0.06f;
    float cell_w = w * 0.26f;
    float cell_h = cell_w * 9.0f / 16.0f;
    float gap_x = (w - margin * 2.0f - cell_w * 3.0f) * 0.5f;
    float gap_y = h * 0.035f;
    float top = h * 0.21f;
    int page = gallery_page_for(g.cursor);
    char page_text[64];
    float safe_y = layout_top_inset(h, s->status_bar_mode)
                   + h * UI_CONTENT_PAD_FRAC;
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);

    ui_header_draw(s, "Screenshots", NULL);

    snprintf(page_text, sizeof(page_text), "Page %d/%d%s", page + 1,
             gallery_page_count(g.count), g.truncated ? "  (newest 512)" : "");
    render_draw_text(page_text, w - margin -
                     render_text_width(page_text, meta_scale),
                     safe_y, meta_scale,
                     t->dim_r, t->dim_g, t->dim_b, 0.95f);

    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        int idx = page * GALLERY_PER_PAGE + i;
        if (idx >= g.count)
            break;

        int col = i % 3;
        int row = i / 3;
        float x = margin + (float)col * (cell_w + gap_x);
        float y = top + (float)row * (cell_h + gap_y);
        bool focused = (idx == g.cursor);

        render_draw_rect(x - 2.0f, y - 2.0f, cell_w + 4.0f, cell_h + 4.0f,
                         t->dim_r, t->dim_g, t->dim_b, 0.35f);

        if (g.thumb_ok[i]) {
            DrawTexturePro(g.thumb[i],
                           (Rectangle){ 0, 0, (float)g.thumb[i].width,
                                        (float)g.thumb[i].height },
                           (Rectangle){ x, y, cell_w, cell_h },
                           (Vector2){ 0, 0 }, 0.0f, WHITE);
        } else {
            render_draw_rect(x, y, cell_w, cell_h, 0.10f, 0.12f, 0.18f, 1.0f);
            render_draw_text("?", x + cell_w * 0.45f, y + cell_h * 0.35f,
                             base * 0.8f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }

        if (focused) {
            float ar, ag, ab;
            media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &ar, &ag, &ab);
            render_draw_rect_rounded_lines(x - 3.0f, y - 3.0f,
                                           cell_w + 6.0f, cell_h + 6.0f,
                                           h * UI_CARD_RADIUS_FRAC * 0.5f,
                                           3.0f, ar, ag, ab, 1.0f);
            ui_focus_halo(x - 3.0f, y - 3.0f, cell_w + 6.0f, cell_h + 6.0f,
                          h * UI_CARD_RADIUS_FRAC * 0.5f, 0.55f);
        }
    }
}

static void
draw_viewer(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;

    render_begin_frame(0.0f, 0.0f, 0.0f, 1.0f);

    if (g.full_ok) {
        float sx = w / (float)g.full.width;
        float sy = h / (float)g.full.height;
        float sc = sx < sy ? sx : sy;
        float dw = (float)g.full.width * sc;
        float dh = (float)g.full.height * sc;
        DrawTexturePro(g.full,
                       (Rectangle){ 0, 0, (float)g.full.width,
                                    (float)g.full.height },
                       (Rectangle){ (w - dw) * 0.5f, (h - dh) * 0.5f, dw, dh },
                       (Vector2){ 0, 0 }, 0.0f, WHITE);
    } else {
        shell_draw_empty_state(s, "Cannot load screenshot", "", "B: Back");
    }

    if (g.count > 0)
        render_draw_text(g.entries[g.cursor].name, w * 0.04f, h * 0.04f,
                         base * 0.42f, t->text_r, t->text_g, t->text_b, 0.9f);

    {
        struct ui_hint hints[2] = {
            { "L/R", "Prev / Next" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 2);
    }
    (void)base;
}

static void
draw_confirm(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    char line[192];

    float bw = w * 0.46f, bh = h * 0.28f;
    float bx = (w - bw) * 0.5f, by = (h - bh) * 0.5f;
    float ts = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float tpx = (float)render_font_size(ts);

    ui_glass_modal_backdrop(w, h);
    ui_glass_panel(bx, by, bw, bh, h * UI_CARD_RADIUS_FRAC * 1.8f,
                   true, 1.0f);
    snprintf(line, sizeof(line), "Delete %.60s?", g.entries[g.cursor].name);
    render_draw_text_bold_clipped(line, bx + bw * 0.08f, by + bh * 0.27f,
                                  ts, bw * 0.84f,
                                  t->text_r, t->text_g, t->text_b, 1.0f);
    {
        struct ui_hint hints[2] = {
            { "A", "Delete" }, { "B", "Cancel" }
        };
        ui_hint_row_draw(s, hints, 2, by + bh * 0.60f);
    }
    (void)base;
    (void)tpx;
}

void
screen_gallery_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();

    if (s->output_width <= 0 || s->output_height <= 0)
        return;

    if (g.viewing) {
        draw_viewer(s);
        return;
    }

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    if (g.count <= 0) {
        shell_draw_empty_state(s, "No screenshots yet",
                               "Press the Command button to capture.", "");
    } else {
        draw_grid(s);
    }

    if (!g.confirm) {
        if (g.count <= 0) {
            struct ui_hint hints[1] = { { "B", "Back" } };
            ui_hint_bar_draw(s, hints, 1);
        } else {
            struct ui_hint hints[5] = {
                { "D-PAD", "Move" }, { "L1/R1", "Page" },
                { "A", "View" }, { "Y", "Delete" }, { "B", "Back" }
            };
            ui_hint_bar_draw(s, hints, 5);
        }
    }

    if (g.confirm)
        draw_confirm(s);
}

/**
 * screen_gallery.c — screenshot gallery with albums (Sprint 38 / 61)
 *
 * Rail-less panel opened from System → Screenshots. Newest-first 3×2 pages,
 * one full-size texture for the viewer, six thumbnail slots, confirmed delete.
 * Sprint 61 adds per-profile albums stored as directories under the
 * screenshots root: X opens the Albums menu, START moves a screenshot.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_paths.h"
#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "gallery_scan.h"

#include "raylib.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define GALLERY_MAX        SHELL_GALLERY_MAX
#define GALLERY_PER_PAGE   SHELL_GALLERY_PER_PAGE
#define GALLERY_MAX_ALBUMS SHELL_GALLERY_MAX_ALBUMS

struct gallery_resources {
    Texture2D thumb[GALLERY_PER_PAGE];
    bool      thumb_ok[GALLERY_PER_PAGE];
    int       thumb_page;
    Texture2D full;
    bool      full_ok;
    int       full_index;
};

enum {
    GK_NONE = 0,
    GK_ALBUMS,
    GK_MOVE
};

enum {
    OSK_NONE = 0,
    OSK_CREATE,
    OSK_RENAME,
    OSK_MOVE_CREATE
};

static struct gallery_resources s_res;

static void
show_message(struct playos_shell *s, const char *msg, double secs)
{
    snprintf(s->gallery.message, sizeof(s->gallery.message), "%s", msg ? msg : "");
    s->gallery.message_until = s->elapsed_time + secs;
}

static void
entry_path(const struct playos_shell *s, const struct gallery_entry *e,
           char *out, size_t out_sz)
{
    if (e->album[0])
        snprintf(out, out_sz, "%s/%s/%s", s->gallery.dir, e->album, e->name);
    else
        snprintf(out, out_sz, "%s/%s", s->gallery.dir, e->name);
}

static void
unload_thumbs(void)
{
    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        if (s_res.thumb_ok[i])
            UnloadTexture(s_res.thumb[i]);
        s_res.thumb_ok[i] = false;
    }
    s_res.thumb_page = -1;
}

static void
load_page(struct playos_shell *s)
{
    int page = gallery_page_for(s->gallery.cursor);

    if (page == s_res.thumb_page)
        return;
    unload_thumbs();

    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        int idx = page * GALLERY_PER_PAGE + i;
        if (idx >= s->gallery.count)
            break;

        char path[512];
        entry_path(s, &s->gallery.entries[idx], path, sizeof(path));
        s_res.thumb[i] = LoadTexture(path);
        s_res.thumb_ok[i] = IsTextureValid(s_res.thumb[i]);
    }
    s_res.thumb_page = page;
}

static void
unload_full(void)
{
    if (s_res.full_ok)
        UnloadTexture(s_res.full);
    s_res.full_ok = false;
    s_res.full_index = -1;
}

static void
load_full(struct playos_shell *s, int index)
{
    if (index < 0 || index >= s->gallery.count)
        return;
    if (s_res.full_ok && s_res.full_index == index)
        return;

    unload_full();
    char path[512];
    entry_path(s, &s->gallery.entries[index], path, sizeof(path));
    s_res.full = LoadTexture(path);
    s_res.full_ok = IsTextureValid(s_res.full);
    s_res.full_index = index;
}

static void
refresh_albums(struct playos_shell *s)
{
    s->gallery.album_count = gallery_list_albums(s->gallery.dir, s->gallery.albums,
                                        GALLERY_MAX_ALBUMS);
    if (s->gallery.scope[0]) {
        int found = 0;
        for (int i = 0; i < s->gallery.album_count; i++)
            if (strcmp(s->gallery.albums[i], s->gallery.scope) == 0)
                found = 1;
        if (!found)
            s->gallery.scope[0] = '\0';
    }
}

static void
rescan(struct playos_shell *s)
{
    if (s->gallery.scope[0])
        s->gallery.count = gallery_scan_album(s->gallery.dir, s->gallery.scope, s->gallery.entries,
                                     GALLERY_MAX, &s->gallery.truncated);
    else
        s->gallery.count = gallery_scan(s->gallery.dir, s->gallery.entries, GALLERY_MAX,
                               &s->gallery.truncated);
    if (s->gallery.count < 0)
        s->gallery.count = 0;
    s->gallery.cursor = gallery_clamp(s->gallery.cursor, s->gallery.count);
    unload_thumbs();
    if (s->gallery.count > 0)
        load_page(s);
}

static void
name_trim(const char *in, char *out, size_t out_sz)
{
    const char *s = in;
    const char *e;
    size_t n;

    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' ||
                     e[-1] == '\r' || e[-1] == '\n'))
        e--;
    n = (size_t)(e - s);
    if (n >= out_sz)
        n = out_sz - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

static int
move_entry_to(struct playos_shell *s, const struct gallery_entry *e,
              const char *dest_album)
{
    char src[512], dst[512];
    struct stat st;

    if (strcmp(e->album, dest_album) == 0)
        return 1;

    entry_path(s, e, src, sizeof(src));
    if (dest_album[0])
        snprintf(dst, sizeof(dst), "%s/%s/%s", s->gallery.dir,
                 dest_album, e->name);
    else
        snprintf(dst, sizeof(dst), "%s/%s", s->gallery.dir, e->name);

    if (stat(dst, &st) == 0) {
        show_message(s, "Move failed: name already exists", 3.0);
        return 0;
    }
    if (rename(src, dst) != 0) {
        show_message(s, "Move failed", 3.0);
        return 0;
    }
    rescan(s);
    return 1;
}

static void
open_osk(struct playos_shell *s, int purpose, int then_move)
{
    PlayOSTextRequest req;
    const char *prompt = "Album name";

    if (!playos_input_text_supported()) {
        show_message(s, "On-screen keyboard unavailable", 3.0);
        return;
    }
    switch (purpose) {
    case OSK_RENAME: prompt = "Rename album"; break;
    case OSK_CREATE:
    case OSK_MOVE_CREATE:
    default: prompt = "Album name"; break;
    }

    s->gallery.osk_text[0] = '\0';
    s->gallery.osk_open = 1;
    s->gallery.osk_purpose = purpose;
    s->gallery.osk_then_move = then_move;
    memset(&req, 0, sizeof(req));
    req.prompt = prompt;
    req.max_len = GALLERY_ALBUM_MAX_LEN;
    req.masked = 0;
    if (playos_input_request_text(&req) != 0) {
        s->gallery.osk_open = 0;
        s->gallery.osk_purpose = OSK_NONE;
        show_message(s, "On-screen keyboard unavailable", 3.0);
    }
}

static int
album_dir_exists(const struct playos_shell *s, const char *name)
{
    char path[512];
    struct stat st;
    snprintf(path, sizeof(path), "%s/%s", s->gallery.dir, name);
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void
osk_committed(struct playos_shell *s, const char *raw)
{
    char name[GALLERY_ALBUM_NAME_MAX];
    char path[512];

    name_trim(raw, name, sizeof(name));
    if (!gallery_album_name_valid(name)) {
        show_message(s, "Album name must be 1-32 characters", 3.0);
        return;
    }

    if (s->gallery.osk_purpose == OSK_CREATE || s->gallery.osk_purpose == OSK_MOVE_CREATE) {
        if (album_dir_exists(s, name)) {
            show_message(s, "Album already exists", 3.0);
            return;
        }
        snprintf(path, sizeof(path), "%s/%s", s->gallery.dir, name);
        if (mkdir(path, 0755) != 0) {
            show_message(s, "Could not create album", 3.0);
            return;
        }
        refresh_albums(s);
        if (s->gallery.osk_purpose == OSK_MOVE_CREATE && s->gallery.osk_then_move &&
            s->gallery.count > 0) {
            struct gallery_entry e = s->gallery.entries[s->gallery.cursor];
            if (move_entry_to(s, &e, name))
                show_message(s, "Moved to new album", 3.0);
        } else {
            snprintf(s->gallery.scope, sizeof(s->gallery.scope), "%s", name);
            s->gallery.cursor = 0;
            rescan(s);
            show_message(s, "Album created", 3.0);
        }
        s->gallery.modal = GK_NONE;
        return;
    }

    if (s->gallery.osk_purpose == OSK_RENAME && s->gallery.album_target[0]) {
        char oldpath[512], newpath[512];
        struct stat st;
        if (strcmp(name, s->gallery.album_target) == 0)
            return;
        if (album_dir_exists(s, name)) {
            show_message(s, "Album already exists", 3.0);
            return;
        }
        snprintf(oldpath, sizeof(oldpath), "%s/%s", s->gallery.dir,
                 s->gallery.album_target);
        snprintf(newpath, sizeof(newpath), "%s/%s", s->gallery.dir, name);
        if (stat(newpath, &st) == 0 || rename(oldpath, newpath) != 0) {
            show_message(s, "Rename failed", 3.0);
            return;
        }
        if (strcmp(s->gallery.scope, s->gallery.album_target) == 0)
            snprintf(s->gallery.scope, sizeof(s->gallery.scope), "%s", name);
        refresh_albums(s);
        rescan(s);
        show_message(s, "Album renamed", 3.0);
    }
}

static void
delete_album(struct playos_shell *s, const char *name)
{
    struct gallery_entry entries[GALLERY_MAX];
    int trunc = 0;
    int n = gallery_scan_album(s->gallery.dir, name, entries, GALLERY_MAX,
                               &trunc);
    char dir[512];

    if (n < 0) {
        show_message(s, "Delete failed", 3.0);
        return;
    }
    for (int i = 0; i < n; i++) {
        struct gallery_entry e = entries[i];
        char src[512], dst[512];
        struct stat st;
        entry_path(s, &e, src, sizeof(src));
        snprintf(dst, sizeof(dst), "%s/%s", s->gallery.dir, e.name);
        if (stat(dst, &st) == 0 || rename(src, dst) != 0) {
            show_message(s, "Delete failed", 3.0);
            rescan(s);
            return;
        }
    }
    snprintf(dir, sizeof(dir), "%s/%s", s->gallery.dir, name);
    if (rmdir(dir) != 0) {
        show_message(s, "Delete failed", 3.0);
        rescan(s);
        return;
    }
    if (strcmp(s->gallery.scope, name) == 0)
        s->gallery.scope[0] = '\0';
    refresh_albums(s);
    rescan(s);
    show_message(s, "Album deleted", 3.0);
}

static void
open_move_modal(struct playos_shell *s)
{
    if (s->gallery.count <= 0)
        return;
    s->gallery.modal = GK_MOVE;
    s->gallery.move_cursor = 0;
    (void)s;
}

void
screen_gallery_enter(struct playos_shell *s)
{
    unload_thumbs();
    unload_full();
    memset(&s_res, 0, sizeof(s_res));
    s_res.thumb_page = -1;
    s_res.full_index = -1;

    shell_gallery_state_reset(&s->gallery);
    if (shell_profile_subdir(s, "screenshots", s->gallery.dir,
                             sizeof(s->gallery.dir)) != 0)
        (void)shell_data_path(s->gallery.dir, sizeof(s->gallery.dir),
                              "screenshots");

    refresh_albums(s);
    rescan(s);
    s->gallery.cursor = 0;
    if (s->gallery.count > 0)
        load_page(s);

    PLAYOS_LOG_I("gallery", "opened: %d screenshot(s), %d album(s)%s",
                 s->gallery.count, s->gallery.album_count,
                 s->gallery.truncated ? " (truncated)" : "");
}

static void
gallery_handle_osk(struct playos_shell *s)
{
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(s->gallery.osk_text, sizeof(s->gallery.osk_text), "%.*s",
                     (int)sizeof(s->gallery.osk_text) - 1, ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            s->gallery.osk_open = 0;
            snprintf(s->gallery.osk_text, sizeof(s->gallery.osk_text), "%.*s",
                     (int)sizeof(s->gallery.osk_text) - 1, ev.text);
            osk_committed(s, s->gallery.osk_text);
            s->gallery.osk_purpose = OSK_NONE;
            s->gallery.osk_then_move = 0;
        } else {
            s->gallery.osk_open = 0;
            s->gallery.osk_purpose = OSK_NONE;
            s->gallery.osk_then_move = 0;
        }
    }
}

void
screen_gallery_update(struct playos_shell *s)
{
    int album_rows;

    if (s->is_suspended)
        return;

    if (s->gallery.osk_open) {
        gallery_handle_osk(s);
        return;
    }

    if (s->gallery.confirm_kind == 1) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            char path[512];
            entry_path(s, &s->gallery.entries[s->gallery.cursor], path, sizeof(path));
            if (unlink(path) == 0) {
                show_message(s, "Screenshot deleted", 3.0);
                s->gallery.confirm_kind = 0;
                rescan(s);
            } else {
                show_message(s, "Delete failed", 3.0);
                s->gallery.confirm_kind = 0;
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->gallery.confirm_kind = 0;
        }
        return;
    }

    if (s->gallery.confirm_kind == 2) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            s->gallery.confirm_kind = 0;
            delete_album(s, s->gallery.album_target);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->gallery.confirm_kind = 0;
        }
        return;
    }

    if (s->gallery.modal == GK_ALBUMS) {
        album_rows = s->gallery.album_count + 2;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            s->gallery.album_cursor > 0)
            s->gallery.album_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 s->gallery.album_cursor + 1 < album_rows)
            s->gallery.album_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
            s->gallery.modal = GK_NONE;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->gallery.album_cursor == 0) {
                s->gallery.scope[0] = '\0';
                s->gallery.modal = GK_NONE;
                s->gallery.cursor = 0;
                rescan(s);
            } else if (s->gallery.album_cursor <= s->gallery.album_count) {
                snprintf(s->gallery.scope, sizeof(s->gallery.scope), "%s",
                         s->gallery.albums[s->gallery.album_cursor - 1]);
                s->gallery.modal = GK_NONE;
                s->gallery.cursor = 0;
                rescan(s);
            } else {
                open_osk(s, OSK_CREATE, 0);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH) &&
                   s->gallery.album_cursor >= 1 &&
                   s->gallery.album_cursor <= s->gallery.album_count) {
            snprintf(s->gallery.album_target, sizeof(s->gallery.album_target), "%s",
                     s->gallery.albums[s->gallery.album_cursor - 1]);
            open_osk(s, OSK_RENAME, 0);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_START) &&
                   s->gallery.album_cursor >= 1 &&
                   s->gallery.album_cursor <= s->gallery.album_count) {
            snprintf(s->gallery.album_target, sizeof(s->gallery.album_target), "%s",
                     s->gallery.albums[s->gallery.album_cursor - 1]);
            s->gallery.confirm_kind = 2;
        }
        return;
    }

    if (s->gallery.modal == GK_MOVE) {
        int has_remove = s->gallery.count > 0 && s->gallery.entries[s->gallery.cursor].album[0] != '\0';
        int rows = s->gallery.album_count + 1 + (has_remove ? 1 : 0);
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            s->gallery.move_cursor > 0)
            s->gallery.move_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 s->gallery.move_cursor + 1 < rows)
            s->gallery.move_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
            s->gallery.modal = GK_NONE;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH) &&
                 s->gallery.count > 0) {
            struct gallery_entry e = s->gallery.entries[s->gallery.cursor];
            int row = s->gallery.move_cursor;
            if (has_remove) {
                if (row == 0) {
                    if (move_entry_to(s, &e, ""))
                        show_message(s, "Removed from album", 3.0);
                    s->gallery.modal = GK_NONE;
                    return;
                }
                row--;
            }
            if (row < s->gallery.album_count) {
                const char *dest = s->gallery.albums[row];
                if (move_entry_to(s, &e, dest)) {
                    char msg[96];
                    snprintf(msg, sizeof(msg), "Moved to %.60s", dest);
                    show_message(s, msg, 3.0);
                }
                s->gallery.modal = GK_NONE;
            } else {
                open_osk(s, OSK_MOVE_CREATE, 1);
            }
        }
        return;
    }

    if (s->gallery.viewing) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) &&
            s->gallery.cursor > 0) {
            s->gallery.cursor--;
            load_full(s, s->gallery.cursor);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) &&
            s->gallery.cursor + 1 < s->gallery.count) {
            s->gallery.cursor++;
            load_full(s, s->gallery.cursor);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->gallery.viewing = 0;
            unload_full();
            load_page(s);
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        enum playos_screen back = (s->previous_screen == SCREEN_MEDIA)
                                ? SCREEN_MEDIA : SCREEN_HOME;
        unload_thumbs();
        unload_full();
        shell_switch_screen(s, back);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        s->gallery.modal = GK_ALBUMS;
        s->gallery.album_cursor = 0;
        if (s->gallery.scope[0]) {
            for (int i = 0; i < s->gallery.album_count; i++)
                if (strcmp(s->gallery.albums[i], s->gallery.scope) == 0)
                    s->gallery.album_cursor = i + 1;
        }
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_START) && s->gallery.count > 0) {
        open_move_modal(s);
        return;
    }

    if (s->gallery.count <= 0)
        return;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT)) {
        s->gallery.cursor = gallery_clamp(s->gallery.cursor - 1, s->gallery.count);
        load_page(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT)) {
        s->gallery.cursor = gallery_clamp(s->gallery.cursor + 1, s->gallery.count);
        load_page(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
        s->gallery.cursor = gallery_clamp(s->gallery.cursor - 3, s->gallery.count);
        load_page(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
        s->gallery.cursor = gallery_clamp(s->gallery.cursor + 3, s->gallery.count);
        load_page(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
        if (gallery_page_for(s->gallery.cursor) > 0)
            s->gallery.cursor = (gallery_page_for(s->gallery.cursor) - 1) * GALLERY_PER_PAGE;
        load_page(s);
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
        int pages = gallery_page_count(s->gallery.count);
        int page = gallery_page_for(s->gallery.cursor);
        if (page + 1 < pages)
            s->gallery.cursor = (page + 1) * GALLERY_PER_PAGE;
        load_page(s);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        s->gallery.viewing = 1;
        load_full(s, s->gallery.cursor);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH))
        s->gallery.confirm_kind = 1;
}

/* ── Drawing ───────────────────────────────────────────────────────────── */

static void
draw_grid(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float margin = w * 0.055f;
    float gap_x = w * 0.025f;
    float cell_w = (w - margin * 2.0f - gap_x * 2.0f) / 3.0f;
    float cell_h = cell_w * 9.0f / 16.0f;
    float gap_y = h * 0.030f;
    float top = h * 0.21f;
    float footer_bottom = h - (layout_top_inset(h, s->status_bar_mode)
                               + h * UI_CONTENT_PAD_FRAC);
    float grid_h = cell_h * 2.0f + gap_y;
    int page = gallery_page_for(s->gallery.cursor);
    char page_text[64];
    float safe_y = layout_top_inset(h, s->status_bar_mode)
                   + h * UI_CONTENT_PAD_FRAC;
    float meta_scale = ui_font_scale(h, UI_FONT_META_FRAC);

    if (footer_bottom > top + grid_h)
        top += (footer_bottom - (top + grid_h)) * 0.35f;
    snprintf(page_text, sizeof(page_text), "Page %d/%d%s", page + 1,
             gallery_page_count(s->gallery.count), s->gallery.truncated ? "  (newest 512)" : "");
    render_draw_text(page_text, w - margin -
                     render_text_width(page_text, meta_scale),
                     safe_y, meta_scale,
                     t->dim_r, t->dim_g, t->dim_b, 0.95f);

    for (int i = 0; i < GALLERY_PER_PAGE; i++) {
        int idx = page * GALLERY_PER_PAGE + i;
        if (idx >= s->gallery.count)
            break;

        int col = i % 3;
        int row = i / 3;
        float x = margin + (float)col * (cell_w + gap_x);
        float y = top + (float)row * (cell_h + gap_y);
        bool focused = (idx == s->gallery.cursor);

        render_draw_rect(x - 2.0f, y - 2.0f, cell_w + 4.0f, cell_h + 4.0f,
                         t->dim_r, t->dim_g, t->dim_b, 0.35f);

        if (s_res.thumb_ok[i]) {
            DrawTexturePro(s_res.thumb[i],
                           (Rectangle){ 0, 0, (float)s_res.thumb[i].width,
                                        (float)s_res.thumb[i].height },
                           (Rectangle){ x, y, cell_w, cell_h },
                           (Vector2){ 0, 0 }, 0.0f, WHITE);
        } else {
            render_draw_rect(x, y, cell_w, cell_h,
                             SHELL_COLOR_SURFACE_R, SHELL_COLOR_SURFACE_G,
                             SHELL_COLOR_SURFACE_B, 1.0f);
            render_draw_text("?", x + cell_w * 0.45f, y + cell_h * 0.35f,
                             meta_scale * 1.5f, t->dim_r, t->dim_g, t->dim_b,
                             1.0f);
        }

        if (!s->gallery.scope[0] && s->gallery.entries[idx].album[0]) {
            const char *badge = s->gallery.entries[idx].album;
            float bs = ui_font_scale(h, UI_FONT_META_FRAC) * 0.78f;
            float bpx = (float)render_font_size(bs);
            float bw = render_text_width(badge, bs) + bpx * 0.8f;
            float bh = bpx * 1.55f;
            render_draw_rect_rounded(x + bpx * 0.35f,
                                     y + cell_h - bh - bpx * 0.35f,
                                     bw, bh, bh * 0.5f,
                                     SHELL_COLOR_SCRIM_R, SHELL_COLOR_SCRIM_G,
                                     SHELL_COLOR_SCRIM_B, 0.66f);
            render_draw_text_clipped(badge,
                                     x + bpx * 0.35f + bpx * 0.4f,
                                     y + cell_h - bh - bpx * 0.35f
                                         + (bh - bpx) * 0.42f,
                                     bs, bw - bpx * 0.8f,
                                     t->text_r, t->text_g, t->text_b, 0.95f);
        }

        if (focused) {
            float ar, ag, ab;
            shell_accent_rgb(SHELL_THEME_SLOT_SYSTEM, &ar, &ag, &ab);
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
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float name_scale = ui_font_scale(h, UI_FONT_META_FRAC);

    render_begin_frame(0.0f, 0.0f, 0.0f, 1.0f);

    if (s_res.full_ok) {
        float sx = w / (float)s_res.full.width;
        float sy = h / (float)s_res.full.height;
        float sc = sx < sy ? sx : sy;
        float dw = (float)s_res.full.width * sc;
        float dh = (float)s_res.full.height * sc;
        DrawTexturePro(s_res.full,
                       (Rectangle){ 0, 0, (float)s_res.full.width,
                                    (float)s_res.full.height },
                       (Rectangle){ (w - dw) * 0.5f, (h - dh) * 0.5f, dw, dh },
                       (Vector2){ 0, 0 }, 0.0f, WHITE);
    } else {
        shell_draw_empty_state(s, "Cannot load screenshot", "", "");
    }

    if (s->gallery.count > 0)
        render_draw_text_clipped(s->gallery.entries[s->gallery.cursor].name, w * 0.04f,
                                 h * 0.04f, name_scale, w * 0.72f,
                                 t->text_r, t->text_g, t->text_b, 0.9f);

    {
        struct ui_hint hints[2] = {
            { "L/R", "Prev / Next" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 2);
    }
}

static void
draw_confirm(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    char line[192];
    float bw = w * 0.50f, bh = h * 0.30f;
    float bx = (w - bw) * 0.5f, by = (h - bh) * 0.5f;
    float ts = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float ss = ui_font_scale(h, UI_FONT_BODY_FRAC);

    ui_glass_modal_backdrop(w, h);
    ui_glass_panel(bx, by, bw, bh, h * UI_CARD_RADIUS_FRAC * 1.8f,
                   true, 1.0f);
    if (s->gallery.confirm_kind == 2) {
        snprintf(line, sizeof(line), "Delete album %.60s?", s->gallery.album_target);
        render_draw_text_bold_clipped(line, bx + bw * 0.07f, by + bh * 0.20f,
                                      ts, bw * 0.86f,
                                      t->text_r, t->text_g, t->text_b, 1.0f);
        render_draw_text_clipped(
            "Screenshots in it move back to All Screenshots.",
            bx + bw * 0.07f, by + bh * 0.42f, ss, bw * 0.86f,
            t->dim_r, t->dim_g, t->dim_b, 0.9f);
    } else {
        if (s->gallery.count > 0)
            snprintf(line, sizeof(line), "Delete %.60s?",
                     s->gallery.entries[s->gallery.cursor].name);
        else
            snprintf(line, sizeof(line), "Delete screenshot?");
        render_draw_text_bold_clipped(line, bx + bw * 0.08f, by + bh * 0.32f,
                                      ts, bw * 0.84f,
                                      t->text_r, t->text_g, t->text_b, 1.0f);
    }
    {
        struct ui_hint hints[2] = {
            { "A", "Delete" }, { "B", "Cancel" }
        };
        ui_hint_row_draw(s, hints, 2, by + bh * 0.66f);
    }
}

static void
draw_row_highlight(float x, float y, float w, float h, float hh)
{
    const struct shell_theme *t = shell_theme_get();
    render_draw_rect_rounded(x, y, w, h, hh * UI_CARD_RADIUS_FRAC,
                             t->focus_r, t->focus_g, t->focus_b, 0.24f);
    render_draw_rect_rounded(x, y, hh * 0.08f, h, hh * 0.04f,
                             t->text_r, t->text_g, t->text_b, 0.88f);
}

static void
draw_albums_modal(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float bw = w * 0.52f, bh = h * 0.64f;
    float bx = (w - bw) * 0.5f, by = (h - bh) * 0.5f;
    float ts = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float rs = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float ss = ui_font_scale(h, UI_FONT_META_FRAC);
    int rows = s->gallery.album_count + 2;
    int vis = 6;
    float row_h = h * 0.062f;
    float rh = h * 0.060f;
    float rx = bx + bw * 0.06f;
    float rw = bw * 0.88f;

    ui_glass_modal_backdrop(w, h);
    ui_glass_panel(bx, by, bw, bh, h * UI_CARD_RADIUS_FRAC * 1.8f,
                   true, 1.0f);
    render_draw_text_bold("Albums", bx + bw * 0.06f, by + bh * 0.05f,
                          ts, t->text_r, t->text_g, t->text_b, 1.0f);

    int top_row = s->gallery.album_cursor - vis / 2;
    if (top_row < 0)
        top_row = 0;
    if (top_row + vis > rows)
        top_row = rows - vis;
    if (top_row < 0)
        top_row = 0;

    for (int i = 0; i < vis && top_row + i < rows; i++) {
        int row = top_row + i;
        float ry = by + bh * 0.19f + (float)i * row_h;
        bool sel = (row == s->gallery.album_cursor);
        const char *label;
        const char *sub = "";
        if (row == 0) {
            label = "All Screenshots";
            sub = "Every capture";
        } else if (row <= s->gallery.album_count) {
            label = s->gallery.albums[row - 1];
            sub = strcmp(s->gallery.scope, label) == 0 ? "Current" : "";
        } else {
            label = "Create New Album...";
            sub = "On-screen keyboard";
        }
        if (sel)
            draw_row_highlight(rx, ry, rw, rh, h);
        render_draw_text_bold_clipped(label, rx + h * 0.02f,
                                      ry + (rh - (float)render_font_size(rs)) * 0.28f,
                                      rs, rw * 0.68f,
                                      sel ? t->text_r : t->dim_r,
                                      sel ? t->text_g : t->dim_g,
                                      sel ? t->text_b : t->dim_b, 0.98f);
        if (sub[0]) {
            float sw = render_text_width(sub, ss);
            render_draw_text(sub, rx + rw - sw - h * 0.018f,
                             ry + (rh - (float)render_font_size(ss)) * 0.34f,
                             ss, t->dim_r, t->dim_g, t->dim_b, 0.85f);
        }
    }
    {
        struct ui_hint hints[4] = {
            { "A", "Open" }, { "Y", "Rename" },
            { "START", "Delete" }, { "B", "Close" }
        };
        ui_hint_row_draw(s, hints, 4, by + bh - h * 0.06f);
    }
}

static void
draw_move_modal(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float bw = w * 0.52f, bh = h * 0.58f;
    float bx = (w - bw) * 0.5f, by = (h - bh) * 0.5f;
    float ts = ui_font_scale(h, UI_FONT_HEADER_FRAC);
    float rs = ui_font_scale(h, UI_FONT_BODY_FRAC);
    float ss = ui_font_scale(h, UI_FONT_META_FRAC);
    int has_remove = s->gallery.count > 0 && s->gallery.entries[s->gallery.cursor].album[0] != '\0';
    int rows = s->gallery.album_count + 1 + (has_remove ? 1 : 0);
    int vis = 5;
    float row_h = h * 0.065f;
    float rh = h * 0.060f;
    float rx = bx + bw * 0.06f;
    float rw = bw * 0.88f;

    ui_glass_modal_backdrop(w, h);
    ui_glass_panel(bx, by, bw, bh, h * UI_CARD_RADIUS_FRAC * 1.8f,
                   true, 1.0f);
    render_draw_text_bold("Move to Album", bx + bw * 0.06f, by + bh * 0.06f,
                          ts, t->text_r, t->text_g, t->text_b, 1.0f);
    if (s->gallery.count > 0)
        render_draw_text_clipped(s->gallery.entries[s->gallery.cursor].name,
                                 bx + bw * 0.06f, by + bh * 0.15f,
                                 ss, bw * 0.86f,
                                 t->dim_r, t->dim_g, t->dim_b, 0.85f);

    int top_row = s->gallery.move_cursor - vis / 2;
    if (top_row < 0)
        top_row = 0;
    if (top_row + vis > rows)
        top_row = rows - vis;
    if (top_row < 0)
        top_row = 0;

    for (int i = 0; i < vis && top_row + i < rows; i++) {
        int row = top_row + i;
        float ry = by + bh * 0.25f + (float)i * row_h;
        bool sel = (row == s->gallery.move_cursor);
        const char *label;
        int r = row;
        if (has_remove) {
            if (r == 0) {
                label = "Remove from Album (Unfiled)";
                r = -1;
            } else {
                r--;
            }
        }
        if (r >= 0) {
            if (r < s->gallery.album_count)
                label = s->gallery.albums[r];
            else
                label = "New Album...";
        }
        if (sel)
            draw_row_highlight(rx, ry, rw, rh, h);
        render_draw_text_bold_clipped(label, rx + h * 0.02f,
                                      ry + (rh - (float)render_font_size(rs)) * 0.28f,
                                      rs, rw * 0.90f,
                                      sel ? t->text_r : t->dim_r,
                                      sel ? t->text_g : t->dim_g,
                                      sel ? t->text_b : t->dim_b, 0.98f);
    }
    {
        struct ui_hint hints[2] = {
            { "A", "Move" }, { "B", "Cancel" }
        };
        ui_hint_row_draw(s, hints, 2, by + bh - h * 0.06f);
    }
}

void
screen_gallery_draw(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    if (w <= 0 || h <= 0)
        return;

    if (s->gallery.viewing && !s->gallery.modal && s->gallery.confirm_kind == 0) {
        draw_viewer(s);
        return;
    }

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);
    ui_header_draw(s, "Screenshots", s->gallery.scope[0] ? s->gallery.scope
                                                 : "All Screenshots");

    if (s->gallery.count <= 0) {
        if (s->gallery.scope[0]) {
            shell_draw_empty_state(s, "No screenshots in this album",
                                   "Move captures here from another album.",
                                   "");
        } else {
            shell_draw_empty_state(s, "No screenshots yet",
                                   "Captured screenshots will appear here.", "");
        }
    } else {
        draw_grid(s);
    }

    if (s->gallery.message[0] && s->elapsed_time < s->gallery.message_until) {
        float ms = ui_font_scale(h, UI_FONT_BODY_FRAC) * 0.90f;
        float mw = render_text_width(s->gallery.message, ms);
        float mpx = (float)render_font_size(ms);
        float ph = mpx * 1.85f;
        float pw = mw + ph * 1.1f;
        float py = h * 0.155f;
        render_draw_rect_rounded((w - pw) * 0.5f, py, pw, ph,
                                 ph * 0.5f, SHELL_COLOR_SCRIM_R,
                                 SHELL_COLOR_SCRIM_G, SHELL_COLOR_SCRIM_B,
                                 0.70f);
        render_draw_text_clipped(s->gallery.message, (w - mw) * 0.5f,
                                 py + (ph - mpx) * 0.42f, ms, pw * 0.92f,
                                 t->text_r, t->text_g, t->text_b, 1.0f);
    }

    if (s->gallery.osk_open) {
        ui_glass_modal_backdrop(w, h);
        if (s->gallery.osk_text[0]) {
            float scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
            float tw = render_text_width_bold(s->gallery.osk_text, scale);
            render_draw_text_bold_clipped(s->gallery.osk_text,
                                          (w - tw) * 0.5f, h * 0.76f,
                                          scale, w * 0.8f,
                                          t->text_r, t->text_g, t->text_b,
                                          0.96f);
        }
    } else if (s->gallery.confirm_kind != 0) {
        draw_confirm(s);
    } else if (s->gallery.modal == GK_ALBUMS) {
        draw_albums_modal(s);
    } else if (s->gallery.modal == GK_MOVE) {
        draw_move_modal(s);
    } else {
        struct ui_hint hints[7];
        int n = 0;
        if (s->gallery.count <= 0) {
            hints[n++] = (struct ui_hint){ "X", "Albums" };
            hints[n++] = (struct ui_hint){ "B", "Back" };
        } else {
            hints[n++] = (struct ui_hint){ "D-PAD", "Move" };
            hints[n++] = (struct ui_hint){ "L1/R1", "Page" };
            hints[n++] = (struct ui_hint){ "A", "View" };
            hints[n++] = (struct ui_hint){ "X", "Albums" };
            hints[n++] = (struct ui_hint){ "START", "Move" };
            hints[n++] = (struct ui_hint){ "Y", "Delete" };
            hints[n++] = (struct ui_hint){ "B", "Back" };
        }
        ui_hint_bar_draw(s, hints, n);
    }
}

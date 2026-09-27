/*
 * playos-shell/src/shell_lvgl.c — Sprint 18 T2: the LVGL shell core (Path 1).
 *
 * Promotes the Sprint 22 spike into the real module. raylib keeps the window,
 * the GL context and vsync (ADR-0006); LVGL draws the shell UI into an
 * ARGB8888 buffer whose flush_cb uploads dirty rectangles into a raylib
 * texture (the OSK's proven pattern: B,G,R,A -> R,G,B,A swap, alpha kept,
 * LV_DISPLAY_RENDER_MODE_PARTIAL).
 *
 * Runtime gate: the marker file /data/config/lvgl-shell. A file, not an env
 * var, because playos-init spawns the shell and a file under /data survives
 * reboots. Without the marker the raylib shell is untouched.
 *
 * Input: a keypad indev fed by *held* gamepad state (level, not edge — Sprint
 * 22's finding) and a pointer indev fed by libplayos touch. D-pad up/down are
 * LV_KEY_PREV/NEXT (group navigation); left/right are LV_KEY_LEFT/RIGHT
 * (within-widget navigation); A is ENTER and B is ESC.
 *
 * Until each screen is converted (T4+), the module renders a placeholder that
 * proves the core end to end: texture, colours, keypad focus and touch.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_lvgl.h"

#if defined(PLAYOS_SHELL_EXPERIMENTAL_LVGL)

#include <lvgl.h>
#include <raylib.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>

#include "src/libs/fsdrv/lv_fsdrv.h"

#include "shell.h"
#include "theme.h"
#include "lv_screens.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"

#define SHELL_LVGL_MARKER "/data/config/lvgl-shell"

/* ── State ──────────────────────────────────────────────────────────────── */

struct shell_lvgl_state {
    int  w, h;
    int  inited;
    int  enabled;        /* cached marker result */
    int  marker_read;

    Texture2D     tex;
    lv_display_t *disp;
    uint8_t      *buf;

    lv_group_t   *group;
    lv_indev_t   *keypad;
    lv_indev_t   *ptr;

    struct playos_shell *shell;      /* input + current screen */

    enum playos_screen screen;       /* which screen the current tree is for */
    int  screen_built;

    int  flushed_this_frame;         /* a flush happened during the last pump */
    int  wants_full_rate;            /* flushed or animations running */

    unsigned long flush_rects;       /* PARTIAL-mode evidence counters */
    unsigned long flush_pixels;
};

static struct shell_lvgl_state g;

/* ── Marker gate ────────────────────────────────────────────────────────── */

int
shell_lvgl_enabled(void)
{
    if (!g.marker_read) {
        FILE *f = fopen(SHELL_LVGL_MARKER, "r");

        g.enabled = (f != NULL);
        if (f)
            fclose(f);
        g.marker_read = 1;

        if (g.enabled)
            PLAYOS_LOG_I("shell", "LVGL shell enabled (marker %s)",
                         SHELL_LVGL_MARKER);
    }
    return g.enabled;
}

/* ── Colour-correct flush (Sprint 22 finding, OSK pattern) ──────────────── */

static void
flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    int32_t w = area->x2 - area->x1 + 1;
    int32_t h = area->y2 - area->y1 + 1;

    g.flushed_this_frame = 1;
    g.flush_rects++;
    g.flush_pixels += (unsigned long)w * (unsigned long)h;

    /* LVGL ARGB8888 is stored B,G,R,A in memory; raylib's R8G8B8A8 is R,G,B,A.
     * Swap the outer colour bytes and keep alpha. */
    {
        uint8_t *px = px_map;
        size_t   n  = (size_t)w * (size_t)h;

        for (size_t i = 0; i < n; i++, px += 4) {
            uint8_t tmp = px[0];

            px[0] = px[2];
            px[2] = tmp;
        }
    }

    UpdateTextureRec(g.tex,
                     (Rectangle){ (float)area->x1, (float)area->y1,
                                  (float)w, (float)h },
                     px_map);
    lv_display_flush_ready(disp);
}

/* ── Input indevs ───────────────────────────────────────────────────────── */

/* One key per poll. Held buttons are reported as levels (LVGL repeats them
 * while held); taps that arrive and vanish between LVGL polls are latched and
 * delivered as a one-shot press + release pair, so quick taps are never lost. */
static void
keypad_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    static uint32_t last_key;
    static uint32_t pending_key;   /* edge-latched tap */
    static int      pending_done;  /* latched press was delivered */
    struct playos_shell *s = g.shell;

    (void)indev;

    if (!s) {
        data->key   = last_key;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    /* Sprint 18 T8: while the system OSK is up it owns the controller, so
     * the shell's widgets must not act on the same buttons. */
    if (screen_network_keyboard_open()) {
        data->key   = last_key;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    uint32_t key = 0;

    if (shell_input_button_held(s, PLAYOS_BUTTON_DPAD_UP))
        key = LV_KEY_PREV;
    else if (shell_input_button_held(s, PLAYOS_BUTTON_DPAD_DOWN))
        key = LV_KEY_NEXT;
    else if (shell_input_button_held(s, PLAYOS_BUTTON_DPAD_LEFT))
        key = LV_KEY_LEFT;
    else if (shell_input_button_held(s, PLAYOS_BUTTON_DPAD_RIGHT))
        key = LV_KEY_RIGHT;
    else if (shell_input_button_held(s, PLAYOS_BUTTON_SOUTH))
        key = LV_KEY_ENTER;    /* A */
    else if (shell_input_button_held(s, PLAYOS_BUTTON_EAST))
        key = LV_KEY_ESC;      /* B */

    if (key != 0) {
        last_key    = key;
        pending_key = 0;
        data->key   = key;
        data->state = LV_INDEV_STATE_PRESSED;
        return;
    }

    /* Latch a fresh edge so a tap shorter than the idle interval still
     * reaches LVGL as press + release across two consecutive pumps. */
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP))
        pending_key = LV_KEY_PREV;
    else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
        pending_key = LV_KEY_NEXT;
    else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT))
        pending_key = LV_KEY_LEFT;
    else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
        pending_key = LV_KEY_RIGHT;
    else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
        pending_key = LV_KEY_ENTER;
    else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
        pending_key = LV_KEY_ESC;

    if (pending_key != 0) {
        if (!pending_done) {
            last_key     = pending_key;
            data->key    = pending_key;
            data->state  = LV_INDEV_STATE_PRESSED;
            pending_done = 1;
        } else {
            data->key    = pending_key;
            data->state  = LV_INDEV_STATE_RELEASED;
            pending_key  = 0;
            pending_done = 0;
        }
        return;
    }

    data->key   = last_key;      /* LVGL needs the released key for the edge */
    data->state = LV_INDEV_STATE_RELEASED;
}

/* Touch from libplayos (evdev), normalised 0..1, scaled to the display. */
static void
ptr_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    PlayOSTouchPoint pts[PLAYOS_TOUCH_POINT_MAX];
    int n;

    (void)indev;

    /* The OSK overlay owns touch while it is up (it is composited over the
     * shell, and both read the same evdev stream). */
    if (screen_network_keyboard_open()) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    n = playos_input_get_touch_state(pts, PLAYOS_TOUCH_POINT_MAX);
    for (int i = 0; i < n; i++) {
        if (!pts[i].active)
            continue;

        data->point.x = (int32_t)(pts[i].x * (float)g.w);
        data->point.y = (int32_t)(pts[i].y * (float)g.h);
        data->state   = LV_INDEV_STATE_PRESSED;
        return;
    }

    data->state = LV_INDEV_STATE_RELEASED;
}

/* ── Placeholder screen (until T4+ converts the real screens) ───────────── */

static const char *
screen_name(enum playos_screen screen)
{
    switch (screen) {
    case SCREEN_HOME:        return "home";
    case SCREEN_LIBRARY:     return "library";
    case SCREEN_GAME_DETAIL: return "game detail";
    case SCREEN_SETTINGS:    return "settings";
    case SCREEN_RECOVERY:    return "recovery";
    case SCREEN_INSTALLER:   return "installer";
    }
    return "unknown";
}

static void
placeholder_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    lv_obj_t *btn = lv_event_get_target_obj(e);
    lv_obj_t *lbl = lv_obj_get_child(btn, 0);
    const char *text = lbl ? lv_label_get_text(lbl) : "?";

    PLAYOS_LOG_I("shell", "LVGL: button \"%s\" activated", text);
}

static void
build_placeholder(void)
{
    const struct playos_theme_styles *ts = playos_theme_styles();
    lv_obj_t *scr = lv_screen_active();
    char      line[96];

    lv_obj_add_style(scr, ts->screen, 0);

    lv_obj_t *title = lv_label_create(scr);

    lv_label_set_text(title, "PlayOS shell - LVGL (Sprint 18)");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *sub = lv_label_create(scr);

    snprintf(line, sizeof(line), "screen \"%s\" not converted yet",
             screen_name(g.screen));
    lv_label_set_text(sub, line);
    lv_obj_add_style(sub, ts->text_secondary, 0);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 64);

    /* A focusable row: proves the keypad indev, the group and gridnav. */
    lv_obj_t *row = lv_obj_create(scr);

    lv_obj_set_size(row, lv_pct(90), 140);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 120);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_add_style(row, ts->surface, 0);

    lv_group_remove_all_objs(g.group);

    for (int i = 0; i < 4; i++) {
        lv_obj_t *btn = lv_button_create(row);
        lv_obj_t *lbl = lv_label_create(btn);

        lv_label_set_text_fmt(lbl, "Item %d", i + 1);
        lv_obj_add_style(btn, ts->button, 0);
        lv_obj_add_style(btn, ts->focus, LV_PART_MAIN | LV_STATE_FOCUSED);
        lv_obj_add_event_cb(btn, placeholder_btn_cb, LV_EVENT_CLICKED, NULL);
        lv_group_add_obj(g.group, btn);
        if (i == 0)
            lv_group_focus_obj(btn);
    }

    lv_gridnav_add(row, LV_GRIDNAV_CTRL_ROLLOVER);
}

static void
ensure_screen(void)
{
    if (!g.screen_built || g.screen != g.shell->current_screen) {
        g.screen = g.shell->current_screen;
        lv_obj_clean(lv_screen_active());

        /* Concept dashboard backdrop (2026-09-27). A pre-rendered PNG gives
         * the radial blue vignette the concept mock has; when the file is
         * absent the theme's gradient shows instead. Dev hot-swap path first,
         * then the installed asset path. */
        {
            static const char *bg_paths[] = {
                "/data/shell-lvgl/assets/bg-concept.png",
                "/usr/share/playos-shell/assets/bg-concept.png",
                NULL,
            };
            const char *bg = NULL;

            for (int i = 0; bg_paths[i]; i++) {
                if (access(bg_paths[i], F_OK) == 0) {
                    bg = bg_paths[i];
                    break;
                }
            }
            if (bg) {
                lv_obj_t *img = lv_image_create(lv_screen_active());

                lv_image_set_src(img, bg);
                lv_obj_set_size(img, lv_pct(100), lv_pct(100));
                lv_obj_set_pos(img, 0, 0);
            }
        }

        /* Converted screens dispatch to their LVGL builders; everything not
         * yet converted keeps the placeholder until its task lands. */
        switch (g.screen) {
        case SCREEN_HOME:
            lv_screen_home_create(g.shell, g.group);
            break;
        case SCREEN_SETTINGS:
            lv_screen_settings_create(g.shell, g.group);
            break;
        case SCREEN_LIBRARY:
            lv_screen_library_create(g.shell, g.group);
            break;
        case SCREEN_GAME_DETAIL:
            lv_screen_game_detail_create(g.shell, g.group);
            break;
        case SCREEN_RECOVERY:
            lv_screen_recovery_create(g.shell, g.group);
            break;
        case SCREEN_INSTALLER:
            lv_screen_installer_create(g.shell, g.group);
            break;
        default:
            build_placeholder();
            break;
        }

        /* PARTIAL mode only repaints invalidated areas and the texture persists
         * between frames, so repaint everything on a screen (re)build. */
        lv_obj_invalidate(lv_screen_active());
        g.screen_built = 1;
    }
}

/* ── Init / frame / shutdown ────────────────────────────────────────────── */

void
shell_lvgl_init(struct playos_shell *shell, int width, int height)
{
    if (!shell_lvgl_enabled())
        return;

    g.shell = shell;
    g.w     = width;
    g.h     = height;

    lv_init();
    lv_fs_posix_init();

    /* Sprint 18 T3: load /data/config/theme (blue default) and build the
     * shared styles before any screen tree is constructed. */
    playos_theme_init();

    Image img = GenImageColor(g.w, g.h, BLANK);

    /* The texture format must match what LVGL hands us: ARGB8888 (not RGB888),
     * like the OSK. The alpha byte is kept so theme surfaces can be layered. */
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    g.tex = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(g.tex, TEXTURE_FILTER_POINT);

    g.buf = (uint8_t *)MemAlloc((size_t)g.w * g.h * 4);

    g.disp = lv_display_create(g.w, g.h);
    lv_display_set_color_format(g.disp, LV_COLOR_FORMAT_ARGB8888);
    /* PARTIAL: LVGL renders and flushes only the invalidated rectangles, so a
     * focus change or a cursor blink uploads a small sub-rect into the texture
     * instead of the whole 1920x1080 buffer. */
    lv_display_set_buffers(g.disp, g.buf, NULL, (size_t)g.w * g.h * 4,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(g.disp, flush_cb);

    g.group = lv_group_create();
    lv_group_set_default(g.group);

    g.keypad = lv_indev_create();
    lv_indev_set_type(g.keypad, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(g.keypad, keypad_read_cb);
    lv_indev_set_group(g.keypad, g.group);

    g.ptr = lv_indev_create();
    lv_indev_set_type(g.ptr, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(g.ptr, ptr_read_cb);

    g.wants_full_rate = 1;   /* draw the first frame at full rate */
    g.inited          = 1;

    PLAYOS_LOG_I("shell", "LVGL: display %dx%d, ARGB8888, PARTIAL render",
                 g.w, g.h);
}

void
shell_lvgl_frame(struct playos_shell *shell)
{
    static struct timespec last_pump;
    struct timespec now;
    float dt_seconds = 0.0f;

    if (!g.inited)
        return;

    /* raylib's GetFrameTime() freezes while the idle policy skips
     * EndDrawing(), so tick LVGL from the wall clock instead. */
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (last_pump.tv_sec || last_pump.tv_nsec) {
        dt_seconds = (float)(now.tv_sec - last_pump.tv_sec) +
                     (float)(now.tv_nsec - last_pump.tv_nsec) / 1e9f;
        if (dt_seconds < 0.0f)
            dt_seconds = 0.0f;
        if (dt_seconds > 0.25f)   /* clamp a suspend/long stall */
            dt_seconds = 0.25f;
    }
    last_pump = now;

    g.shell = shell;
    ensure_screen();

    /* Sprint 18: shoulder buttons — the raylib Settings switched tabs with
     * L1/R1; keep that muscle memory on the LVGL tabview. */
    if (g.screen == SCREEN_SETTINGS && !screen_network_keyboard_open()) {
        if (shell_input_button_pressed(shell, PLAYOS_BUTTON_L1))
            lv_screen_settings_shoulder(-1);
        else if (shell_input_button_pressed(shell, PLAYOS_BUTTON_R1))
            lv_screen_settings_shoulder(+1);
    }

    lv_tick_inc((uint32_t)(dt_seconds * 1000.0f));

    g.flushed_this_frame = 0;
    lv_timer_handler();

    /* Animations run inside lv_timer_handler, so ask *after* the pump. */
    g.wants_full_rate = g.flushed_this_frame || lv_anim_count_running() > 0;

    /* Upload-volume evidence for the PARTIAL change. Logs only while something
     * actually flushed. */
    {
        static double acc;

        acc += (double)dt_seconds;
        if (acc >= 2.0) {
            if (g.flush_rects)
                PLAYOS_LOG_I("shell",
                             "LVGL: %lu flush rects, avg %.1f KiB each "
                             "(a full frame is %.1f KiB)",
                             g.flush_rects,
                             (double)g.flush_pixels * 4.0 /
                                 (double)g.flush_rects / 1024.0,
                             (double)g.w * (double)g.h * 4.0 / 1024.0);
            g.flush_rects  = 0;
            g.flush_pixels = 0;
            acc            = 0.0;
        }
    }
}

void
shell_lvgl_draw(void)
{
    if (g.inited)
        DrawTexture(g.tex, 0, 0, WHITE);
}

int
shell_lvgl_needs_full_rate(void)
{
    return g.inited && g.wants_full_rate;
}

void
shell_lvgl_shutdown(void)
{
    if (!g.inited)
        return;

    lv_deinit();
    g.inited = 0;
}

#else  /* !PLAYOS_SHELL_EXPERIMENTAL_LVGL */

/* Built into every shell; inert unless the LVGL layer is compiled in. */
int  shell_lvgl_enabled(void) { return 0; }
void shell_lvgl_init(struct playos_shell *shell, int width, int height)
{
    (void)shell; (void)width; (void)height;
}
void shell_lvgl_frame(struct playos_shell *shell)
{
    (void)shell;
}
void shell_lvgl_draw(void) { }
int  shell_lvgl_needs_full_rate(void) { return 0; }
void shell_lvgl_shutdown(void) { }

#endif /* PLAYOS_SHELL_EXPERIMENTAL_LVGL */

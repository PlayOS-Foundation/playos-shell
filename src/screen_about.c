/**
 * screen_about.c — build and device information (Sprint 33)
 *
 * Rail-less panel reached from System → About. Reads the running build
 * identity once on enter; missing keys degrade to "unknown" (production
 * images may not ship /etc/playos/build-info).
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
#include "shell_strings.h"

#include "playos/playos_system.h"

#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>

static void
build_info_read_key(const char *path, const char *key,
                    char *out, size_t out_sz)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return;

    char line[256];
    size_t klen = strlen(key);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
            char *v = line + klen + 1;
            v[strcspn(v, "\r\n")] = '\0';
            snprintf(out, out_sz, "%s", v);
            break;
        }
    }
    fclose(f);
}

static void
about_collect(struct shell_about_state *st)
{
    memset(st, 0, sizeof(*st));

    snprintf(st->version, sizeof(st->version), "%s", shell_str(SHELL_STR_UNKNOWN));
    snprintf(st->spec, sizeof(st->spec), "%s", shell_str(SHELL_STR_UNKNOWN));
    snprintf(st->shell, sizeof(st->shell), "%s", shell_str(SHELL_STR_UNKNOWN));
    snprintf(st->model, sizeof(st->model), "%s", playos_system_device_model());
    snprintf(st->os, sizeof(st->os), "%s", playos_system_os_version());
    snprintf(st->kernel, sizeof(st->kernel), "%s", shell_str(SHELL_STR_UNKNOWN));

    if (!st->model[0])
        snprintf(st->model, sizeof(st->model), "%s", shell_str(SHELL_STR_UNKNOWN));
    if (!st->os[0])
        snprintf(st->os, sizeof(st->os), "%s", shell_str(SHELL_STR_UNKNOWN));

    build_info_read_key("/etc/playos/build-info", "PLAYOS_VERSION",
                        st->version, sizeof(st->version));
    build_info_read_key("/etc/playos/build-info", "PLAYOS_SPEC_COMMIT",
                        st->spec, sizeof(st->spec));
    build_info_read_key("/etc/playos/build-info", "PLAYOS_SHELL_COMMIT",
                        st->shell, sizeof(st->shell));

    struct utsname uts;
    if (uname(&uts) == 0) {
        char kbuf[160];
        snprintf(kbuf, sizeof(kbuf), "%s %s", uts.release, uts.machine);
        snprintf(st->kernel, sizeof(st->kernel), "%.*s",
                 (int)(sizeof(st->kernel) - 1), kbuf);
    }

    struct statvfs vfs;
    if (statvfs(shell_data_dir(), &vfs) == 0) {
        unsigned long long b = vfs.f_frsize ? vfs.f_frsize : vfs.f_bsize;
        st->free_mb = (unsigned long long)vfs.f_bavail * b / (1024ULL * 1024ULL);
        st->total_mb = (unsigned long long)vfs.f_blocks * b / (1024ULL * 1024ULL);
    }
}

void
screen_about_enter(struct playos_shell *s)
{
    shell_about_state_reset(&s->about);
    about_collect(&s->about);
    if (s->session_mode) {
        /* Sprint 135: hosted desktop session — be explicit about the fidelity
         * limit (no Landlock/seccomp/uid sandbox in a dev session). */
        snprintf(s->about.model, sizeof(s->about.model), "%s",
                 shell_str(SHELL_STR_ABOUT_SESSION_MODEL));
        snprintf(s->about.os, sizeof(s->about.os), "%s",
                 shell_str(SHELL_STR_ABOUT_SESSION_OS));
    }
}

void
screen_about_update(struct playos_shell *s)
{
    if (s->is_suspended)
        return;

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
    }
}

static void
about_row(struct playos_shell *s, const char *label, const char *value,
          float x, float value_x, float y, float scale, float max_w)
{
    (void)s;
    const struct shell_theme *t = shell_theme_get();
    render_draw_text_clipped(label, x, y, scale, value_x - x - 16.0f,
                             t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_draw_text_clipped(value, value_x, y, scale, max_w,
                             t->text_r, t->text_g, t->text_b, 1.0f);
}

void
screen_about_draw(struct playos_shell *s)
{
    struct shell_about_state *st = &s->about;
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float fw = (float)w;
    float fh = (float)h;
    float scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
    char storage[64];
    ui_rect safe;
    float panel_y, panel_h, row_x, value_x, max_w, row_y, step;

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);
    ui_header_draw(s, shell_str(SHELL_STR_ABOUT_TITLE),
                   shell_str(SHELL_STR_ABOUT_SUBTITLE));

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);
    panel_y = safe.y;
    panel_h = safe.h;
    ui_glass_panel(safe.x + fw * 0.04f, panel_y,
                   safe.w - fw * 0.08f, panel_h,
                   fh * UI_CARD_RADIUS_FRAC, false, 0.82f);

    row_x = safe.x + fw * 0.09f;
    value_x = safe.x + safe.w * 0.34f;
    max_w = safe.x + safe.w - value_x - fw * 0.07f;
    row_y = panel_y + panel_h * 0.12f;
    step = panel_h * 0.76f / 6.0f;

    about_row(s, shell_str(SHELL_STR_ABOUT_VERSION), st->version, row_x,
              value_x, row_y, scale, max_w);
    about_row(s, shell_str(SHELL_STR_ABOUT_SPEC_COMMIT), st->spec,
              row_x, value_x, row_y + step,
              scale, max_w);
    about_row(s, shell_str(SHELL_STR_ABOUT_SHELL_COMMIT), st->shell,
              row_x, value_x, row_y + step * 2.0f,
              scale, max_w);
    about_row(s, shell_str(SHELL_STR_ABOUT_DEVICE), st->model, row_x,
              value_x, row_y + step * 3.0f,
              scale, max_w);
    about_row(s, shell_str(SHELL_STR_ABOUT_OS), st->os, row_x, value_x,
              row_y + step * 4.0f, scale, max_w);
    about_row(s, shell_str(SHELL_STR_ABOUT_KERNEL), st->kernel,
              row_x, value_x, row_y + step * 5.0f,
              scale, max_w);

    if (st->total_mb > 0)
        snprintf(storage, sizeof(storage), shell_str(SHELL_STR_ABOUT_STORAGE_FMT),
                 st->free_mb, st->total_mb);
    else
        snprintf(storage, sizeof(storage), "%s", shell_str(SHELL_STR_UNKNOWN));
    about_row(s, shell_str(SHELL_STR_ABOUT_DATA_STORAGE), storage, row_x,
              value_x, row_y + step * 6.0f,
              scale, max_w);

}

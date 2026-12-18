/**
 * screen_about.c — build and device information (Sprint 33)
 *
 * Rail-less panel reached from System → About. Reads the running build
 * identity once on enter; missing keys degrade to "unknown" (production
 * images may not ship /etc/playos/build-info).
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "ui_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"

#include "playos/playos_system.h"

#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>

static struct {
    char version[64];
    char spec[32];
    char shell[32];
    char model[96];
    char os[96];
    char kernel[96];
    unsigned long long free_mb;
    unsigned long long total_mb;
} g;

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
about_collect(void)
{
    memset(&g, 0, sizeof(g));

    snprintf(g.version, sizeof(g.version), "unknown");
    snprintf(g.spec, sizeof(g.spec), "unknown");
    snprintf(g.shell, sizeof(g.shell), "unknown");
    snprintf(g.model, sizeof(g.model), "%s", playos_system_device_model());
    snprintf(g.os, sizeof(g.os), "%s", playos_system_os_version());
    snprintf(g.kernel, sizeof(g.kernel), "unknown");

    if (!g.model[0])
        snprintf(g.model, sizeof(g.model), "unknown");
    if (!g.os[0])
        snprintf(g.os, sizeof(g.os), "unknown");

    build_info_read_key("/etc/playos/build-info", "PLAYOS_VERSION",
                        g.version, sizeof(g.version));
    build_info_read_key("/etc/playos/build-info", "PLAYOS_SPEC_COMMIT",
                        g.spec, sizeof(g.spec));
    build_info_read_key("/etc/playos/build-info", "PLAYOS_SHELL_COMMIT",
                        g.shell, sizeof(g.shell));

    struct utsname uts;
    if (uname(&uts) == 0)
        snprintf(g.kernel, sizeof(g.kernel), "%s %s", uts.release, uts.machine);

    struct statvfs vfs;
    if (statvfs("/data", &vfs) == 0) {
        unsigned long long b = vfs.f_frsize ? vfs.f_frsize : vfs.f_bsize;
        g.free_mb = (unsigned long long)vfs.f_bavail * b / (1024ULL * 1024ULL);
        g.total_mb = (unsigned long long)vfs.f_blocks * b / (1024ULL * 1024ULL);
    }
}

void
screen_about_enter(struct playos_shell *s)
{
    (void)s;
    about_collect();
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
    const struct media_bar_theme *t = media_bar_theme_get();
    render_draw_text_clipped(label, x, y, scale, value_x - x - 16.0f,
                             t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_draw_text_clipped(value, value_x, y, scale, max_w,
                             t->text_r, t->text_g, t->text_b, 1.0f);
}

void
screen_about_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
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
    media_bar_background_draw(s);
    ui_header_draw(s, "About", "Build and device information");

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);
    panel_y = fh * 0.22f;
    panel_h = fh * 0.60f;
    ui_glass_panel(safe.x + fw * 0.04f, panel_y,
                   safe.w - fw * 0.08f, panel_h,
                   fh * UI_CARD_RADIUS_FRAC, false, 0.82f);

    row_x = safe.x + fw * 0.09f;
    value_x = safe.x + safe.w * 0.34f;
    max_w = safe.x + safe.w - value_x - fw * 0.07f;
    row_y = panel_y + fh * 0.07f;
    step = fh * 0.066f;

    about_row(s, "Version", g.version, row_x, value_x, row_y, scale, max_w);
    about_row(s, "Spec commit", g.spec, row_x, value_x, row_y + step,
              scale, max_w);
    about_row(s, "Shell commit", g.shell, row_x, value_x, row_y + step * 2.0f,
              scale, max_w);
    about_row(s, "Device", g.model, row_x, value_x, row_y + step * 3.0f,
              scale, max_w);
    about_row(s, "OS", g.os, row_x, value_x, row_y + step * 4.0f, scale, max_w);
    about_row(s, "Kernel", g.kernel, row_x, value_x, row_y + step * 5.0f,
              scale, max_w);

    if (g.total_mb > 0)
        snprintf(storage, sizeof(storage), "%llu MB free of %llu MB",
                 g.free_mb, g.total_mb);
    else
        snprintf(storage, sizeof(storage), "unknown");
    about_row(s, "Data storage", storage, row_x, value_x, row_y + step * 6.0f,
              scale, max_w);

    {
        struct ui_hint hints[1] = { { "B", "Back" } };
        ui_hint_bar_draw(s, hints, 1);
    }
}

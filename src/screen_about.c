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
          float y, float scale)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    render_draw_text(label, (float)s->output_width * 0.12f, y, scale,
                     t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_draw_text(value, (float)s->output_width * 0.40f, y, scale,
                     t->text_r, t->text_g, t->text_b, 1.0f);
}

void
screen_about_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float y = (float)h * 0.26f;
    float step = base * 4.6f;
    float scale = base * 0.55f;
    char storage[64];

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    render_draw_text_bold("About", (float)w * 0.12f, (float)h * 0.16f,
                          base * 0.85f, t->text_r, t->text_g, t->text_b,
                          1.0f);
    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &ar, &ag, &ab);
        render_draw_rect((float)w * 0.12f, (float)h * 0.21f,
                         (float)w * 0.76f, base * 0.12f, ar, ag, ab, 0.7f);
    }

    about_row(s, "Version", g.version, y, scale);
    about_row(s, "Spec commit", g.spec, y + step, scale);
    about_row(s, "Shell commit", g.shell, y + step * 2.0f, scale);
    about_row(s, "Device", g.model, y + step * 3.0f, scale);
    about_row(s, "OS", g.os, y + step * 4.0f, scale);
    about_row(s, "Kernel", g.kernel, y + step * 5.0f, scale);

    if (g.total_mb > 0)
        snprintf(storage, sizeof(storage), "%llu MB free of %llu MB",
                 g.free_mb, g.total_mb);
    else
        snprintf(storage, sizeof(storage), "unknown");
    about_row(s, "Data storage", storage, y + step * 6.0f, scale);

    render_draw_text("B: Back", (float)w * 0.12f, (float)h * 0.86f,
                     base * 0.48f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

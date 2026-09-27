/*
 * playos-shell/src/theme.c — Sprint 18 T3: Blue/Dark theme subsystem.
 *
 * See theme.h. The two palettes are data; the styles they drive are rebuilt
 * in place on switch, and every screen refreshes because screens add the
 * styles by reference.
 *
 * SPDX-License-Identifier: MIT
 */

#include "theme.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "playos/playos_logging.h"

#define THEME_CONF     "/data/config/theme"
#define THEME_DEFAULT  "blue"

/* Sprint 18 colour table (locked in the sprint doc). */
static struct playos_theme g_themes[] = {
    {
        .id             = "blue",
        .bg             = { 0 },   /* filled below via lv_color_hex */
    },
    {
        .id             = "dark",
        .bg             = { 0 },
    },
    {
        .id             = "concept",
        .bg             = { 0 },
    },
};

#define THEME_COUNT (sizeof(g_themes) / sizeof(g_themes[0]))

static int  g_cur = 0;             /* index of the active theme */
static int  g_inited = 0;

static lv_style_t g_screen;
static lv_style_t g_surface;
static lv_style_t g_panel;
static lv_style_t g_text;
static lv_style_t g_text_secondary;
static lv_style_t g_button;
static lv_style_t g_focus;

static struct playos_theme_styles g_styles = {
    .screen         = &g_screen,
    .surface        = &g_surface,
    .panel          = &g_panel,
    .text           = &g_text,
    .text_secondary = &g_text_secondary,
    .button         = &g_button,
    .focus          = &g_focus,
};

/* ── Palette data ───────────────────────────────────────────────────────── */

static void
theme_fill_palettes(void)
{
    /* Blue (primary, default) */
    g_themes[0].bg             = lv_color_hex(0x0A0E1A);
    g_themes[0].bg_grad        = lv_color_hex(0x0A0E1A);
    g_themes[0].surface        = lv_color_hex(0x111729);
    g_themes[0].panel          = lv_color_hex(0x182035);
    g_themes[0].text           = lv_color_hex(0xEDF2FF);
    g_themes[0].text_secondary = lv_color_hex(0x8FA0C0);
    g_themes[0].accent         = lv_color_hex(0x4C9AFF);
    g_themes[0].accent_focus   = lv_color_hex(0x3B82F6);
    g_themes[0].on_accent      = lv_color_hex(0x0B0B0F);
    g_themes[0].danger         = lv_color_hex(0xE5484D);

    /* Dark (secondary, today's look) */
    g_themes[1].bg             = lv_color_hex(0x0B0B0F);
    g_themes[1].bg_grad        = lv_color_hex(0x0B0B0F);
    g_themes[1].surface        = lv_color_hex(0x14141B);
    g_themes[1].panel          = lv_color_hex(0x1B1B24);
    g_themes[1].text           = lv_color_hex(0xF2F2F5);
    g_themes[1].text_secondary = lv_color_hex(0x9BA0AC);
    g_themes[1].accent         = lv_color_hex(0xE8B45A);
    g_themes[1].accent_focus   = lv_color_hex(0xF2A93B);
    g_themes[1].on_accent      = lv_color_hex(0x0B0B0F);
    g_themes[1].danger         = lv_color_hex(0xE5484D);

    /* Concept — the blue dashboard mock (site concept, 2026-09-27). */
    g_themes[2].bg             = lv_color_hex(0x14141C);
    g_themes[2].bg_grad        = lv_color_hex(0x2C3E68);
    g_themes[2].surface        = lv_color_hex(0x4771C6);
    g_themes[2].panel          = lv_color_hex(0x365596);
    g_themes[2].text           = lv_color_hex(0xEAF0FF);
    g_themes[2].text_secondary = lv_color_hex(0x9FB1DC);
    g_themes[2].accent         = lv_color_hex(0x3E5998);
    g_themes[2].accent_focus   = lv_color_hex(0x5877B9);
    g_themes[2].on_accent      = lv_color_hex(0xFFFFFF);
    g_themes[2].danger         = lv_color_hex(0xE5484D);
}

/* ── Style building ─────────────────────────────────────────────────────── */

static void
theme_build_styles(void)
{
    const struct playos_theme *t = &g_themes[g_cur];

    /* Base screen style: background + the text colour/font labels inherit. */
    lv_style_reset(&g_screen);
    lv_style_set_bg_color(&g_screen, t->bg);
    lv_style_set_bg_grad_color(&g_screen, t->bg_grad);
    lv_style_set_bg_grad_dir(&g_screen, LV_GRAD_DIR_VER);
    lv_style_set_bg_main_stop(&g_screen, 0);
    lv_style_set_bg_grad_stop(&g_screen, 200);
    lv_style_set_bg_opa(&g_screen, LV_OPA_COVER);
    lv_style_set_text_color(&g_screen, t->text);
    lv_style_set_text_font(&g_screen, &lv_font_montserrat_20);

    /* Cards/panels: flat, no border. Unfocused rows read muted in the flat
     * themes; the concept palette keeps card text bright (it is the UI). */
    lv_style_reset(&g_surface);
    lv_style_set_bg_color(&g_surface, t->surface);
    lv_style_set_bg_opa(&g_surface, LV_OPA_COVER);
    lv_style_set_radius(&g_surface, 0);
    lv_style_set_border_width(&g_surface, 0);
    if (strcmp(t->id, "concept") == 0)
        lv_style_set_text_color(&g_surface, t->text);
    else
        lv_style_set_text_color(&g_surface, t->text_secondary);

    /* List rows, inputs: flat. */
    lv_style_reset(&g_panel);
    lv_style_set_bg_color(&g_panel, t->panel);
    lv_style_set_bg_opa(&g_panel, LV_OPA_COVER);
    lv_style_set_radius(&g_panel, 0);
    lv_style_set_border_width(&g_panel, 0);

    /* Text colours (secondary is the only one normally added explicitly). */
    lv_style_reset(&g_text);
    lv_style_set_text_color(&g_text, t->text);

    lv_style_reset(&g_text_secondary);
    lv_style_set_text_color(&g_text_secondary, t->text_secondary);

    /* Accent button: dark text for contrast on both palettes. */
    lv_style_reset(&g_button);
    lv_style_set_bg_color(&g_button, t->accent);
    lv_style_set_bg_opa(&g_button, LV_OPA_COVER);
    lv_style_set_radius(&g_button, 0);
    lv_style_set_border_width(&g_button, 0);
    lv_style_set_text_color(&g_button, t->on_accent);

    /* Focus: bright white text on the focused item. The concept palette also
     * paints the focus pill (the selected-sidebar-item look); the flat themes
     * keep text-only focus, per the on-device design pass. */
    lv_style_reset(&g_focus);
    if (strcmp(t->id, "concept") == 0) {
        lv_style_set_bg_color(&g_focus, t->accent_focus);
        lv_style_set_bg_opa(&g_focus, LV_OPA_COVER);
        lv_style_set_radius(&g_focus, 0);
    }
    lv_style_set_text_color(&g_focus, lv_color_hex(0xFFFFFF));
}

/* ── Persistence ────────────────────────────────────────────────────────── */

static int
theme_index(const char *id)
{
    if (!id)
        return -1;

    for (int i = 0; i < (int)THEME_COUNT; i++) {
        if (strcmp(g_themes[i].id, id) == 0)
            return i;
    }
    return -1;
}

static void
theme_load(void)
{
    g_cur = theme_index(THEME_DEFAULT);

    FILE *f = fopen(THEME_CONF, "r");
    if (!f)
        return;   /* first boot: keep the default */

    char id[16] = { 0 };
    if (fgets(id, sizeof(id), f)) {
        id[strcspn(id, "\r\n")] = '\0';
        int idx = theme_index(id);
        if (idx >= 0)
            g_cur = idx;
    }
    fclose(f);
}

static void
theme_save(void)
{
    mkdir("/data/config", 0755);

    FILE *f = fopen(THEME_CONF, "w");
    if (!f) {
        PLAYOS_LOG_W("shell", "theme: cannot persist %s", THEME_CONF);
        return;
    }
    fputs(g_themes[g_cur].id, f);
    fclose(f);
}

/* ── Public interface ───────────────────────────────────────────────────── */

void
playos_theme_init(void)
{
    if (g_inited)
        return;

    theme_fill_palettes();
    theme_load();
    theme_build_styles();
    g_inited = 1;

    PLAYOS_LOG_I("shell", "theme: %s (config %s)",
                 g_themes[g_cur].id, THEME_CONF);
}

int
playos_theme_set(const char *id)
{
    int idx = theme_index(id);

    if (idx < 0) {
        PLAYOS_LOG_W("shell", "theme: unknown theme \"%s\"",
                     id ? id : "(null)");
        return 0;
    }
    if (idx == g_cur)
        return 0;

    g_cur = idx;
    theme_build_styles();
    theme_save();

    /* The styles are shared by reference: rewriting them plus a report on
     * each restyles every screen, live, without rebuilding the trees. */
    lv_obj_report_style_change(&g_screen);
    lv_obj_report_style_change(&g_surface);
    lv_obj_report_style_change(&g_panel);
    lv_obj_report_style_change(&g_text);
    lv_obj_report_style_change(&g_text_secondary);
    lv_obj_report_style_change(&g_button);
    lv_obj_report_style_change(&g_focus);
    lv_obj_invalidate(lv_screen_active());

    PLAYOS_LOG_I("shell", "theme: switched to %s", g_themes[g_cur].id);
    return 1;
}

const struct playos_theme *
playos_theme_get(void)
{
    return &g_themes[g_cur];
}

const struct playos_theme_styles *
playos_theme_styles(void)
{
    return &g_styles;
}

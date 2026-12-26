/**
 * test_icons.c — S60 host tests for the icon registry, assets and fallback
 *
 * SPDX-License-Identifier: MIT
 */

#include "icon_registry.h"
#include "shell_theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef PLAYOS_ICON_ASSET_DIR
#define PLAYOS_ICON_ASSET_DIR "assets/xmb/icons"
#endif

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
png_size(const char *path, int *w, int *h)
{
    unsigned char buf[24];
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(buf, 1, sizeof(buf), f) != sizeof(buf)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    if (buf[0] != 0x89 || buf[1] != 'P' || buf[2] != 'N' || buf[3] != 'G')
        return 0;
    *w = ((int)buf[16] << 24) | ((int)buf[17] << 16) |
         ((int)buf[18] << 8) | (int)buf[19];
    *h = ((int)buf[20] << 24) | ((int)buf[21] << 16) |
         ((int)buf[22] << 8) | (int)buf[23];
    return 1;
}

static int
file_nonempty(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    return sz > 0;
}

int
main(void)
{
    static const char *const expected[16] = {
        "games", "settings", "network", "system", "power", "profile",
        "guest", "add-user", "sleep", "restart", "shutdown", "search",
        "sort", "launch", "favorite", "screenshot"
    };

    CHECK(icon_registry_count() == 16, "registry has 16 icons");
    CHECK(icon_registry_valid(), "registry entries valid and unique");

    for (int i = 0; i < SHELL_ICON_COUNT; i++) {
        const struct shell_icon_desc *d = icon_registry_get(i);
        CHECK(d != NULL, "registry get");
        if (!d)
            continue;
        CHECK(d->id == i, "desc id matches");
        CHECK(strcmp(d->name, expected[i]) == 0, "registry name order/content");
        CHECK(d->fallback >= 0, "fallback kind set");
        CHECK(icon_registry_find(d->name) == i, "find by name");
        CHECK(strcmp(icon_registry_name(i), expected[i]) == 0, "name accessor");
        CHECK(icon_registry_fallback(i) == d->fallback, "fallback accessor");

        char installed[256], repo[256], path[512];
        icon_registry_paths(i, installed, sizeof(installed), repo, sizeof(repo));
        CHECK(strstr(installed, "/usr/share/playos-shell/assets/xmb/icons/") != NULL,
              "installed path prefix");
        CHECK(strstr(installed, expected[i]) != NULL, "installed path name");
        CHECK(strstr(repo, "assets/xmb/icons/") != NULL, "repo path prefix");
        CHECK(strstr(repo, expected[i]) != NULL, "repo path name");

        snprintf(path, sizeof(path), "%s/%s.png", PLAYOS_ICON_ASSET_DIR, expected[i]);
        int pw = 0, ph = 0;
        CHECK(png_size(path, &pw, &ph), "png exists and is valid");
        CHECK(pw == 256 && ph == 256, "png is 256x256");
        snprintf(path, sizeof(path), "%s/%s.svg", PLAYOS_ICON_ASSET_DIR, expected[i]);
        CHECK(file_nonempty(path), "svg source exists");

        char svg_installed[256], svg_repo[256];
        icon_registry_svg_paths(i, svg_installed, sizeof(svg_installed),
                                svg_repo, sizeof(svg_repo));
        CHECK(strstr(svg_installed, "/usr/share/playos-shell/assets/xmb/icons/") != NULL,
              "installed svg path prefix");
        CHECK(strstr(svg_installed, ".svg") != NULL, "installed svg suffix");
        CHECK(strstr(svg_repo, "assets/xmb/icons/") != NULL,
              "repo svg path prefix");
        CHECK(strstr(svg_repo, expected[i]) != NULL, "repo svg path name");
    }

    /* Category <-> icon mapping for the 5 theme slots. */
    for (int c = 0; c < SHELL_THEME_SLOT_COUNT; c++) {
        int id = icon_registry_category_for_icon(c);
        CHECK(id >= 0, "category maps to icon");
        CHECK(icon_registry_category(id) == c, "icon category matches");
    }
    CHECK(icon_registry_category_for_icon(-1) == -1, "unknown category maps to -1");
    CHECK(icon_registry_category(SHELL_ICON_PROFILE) == -1, "action icon has no category");

    CHECK(icon_registry_get(-1) == NULL, "negative icon invalid");
    CHECK(icon_registry_get(SHELL_ICON_COUNT) == NULL, "overflow icon invalid");
    CHECK(icon_registry_find("nope") == -1, "unknown icon name rejected");
    CHECK(icon_registry_find(NULL) == -1, "null icon name rejected");

    char lic[512], readme[512];
    snprintf(lic, sizeof(lic), "%s/LICENSE", PLAYOS_ICON_ASSET_DIR);
    snprintf(readme, sizeof(readme), "%s/README", PLAYOS_ICON_ASSET_DIR);
    CHECK(file_nonempty(lic), "icon LICENSE present");
    CHECK(file_nonempty(readme), "icon README present");

    /* S116: Lucide pack mapping, assets and license. */
    CHECK(icon_registry_pack() == SHELL_ICON_PACK_LUCIDE,
          "default icon pack is Lucide");
    for (int i = 0; i < SHELL_ICON_COUNT; i++) {
        const char *ln = icon_registry_lucide_icon_name(i);
        char lpath[512], inst[512], repo[512];
        CHECK(ln != NULL && ln[0] != '\0', "lucide icon name mapped");
        if (!ln)
            continue;
        snprintf(lpath, sizeof(lpath), "%s/lucide/%s.svg",
                 PLAYOS_ICON_ASSET_DIR, ln);
        CHECK(file_nonempty(lpath), "lucide svg present");
        icon_registry_lucide_svg_paths(ln, inst, sizeof(inst), repo,
                                       sizeof(repo));
        CHECK(strstr(inst, "/usr/share/playos-shell/assets/xmb/icons/lucide/")
                  != NULL, "lucide installed path prefix");
        CHECK(strstr(repo, "assets/xmb/icons/lucide/") != NULL,
              "lucide repo path prefix");
    }
    for (int area = 0; area < 9; area++) {
        const char *ln = icon_registry_lucide_setting_name(area);
        char lpath[512];
        CHECK(ln != NULL && ln[0] != '\0',
              "lucide settings area name mapped");
        if (!ln)
            continue;
        snprintf(lpath, sizeof(lpath), "%s/lucide/%s.svg",
                 PLAYOS_ICON_ASSET_DIR, ln);
        CHECK(file_nonempty(lpath), "lucide settings svg present");
    }
    CHECK(icon_registry_lucide_setting_name(-1) == NULL,
          "lucide settings area out of range");
    snprintf(lic, sizeof(lic), "%s/lucide/LICENSE", PLAYOS_ICON_ASSET_DIR);
    CHECK(file_nonempty(lic), "lucide LICENSE present");
    {
        char bad_i[8] = "", bad_r[8] = "";
        icon_registry_lucide_svg_paths("../evil", bad_i, sizeof(bad_i),
                                       bad_r, sizeof(bad_r));
        CHECK(bad_i[0] == '\0' && bad_r[0] == '\0',
              "lucide path rejects bad names");
    }
    icon_registry_set_pack(SHELL_ICON_PACK_PLAYOS);
    CHECK(icon_registry_pack() == SHELL_ICON_PACK_PLAYOS, "pack switch playos");
    icon_registry_set_pack(SHELL_ICON_PACK_LUCIDE);
    CHECK(icon_registry_pack() == SHELL_ICON_PACK_LUCIDE, "pack switch lucide");
    icon_registry_set_pack(99);
    CHECK(icon_registry_pack() == SHELL_ICON_PACK_LUCIDE, "pack clamp");

    /* Theme/accent derivation used for icon tinting stays valid across themes. */
    CHECK(shell_theme_apply("blue") == 0, "apply blue theme");
    CHECK(shell_accent_apply("auto") == 0, "accent auto");
    for (int c = 0; c < SHELL_THEME_SLOT_COUNT; c++) {
        float r = -1, g = -1, b = -1;
        shell_accent_rgb(c, &r, &g, &b);
        CHECK(r >= 0.0f && r <= 1.0f && g >= 0.0f && g <= 1.0f &&
              b >= 0.0f && b <= 1.0f, "accent within range");
        CHECK(r + g + b > 0.0f, "accent is not black");
        CHECK(icon_registry_category_for_icon(c) >= 0, "category icon tint source");
    }
    {
        float r, g, b;
        const struct shell_theme *t = shell_theme_get();
        CHECK(t->focus_r >= 0.0f && t->focus_r <= 1.0f &&
              t->focus_g >= 0.0f && t->focus_g <= 1.0f &&
              t->focus_b >= 0.0f && t->focus_b <= 1.0f, "focus tint in range");
        shell_accent_apply("teal");
        shell_accent_rgb(SHELL_THEME_SLOT_GAMES, &r, &g, &b);
        CHECK(fabsf(r - 0.20f) < 0.02f && fabsf(g - 0.75f) < 0.02f &&
              fabsf(b - 0.65f) < 0.02f, "fixed teal accent tint");
        shell_accent_apply("auto");
    }
    shell_theme_apply("blue");
    shell_accent_apply("auto");

    if (failures == 0)
        printf("test_icons: all checks passed\n");
    return failures ? 1 : 0;
}

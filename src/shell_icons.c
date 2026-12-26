/**
 * shell_icons.c — S60 icon loader, theme tint and procedural fallback
 *
 * Loads assets/xmb/icons/<name>.png from the installed image path first,
 * then the repo-relative path. Category icons may still fall back to the
 * legacy Lucide PNG files. If every file is missing, an original procedural
 * glyph is drawn so the UI never shows a blank box.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_theme.h"
#include "icon_registry.h"
#include "shell_icons.h"
#include "shell_svg.h"
#include "raylib.h"
#include "playos/playos_logging.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static Texture2D s_textures[2][SHELL_ICON_COUNT];
static bool      s_attempted[2][SHELL_ICON_COUNT];

/* S116: named Lucide cache (Settings categories + shell icons not in the
 * 16-icon PlayOS registry, e.g. monitor/palette/bluetooth). */
#define LUCIDE_CACHE_MAX 40
struct lucide_cache_entry {
    char name[40];
    Texture2D tex;
    bool attempted;
};
static struct lucide_cache_entry s_lucide_cache[LUCIDE_CACHE_MAX];

static const char *const k_legacy_category[5] = {
    "gamepad-2", "settings", "wifi", "sliders", "power",
};

static Texture2D
load_svg_texture(const char *path)
{
    struct shell_svg_image img = { 0 };
    Image image = { 0 };
    Texture2D tex;

    if (!path || !path[0] || access(path, F_OK) != 0)
        return (Texture2D){ 0 };
    if (shell_svg_rasterize(path, 256, 256, &img) != 0)
        return (Texture2D){ 0 };

    image.data = img.rgba;
    image.width = img.width;
    image.height = img.height;
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    tex = LoadTextureFromImage(image);
    shell_svg_image_free(&img);
    return tex;
}

static Texture2D
load_lucide_texture(const char *name)
{
    int slot = -1;

    if (!name || !name[0])
        return (Texture2D){ 0 };
    for (int i = 0; i < LUCIDE_CACHE_MAX; i++) {
        if (s_lucide_cache[i].attempted &&
            strcmp(s_lucide_cache[i].name, name) == 0)
            return s_lucide_cache[i].tex;
        if (slot < 0 && !s_lucide_cache[i].attempted)
            slot = i;
    }
    if (slot < 0)
        return (Texture2D){ 0 };
    snprintf(s_lucide_cache[slot].name,
             sizeof(s_lucide_cache[slot].name), "%s", name);
    s_lucide_cache[slot].attempted = true;
    s_lucide_cache[slot].tex = (Texture2D){ 0 };
    {
        char inst[512], repo[512];
        Texture2D tex;

        icon_registry_lucide_svg_paths(name, inst, sizeof(inst),
                                       repo, sizeof(repo));
        tex = load_svg_texture(inst);
        if (tex.id == 0)
            tex = load_svg_texture(repo);
        if (tex.id == 0)
            PLAYOS_LOG_W("shell",
                         "lucide icon %s: SVG raster failed — using fallback",
                         name);
        s_lucide_cache[slot].tex = tex;
    }
    return s_lucide_cache[slot].tex;
}

static Texture2D
load_icon_texture(int id)
{
    int pack;

    if (id < 0 || id >= SHELL_ICON_COUNT)
        return (Texture2D){ 0 };
    pack = icon_registry_pack() == SHELL_ICON_PACK_PLAYOS ? 0 : 1;
    if (s_attempted[pack][id])
        return s_textures[pack][id];
    s_attempted[pack][id] = true;

    char installed[512], repo[512];
    char svg_installed[512], svg_repo[512];
    Texture2D tex = { 0 };
    const struct shell_icon_desc *d = icon_registry_get(id);

    if (pack == 1) {
        const char *ln = icon_registry_lucide_icon_name(id);
        if (ln)
            tex = load_lucide_texture(ln);
    }

    if (tex.id == 0) {
        icon_registry_svg_paths(id, svg_installed, sizeof(svg_installed),
                                svg_repo, sizeof(svg_repo));
        tex = load_svg_texture(svg_installed);
        if (tex.id == 0)
            tex = load_svg_texture(svg_repo);
        if (tex.id == 0 && (access(svg_installed, F_OK) == 0 ||
                            access(svg_repo, F_OK) == 0)) {
            PLAYOS_LOG_W("shell", "icon %s: SVG raster failed — using fallback",
                         d ? d->name : "?");
        }
    }

    if (tex.id == 0) {
        icon_registry_paths(id, installed, sizeof(installed),
                            repo, sizeof(repo));
        tex = LoadTexture(installed);
        if (tex.id == 0)
            tex = LoadTexture(repo);
    }

    if (tex.id == 0) {
        if (d && d->category >= 0 && d->category < 5) {
            char path[512];
            snprintf(path, sizeof(path),
                     "/usr/share/playos-shell/assets/media_bar/icons/%s.png",
                     k_legacy_category[d->category]);
            tex = LoadTexture(path);
            if (tex.id == 0) {
                snprintf(path, sizeof(path),
                         "assets/media_bar/icons/%s.png",
                         k_legacy_category[d->category]);
                tex = LoadTexture(path);
            }
        }
    }

    s_textures[pack][id] = tex;
    return tex;
}

static float
clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static void
draw_arc(float cx, float cy, float radius, float a0, float a1,
         float thick, float r, float g, float b, float alpha)
{
    const int segs = 14;
    float px = cx + cosf(a0) * radius;
    float py = cy + sinf(a0) * radius;
    for (int i = 1; i <= segs; i++) {
        float a = a0 + (a1 - a0) * (float)i / (float)segs;
        float x = cx + cosf(a) * radius;
        float y = cy + sinf(a) * radius;
        render_draw_line(px, py, x, y, thick, r, g, b, alpha);
        px = x;
        py = y;
    }
}

void
shell_icons_procedural(int icon_id, float x, float y, float size,
                       float r, float g, float b, float alpha)
{
    float s = size;
    float cx = x + s * 0.5f;
    float cy = y + s * 0.5f;
    float th = s * 0.075f;
    float al = clamp01(alpha);

    switch (icon_id) {
    case SHELL_ICON_GAMES:
        render_draw_rect_rounded_lines(x + s * 0.08f, y + s * 0.26f,
                                       s * 0.84f, s * 0.48f, s * 0.20f,
                                       th, r, g, b, al);
        render_draw_rect(cx - s * 0.22f, cy - th * 0.5f, s * 0.20f, th,
                         r, g, b, al);
        render_draw_rect(cx - s * 0.12f - th * 0.5f, cy - s * 0.10f, th,
                         s * 0.20f, r, g, b, al);
        render_draw_circle(cx + s * 0.20f, cy, s * 0.045f, r, g, b, al);
        render_draw_circle(cx + s * 0.31f, cy + s * 0.09f, s * 0.045f,
                           r, g, b, al);
        break;
    case SHELL_ICON_SETTINGS:
        for (int i = 0; i < 3; i++) {
            float ly = y + s * (0.26f + 0.24f * (float)i);
            render_draw_line(x + s * 0.12f, ly, x + s * 0.88f, ly, th,
                             r, g, b, al);
            render_draw_circle(x + s * (0.32f + 0.28f * (float)i), ly,
                               s * 0.085f, r, g, b, al);
        }
        break;
    case SHELL_ICON_NETWORK:
        draw_arc(cx, cy + s * 0.16f, s * 0.30f, -2.50f, -0.64f, th,
                 r, g, b, al);
        draw_arc(cx, cy + s * 0.16f, s * 0.20f, -2.50f, -0.64f, th,
                 r, g, b, al);
        draw_arc(cx, cy + s * 0.16f, s * 0.10f, -2.50f, -0.64f, th,
                 r, g, b, al);
        render_draw_circle(cx, cy + s * 0.24f, s * 0.05f, r, g, b, al);
        break;
    case SHELL_ICON_SYSTEM:
        for (int i = 0; i < 4; i++) {
            float bx = x + s * (i % 2 ? 0.54f : 0.12f);
            float by = y + s * (i / 2 ? 0.54f : 0.12f);
            render_draw_rect_rounded_lines(bx, by, s * 0.34f, s * 0.34f,
                                           s * 0.07f, th,
                                           r, g, b, al);
        }
        break;
    case SHELL_ICON_POWER:
        render_draw_triangle(cx + s * 0.06f, cy - s * 0.36f,
                             cx - s * 0.18f, cy + s * 0.06f,
                             cx + s * 0.04f, cy + s * 0.06f,
                             r, g, b, al);
        render_draw_triangle(cx + s * 0.06f, cy - s * 0.36f,
                             cx + s * 0.22f, cy + s * 0.04f,
                             cx + s * 0.04f, cy + s * 0.06f,
                             r, g, b, al);
        render_draw_triangle(cx - s * 0.06f, cy + s * 0.04f,
                             cx + s * 0.06f, cy + s * 0.04f,
                             cx - s * 0.02f, cy + s * 0.30f,
                             r, g, b, al);
        render_draw_triangle(cx + s * 0.06f, cy + s * 0.04f,
                             cx + s * 0.22f, cy + s * 0.04f,
                             cx - s * 0.02f, cy + s * 0.30f,
                             r, g, b, al);
        break;
    case SHELL_ICON_PROFILE:
    case SHELL_ICON_GUEST:
        draw_arc(cx, cy - s * 0.16f, s * 0.16f, 0.0f, 6.2831853f, th,
                 r, g, b, al);
        draw_arc(cx, cy + s * 0.30f, s * 0.24f, 3.45f, 5.98f, th,
                 r, g, b, al);
        if (icon_id == SHELL_ICON_GUEST)
            render_draw_line(x + s * 0.16f, cy + s * 0.29f,
                             x + s * 0.84f, cy + s * 0.29f, th * 0.7f,
                             r, g, b, al * 0.6f);
        break;
    case SHELL_ICON_ADD_USER:
        draw_arc(cx - s * 0.08f, cy - s * 0.16f, s * 0.15f, 0.0f, 6.2831853f,
                 th, r, g, b, al);
        draw_arc(cx - s * 0.08f, cy + s * 0.30f, s * 0.22f,
                 3.45f, 5.98f, th, r, g, b, al);
        render_draw_rect(cx + s * 0.16f, cy - s * 0.02f, th,
                         s * 0.30f, r, g, b, al);
        render_draw_rect(cx + s * 0.06f, cy + s * 0.10f, s * 0.30f, th,
                         r, g, b, al);
        break;
    case SHELL_ICON_SLEEP:
        draw_arc(cx, cy, s * 0.32f, 0.35f, 4.5f, th, r, g, b, al);
        draw_arc(cx + s * 0.10f, cy - s * 0.04f, s * 0.24f, 0.8f, 4.0f,
                 th, r, g, b, al);
        break;
    case SHELL_ICON_RESTART:
        draw_arc(cx, cy, s * 0.30f, -1.2f, 4.0f, th, r, g, b, al);
        render_draw_triangle(cx + s * 0.20f, cy - s * 0.34f,
                             cx + s * 0.34f, cy - s * 0.18f,
                             cx + s * 0.14f, cy - s * 0.16f,
                             r, g, b, al);
        break;
    case SHELL_ICON_SHUTDOWN:
        render_draw_rect(cx - th * 0.5f, y + s * 0.14f, th, s * 0.36f,
                         r, g, b, al);
        draw_arc(cx, cy + s * 0.06f, s * 0.28f, -1.0f, 4.14f, th,
                 r, g, b, al);
        break;
    case SHELL_ICON_SEARCH:
        draw_arc(cx - s * 0.08f, cy - s * 0.08f, s * 0.22f, 0.0f, 6.2831853f,
                 th, r, g, b, al);
        render_draw_line(cx + s * 0.08f, cy + s * 0.08f,
                         cx + s * 0.30f, cy + s * 0.30f, th,
                         r, g, b, al);
        break;
    case SHELL_ICON_SORT:
        render_draw_rect(x + s * 0.14f, y + s * 0.24f, s * 0.68f, th,
                         r, g, b, al);
        render_draw_rect(x + s * 0.14f, y + s * 0.44f, s * 0.48f, th,
                         r, g, b, al);
        render_draw_rect(x + s * 0.14f, y + s * 0.64f, s * 0.32f, th,
                         r, g, b, al);
        render_draw_triangle(x + s * 0.78f, y + s * 0.58f,
                             x + s * 0.88f, y + s * 0.74f,
                             x + s * 0.68f, y + s * 0.74f,
                             r, g, b, al);
        break;
    case SHELL_ICON_LAUNCH:
        render_draw_triangle(x + s * 0.26f, y + s * 0.14f,
                             x + s * 0.82f, cy,
                             x + s * 0.26f, y + s * 0.86f,
                             r, g, b, al);
        break;
    case SHELL_ICON_FAVORITE:
        render_draw_circle(x + s * 0.34f, y + s * 0.36f, s * 0.17f,
                           r, g, b, al);
        render_draw_circle(x + s * 0.66f, y + s * 0.36f, s * 0.17f,
                           r, g, b, al);
        render_draw_triangle(x + s * 0.17f, y + s * 0.44f,
                             x + s * 0.83f, y + s * 0.44f,
                             cx, y + s * 0.86f, r, g, b, al);
        break;
    case SHELL_ICON_SCREENSHOT:
        render_draw_rect_rounded_lines(x + s * 0.10f, y + s * 0.24f,
                                       s * 0.80f, s * 0.56f, s * 0.11f,
                                       th, r, g, b, al);
        draw_arc(cx, cy + s * 0.04f, s * 0.15f, 0.0f, 6.2831853f, th,
                 r, g, b, al);
        render_draw_rect(x + s * 0.30f, y + s * 0.12f, s * 0.40f,
                         s * 0.16f, r, g, b, al);
        break;
    default:
        render_draw_rect_rounded_lines(x + s * 0.14f, y + s * 0.14f,
                                       s * 0.72f, s * 0.72f, s * 0.12f,
                                       th, r, g, b, al);
        break;
    }
}

void
shell_icons_draw_icon(struct playos_shell *s, int icon_id,
                      float x, float y, float size,
                      float r, float g, float b, float alpha)
{
    (void)s;
    if (size <= 0.0f || alpha <= 0.0f)
        return;
    Texture2D tex = load_icon_texture(icon_id);
    if (tex.id != 0) {
        Rectangle src = { 0.0f, 0.0f, (float)tex.width, (float)tex.height };
        Rectangle dst = { x, y, size, size };
        Color tint = {
            (unsigned char)(clamp01(r) * 255.0f),
            (unsigned char)(clamp01(g) * 255.0f),
            (unsigned char)(clamp01(b) * 255.0f),
            (unsigned char)(clamp01(alpha) * 255.0f)
        };
        DrawTexturePro(tex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
        return;
    }
    shell_icons_procedural(icon_id, x, y, size, r, g, b, alpha);
}

int
shell_icons_draw_lucide(const char *name, float x, float y, float size,
                        float r, float g, float b, float alpha)
{
    Texture2D tex;
    Rectangle src, dst;
    Color tint;

    if (!name || size <= 0.0f || alpha <= 0.0f)
        return 0;
    tex = load_lucide_texture(name);
    if (tex.id == 0)
        return 0;
    src = (Rectangle){ 0.0f, 0.0f, (float)tex.width, (float)tex.height };
    dst = (Rectangle){ x, y, size, size };
    tint = (Color){
        (unsigned char)(clamp01(r) * 255.0f),
        (unsigned char)(clamp01(g) * 255.0f),
        (unsigned char)(clamp01(b) * 255.0f),
        (unsigned char)(clamp01(alpha) * 255.0f)
    };
    DrawTexturePro(tex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    return 1;
}

/* Category-slot icon helper: resolves through the registry and procedural
 * fallback, tinting with the active theme focus colour. */
void
shell_icons_draw_category_icon(int category, float x, float y, float size,
                        float alpha)
{
    const struct shell_theme *t = shell_theme_get();
    int icon = icon_registry_category_for_icon(category);
    if (icon < 0)
        icon = SHELL_ICON_GAMES;
    if (alpha > 0.80f) {
        render_draw_circle(x + size * 0.5f, y + size * 0.5f,
                           size * 0.56f, t->accent_r, t->accent_g,
                           t->accent_b, 0.10f * alpha);
    }
    shell_icons_draw_icon(NULL, icon, x, y, size,
                          t->focus_r, t->focus_g, t->focus_b, alpha);
}

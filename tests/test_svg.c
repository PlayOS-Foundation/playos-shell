/**
 * test_svg.c — host tests for the SVG rasterizer (Sprint 76)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_svg.h"

#include <stdio.h>
#include <string.h>

#ifndef PLAYOS_SVG_FIXTURE_DIR
#define PLAYOS_SVG_FIXTURE_DIR "tests/fixtures"
#endif

#ifndef PLAYOS_ICON_ASSET_DIR
#define PLAYOS_ICON_ASSET_DIR "assets/xmb/icons"
#endif

#ifndef PLAYOS_BOOT_LOGO_SVG
#define PLAYOS_BOOT_LOGO_SVG "assets/xmb/boot/playos-logo.svg"
#endif

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", (msg), __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static const unsigned char *
pixel(const struct shell_svg_image *img, int x, int y)
{
    return img->rgba + ((size_t)y * (size_t)img->width + (size_t)x) * 4u;
}

static void
fixture(char *path, size_t cap, const char *name)
{
    snprintf(path, cap, "%s/%s", PLAYOS_SVG_FIXTURE_DIR, name);
}

int
main(void)
{
    struct shell_svg_image img;
    char path[512];
    const unsigned char *p;

    fixture(path, sizeof(path), "solid.svg");
    CHECK(shell_svg_rasterize(path, 64, 64, &img) == 0, "solid loads");
    CHECK(img.width == 64 && img.height == 64, "solid dimensions");
    CHECK(img.rgba != NULL, "solid pixels allocated");
    if (img.rgba) {
        p = pixel(&img, 32, 32);
        CHECK(p[0] == 255 && p[1] == 255 && p[2] == 255 && p[3] == 255,
              "solid centre is opaque white");
        p = pixel(&img, 0, 0);
        CHECK(p[3] == 0, "solid corner is transparent");
    }
    shell_svg_image_free(&img);
    CHECK(img.rgba == NULL && img.width == 0 && img.height == 0,
          "free clears image");

    /* Straight-alpha channel order/unpremultiplication. */
    fixture(path, sizeof(path), "straight.svg");
    CHECK(shell_svg_rasterize(path, 64, 64, &img) == 0, "straight loads");
    if (img.rgba) {
        p = pixel(&img, 16, 32);
        CHECK(p[0] > 240 && p[1] < 15 && p[2] < 15 && p[3] > 240,
              "full red keeps channel order");
        p = pixel(&img, 48, 32);
        CHECK(p[0] > 230 && p[1] > 230 && p[2] > 230,
              "half-alpha white is unpremultiplied RGB");
        CHECK(p[3] >= 100 && p[3] <= 155,
              "half-alpha coverage is ~128");
        p = pixel(&img, 0, 0);
        CHECK(p[3] == 0, "straight corner transparent");
    }
    shell_svg_image_free(&img);

    /* Requested output size is honored. */
    fixture(path, sizeof(path), "solid.svg");
    CHECK(shell_svg_rasterize(path, 128, 128, &img) == 0,
          "128px rasterizes");
    CHECK(img.width == 128 && img.height == 128, "128px dimensions");
    shell_svg_image_free(&img);

    /* S116: every vendored Lucide SVG parses with white strokes (the loader
     * tints alpha textures at draw time). */
    {
        static const char *const lucide[33] = {
            "monitor", "palette", "volume-2", "gamepad-2", "bluetooth",
            "zap", "wifi", "hard-drive", "settings", "layout-grid",
            "user", "user-round", "user-plus", "moon", "rotate-cw",
            "power", "search", "arrow-down-up", "play", "heart", "camera",
            "server", "monitor-play", "audio-lines", "tv", "film",
            "circle-play", "list-video", "headphones", "download", "cloud",
            "cast", "store"
        };
        for (int i = 0; i < 33; i++) {
            int visible = 0, white = 0;
            unsigned char *px;
            snprintf(path, sizeof(path), "%s/lucide/%s.svg",
                     PLAYOS_ICON_ASSET_DIR, lucide[i]);
            if (shell_svg_rasterize(path, 256, 256, &img) != 0) {
                fprintf(stderr, "FAIL: lucide SVG failed: %s\n", lucide[i]);
                failures++;
                continue;
            }
            for (px = img.rgba; px && px < img.rgba + (size_t)img.width *
                 (size_t)img.height * 4u; px += 4) {
                if (px[3] > 16) {
                    visible++;
                    if (px[0] > 200 && px[1] > 200 && px[2] > 200)
                        white++;
                }
            }
            if (visible < 50 || white < 50) {
                fprintf(stderr, "FAIL: lucide SVG nearly empty/black: %s (%d/%d)\n",
                        lucide[i], visible, white);
                failures++;
            }
            shell_svg_image_free(&img);
        }
    }

    /* Every shipped icon SVG parses and produces visible alpha. */
    {
        static const char *const names[16] = {
            "games", "settings", "network", "system", "power", "profile",
            "guest", "add-user", "sleep", "restart", "shutdown", "search",
            "sort", "launch", "favorite", "screenshot"
        };
        for (int i = 0; i < 16; i++) {
            int opaque = 0;
            unsigned char *px;
            snprintf(path, sizeof(path), "%s/%s.svg",
                     PLAYOS_ICON_ASSET_DIR, names[i]);
            if (shell_svg_rasterize(path, 256, 256, &img) != 0) {
                fprintf(stderr, "FAIL: icon SVG failed: %s\n", names[i]);
                failures++;
                continue;
            }
            CHECK(img.width == 256 && img.height == 256,
                  "icon SVG dimensions");
            for (px = img.rgba; px && px < img.rgba + (size_t)img.width *
                 (size_t)img.height * 4u; px += 4) {
                if (px[3] > 16)
                    opaque++;
            }
            if (opaque < 50) {
                fprintf(stderr, "FAIL: icon SVG nearly empty: %s (%d)\n",
                        names[i], opaque);
                failures++;
            }
            shell_svg_image_free(&img);
        }
    }

    /* Boot splash logo renders with color (gradients/paths). */
    CHECK(shell_svg_rasterize(PLAYOS_BOOT_LOGO_SVG, 512, 410, &img) == 0,
          "boot logo SVG rasterizes");
    if (img.rgba) {
        int opaque = 0, colored = 0;
        unsigned char *px;
        CHECK(img.width == 512 && img.height == 410,
              "boot logo dimensions");
        for (px = img.rgba; px < img.rgba + (size_t)img.width *
             (size_t)img.height * 4u; px += 4) {
            if (px[3] > 32)
                opaque++;
            if (px[3] > 32 && (px[0] > 80 || px[2] > 120))
                colored++;
        }
        CHECK(opaque > 1000, "boot logo has visible pixels");
        CHECK(colored > 1000, "boot logo has gradient/color pixels");
    }
    shell_svg_image_free(&img);

    /* Error paths are clean and bounded. */
    fixture(path, sizeof(path), "malformed.svg");
    CHECK(shell_svg_rasterize(path, 64, 64, &img) < 0,
          "malformed SVG fails");
    CHECK(img.rgba == NULL && img.width == 0, "malformed leaves zero image");

    CHECK(shell_svg_rasterize("tests/fixtures/does-not-exist.svg",
                              64, 64, &img) < 0, "missing file fails");

    fixture(path, sizeof(path), "solid.svg");
    CHECK(shell_svg_rasterize(path, 0, 64, &img) < 0, "zero width rejected");
    CHECK(shell_svg_rasterize(path, -1, 64, &img) < 0,
          "negative height rejected");
    CHECK(shell_svg_rasterize(path, 2048, 64, &img) < 0,
          "oversized width rejected");
    CHECK(shell_svg_rasterize(NULL, 64, 64, &img) < 0, "null path rejected");
    CHECK(shell_svg_rasterize(path, 64, 64, NULL) < 0, "null out rejected");

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("svg: all checks passed\n");
    return 0;
}

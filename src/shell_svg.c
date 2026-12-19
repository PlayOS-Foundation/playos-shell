/**
 * shell_svg.c — pure-C SVG-to-RGBA rasterizer (Sprint 76)
 *
 * PlutoVG stores premultiplied native-endian ARGB32 (0xAARRGGBB); the output
 * here is tightly packed straight-alpha RGBA8 for Raylib image/texture upload.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_svg.h"

#include <plutovg.h>
#include <plutosvg.h>

#include <stdlib.h>
#include <string.h>

int
shell_svg_rasterize(const char *path, int width, int height,
                    struct shell_svg_image *out)
{
    plutosvg_document_t *doc;
    plutovg_surface_t *surface;
    const unsigned char *src;
    unsigned char *dst;
    int sw, sh, stride, y;

    if (out)
        memset(out, 0, sizeof(*out));
    if (!path || !path[0] || !out || width <= 0 || height <= 0 ||
        width > SHELL_SVG_MAX_DIM || height > SHELL_SVG_MAX_DIM)
        return -1;

    doc = plutosvg_document_load_from_file(path, (float)width, (float)height);
    if (!doc)
        return -2;
    surface = plutosvg_document_render_to_surface(doc, NULL, width, height,
                                                  NULL, NULL, NULL);
    plutosvg_document_destroy(doc);
    if (!surface)
        return -3;

    sw = plutovg_surface_get_width(surface);
    sh = plutovg_surface_get_height(surface);
    stride = plutovg_surface_get_stride(surface);
    src = plutovg_surface_get_data(surface);
    if (sw <= 0 || sh <= 0 || sw > SHELL_SVG_MAX_DIM ||
        sh > SHELL_SVG_MAX_DIM || !src || stride <= 0) {
        plutovg_surface_destroy(surface);
        return -3;
    }

    dst = malloc((size_t)sw * (size_t)sh * 4u);
    if (!dst) {
        plutovg_surface_destroy(surface);
        return -4;
    }
    for (y = 0; y < sh; y++) {
        if (stride < sw * 4) {
            free(dst);
            plutovg_surface_destroy(surface);
            return -3;
        }
        plutovg_convert_argb_to_rgba(dst + (size_t)y * (size_t)sw * 4u,
                                     src + (size_t)y * (size_t)stride,
                                     sw, 1, sw * 4);
    }
    plutovg_surface_destroy(surface);

    out->width = sw;
    out->height = sh;
    out->rgba = dst;
    return 0;
}

void
shell_svg_image_free(struct shell_svg_image *img)
{
    if (!img)
        return;
    free(img->rgba);
    memset(img, 0, sizeof(*img));
}

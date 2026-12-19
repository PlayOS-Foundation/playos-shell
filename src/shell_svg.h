/**
 * shell_svg.h — pure-C SVG-to-RGBA rasterizer (Sprint 76)
 *
 * Wraps vendored PlutoVG/PlutoSVG for static shell assets. Output is tightly
 * packed, straight-alpha RGBA8 (width * 4 bytes per row); ownership transfers
 * to the caller and must be released with shell_svg_image_free().
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_SVG_H
#define PLAYOS_SHELL_SVG_H

#include <stddef.h>

#define SHELL_SVG_MAX_DIM 1024

struct shell_svg_image {
    int width;
    int height;
    unsigned char *rgba;
};

/* Rasterize `path` into `out` at width x height. Returns 0 on success or a
 * negative error (invalid args/dimensions, load/parse failure, render or
 * allocation failure). `out` is zeroed on every path. */
int shell_svg_rasterize(const char *path, int width, int height,
                        struct shell_svg_image *out);

void shell_svg_image_free(struct shell_svg_image *img);

#endif /* PLAYOS_SHELL_SVG_H */

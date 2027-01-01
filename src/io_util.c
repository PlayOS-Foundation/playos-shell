/**
 * io_util.c — pure helpers for shell I/O caches (P1-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "io_util.h"

#include <stdio.h>
#include <string.h>

int
shell_tail_parse(const char *buf, char lines[][SHELL_TAIL_LINE_LEN],
                 int max_lines)
{
    char ring[SHELL_TAIL_MAX_LINES][SHELL_TAIL_LINE_LEN];
    int idx = 0, count = 0;
    const char *p;

    if (!buf || !lines || max_lines <= 0)
        return 0;
    if (max_lines > SHELL_TAIL_MAX_LINES)
        max_lines = SHELL_TAIL_MAX_LINES;

    p = buf;
    while (*p) {
        const char *q;
        size_t len;

        while (*p == '\n')
            p++;
        if (!*p)
            break;
        q = p;
        while (*q && *q != '\n')
            q++;
        len = (size_t)(q - p);
        if (len >= SHELL_TAIL_LINE_LEN)
            len = SHELL_TAIL_LINE_LEN - 1;
        memcpy(ring[idx], p, len);
        ring[idx][len] = '\0';
        idx = (idx + 1) % max_lines;
        if (count < max_lines)
            count++;
        p = q;
    }

    {
        int start = count < max_lines ? 0 : idx;
        for (int i = 0; i < count; i++) {
            int pos = (start + i) % max_lines;
            memcpy(lines[i], ring[pos], SHELL_TAIL_LINE_LEN);
        }
    }
    return count;
}

void
shell_format_free_space_gb(unsigned long long bytes, char *out, size_t outsz)
{
    unsigned long long gb;

    if (!out || outsz == 0)
        return;
    gb = bytes / (1024ULL * 1024ULL * 1024ULL);
    snprintf(out, outsz, "%llu GB Free", gb);
}

void
shell_bundle_version_from_path(const char *path, char *out, size_t outsz)
{
    const char *base;
    size_t len;

    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (!path)
        return;
    base = strrchr(path, '/');
    base = base ? base + 1 : path;
    len = strlen(base);
    if (len > 8 && strcmp(base + len - 8, ".playosb") == 0)
        len -= 8;
    if (len >= outsz)
        len = outsz - 1;
    memcpy(out, base, len);
    out[len] = '\0';
}

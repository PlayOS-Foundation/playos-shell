/**
 * gallery_scan.c — pure screenshot name parsing and ordering (Sprint 38)
 *
 * SPDX-License-Identifier: MIT
 */

#include "gallery_scan.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GALLERY_SCAN_MAX 4096

int
gallery_parse_name(const char *name, long *epoch, long *msec)
{
    static const char prefix[] = "playos-";
    static const char suffix[] = ".png";
    const char *p;
    long e = 0, ms = 0;

    if (!name || strncmp(name, prefix, sizeof(prefix) - 1) != 0)
        return -1;
    p = name + sizeof(prefix) - 1;

    if (*p < '0' || *p > '9')
        return -1;
    while (*p >= '0' && *p <= '9') {
        e = e * 10 + (*p - '0');
        if (e > 9999999999L)
            return -1;
        p++;
    }

    if (*p != '.')
        return -1;
    p++;

    if (*p < '0' || *p > '9')
        return -1;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
        ms = ms * 10 + (*p - '0');
        if (++digits > 9)
            return -1;
        p++;
    }

    if (strcmp(p, suffix) != 0)
        return -1;

    if (e <= 0)
        return -1;
    if (epoch)
        *epoch = e;
    if (msec)
        *msec = ms;
    return 0;
}

static int
newest_first(const void *a, const void *b)
{
    const struct gallery_entry *x = a;
    const struct gallery_entry *y = b;

    if (x->epoch != y->epoch)
        return x->epoch < y->epoch ? 1 : -1;
    if (x->msec != y->msec)
        return x->msec < y->msec ? 1 : -1;
    return strcmp(y->name, x->name);
}

int
gallery_scan(const char *dir, struct gallery_entry *out, int max,
             int *truncated)
{
    DIR *d;
    struct dirent *e;
    struct gallery_entry *all;
    int n = 0, valid = 0;

    if (truncated)
        *truncated = 0;
    if (!dir || !out || max <= 0)
        return -1;

    d = opendir(dir);
    if (!d)
        return -1;

    all = malloc(sizeof(*all) * GALLERY_SCAN_MAX);
    if (!all) {
        closedir(d);
        return -1;
    }

    while ((e = readdir(d)) != NULL && n < GALLERY_SCAN_MAX) {
        long epoch, msec;

        if (e->d_name[0] == '.')
            continue;
        if (gallery_parse_name(e->d_name, &epoch, &msec) != 0)
            continue;

        snprintf(all[n].name, sizeof(all[n].name), "%s", e->d_name);
        all[n].epoch = epoch;
        all[n].msec = msec;
        n++;
    }
    closedir(d);

    valid = n;
    if (valid > 1)
        qsort(all, (size_t)valid, sizeof(*all), newest_first);

    if (valid > max) {
        valid = max;
        if (truncated)
            *truncated = 1;
    }

    memcpy(out, all, sizeof(*out) * (size_t)valid);
    free(all);
    return valid;
}

int
gallery_clamp(int cursor, int count)
{
    if (count <= 0)
        return 0;
    if (cursor < 0)
        return 0;
    if (cursor >= count)
        return count - 1;
    return cursor;
}

int
gallery_page_for(int cursor)
{
    return cursor < 0 ? 0 : cursor / 6;
}

int
gallery_page_count(int count)
{
    return (count + 5) / 6;
}

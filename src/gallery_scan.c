/**
 * gallery_scan.c — pure screenshot name parsing and ordering (Sprint 38)
 *
 * SPDX-License-Identifier: MIT
 */

#define _DEFAULT_SOURCE 1
#include "gallery_scan.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define GALLERY_SCAN_MAX 4096

static void
join_path(char *dst, size_t dstsz, const char *a, const char *b)
{
    size_t pos = 0;

    if (dstsz == 0)
        return;
    while (a && *a && pos + 1 < dstsz)
        dst[pos++] = *a++;
    if (pos + 1 < dstsz)
        dst[pos++] = '/';
    while (b && *b && pos + 1 < dstsz)
        dst[pos++] = *b++;
    dst[pos] = '\0';
}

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

static int
collect_dir(const char *dir, const char *album,
            struct gallery_entry *all, int *n)
{
    DIR *d = opendir(dir);
    struct dirent *e;

    if (!d)
        return -1;
    while ((e = readdir(d)) != NULL && *n < GALLERY_SCAN_MAX) {
        long epoch, msec;
        if (e->d_name[0] == '.')
            continue;
        if (gallery_parse_name(e->d_name, &epoch, &msec) != 0)
            continue;
        snprintf(all[*n].name, sizeof(all[*n].name), "%.*s",
                 (int)(sizeof(all[*n].name) - 1), e->d_name);
        snprintf(all[*n].album, sizeof(all[*n].album), "%.*s",
                 (int)(sizeof(all[*n].album) - 1), album ? album : "");
        all[*n].epoch = epoch;
        all[*n].msec = msec;
        (*n)++;
    }
    closedir(d);
    return 0;
}

int
gallery_scan_album(const char *root, const char *album,
                   struct gallery_entry *out, int max, int *truncated)
{
    struct gallery_entry *all;
    char dir[512];
    int n = 0, valid;

    if (truncated)
        *truncated = 0;
    if (!root || !out || max <= 0)
        return -1;
    if (album && album[0]) {
        if (!gallery_album_name_valid(album))
            return -1;
        join_path(dir, sizeof(dir), root, album);
    } else {
        snprintf(dir, sizeof(dir), "%.*s",
                 (int)(sizeof(dir) - 1), root);
    }

    all = malloc(sizeof(*all) * GALLERY_SCAN_MAX);
    if (!all)
        return -1;
    if (collect_dir(dir, album && album[0] ? album : "", all, &n) != 0) {
        free(all);
        return -1;
    }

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
gallery_scan(const char *root, struct gallery_entry *out, int max,
             int *truncated)
{
    struct gallery_entry *all;
    char albums[256][GALLERY_ALBUM_NAME_MAX];
    int n = 0, valid, na;

    if (truncated)
        *truncated = 0;
    if (!root || !out || max <= 0)
        return -1;

    all = malloc(sizeof(*all) * GALLERY_SCAN_MAX);
    if (!all)
        return -1;
    if (collect_dir(root, "", all, &n) != 0) {
        free(all);
        return -1;
    }
    na = gallery_list_albums(root, albums, 256);
    for (int i = 0; i < na && n < GALLERY_SCAN_MAX; i++) {
        char dir[512];
        join_path(dir, sizeof(dir), root, albums[i]);
        (void)collect_dir(dir, albums[i], all, &n);
    }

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
gallery_album_name_valid(const char *name)
{
    size_t len;

    if (!name)
        return 0;
    len = strlen(name);
    if (len < 1 || len > GALLERY_ALBUM_MAX_LEN)
        return 0;
    if (name[0] == '.' || name[0] == ' ' || name[len - 1] == ' ')
        return 0;
    if (strcmp(name, "All Screenshots") == 0)
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7f || c == '/' || c == '\\')
            return 0;
    }
    return 1;
}

static int
album_name_cmp(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int
gallery_list_albums(const char *root,
                    char albums[][GALLERY_ALBUM_NAME_MAX], int max)
{
    DIR *d;
    struct dirent *e;
    int n = 0;

    if (!root || !albums || max <= 0)
        return 0;
    d = opendir(root);
    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL && n < max) {
        char path[512];
        struct stat st;
        if (!gallery_album_name_valid(e->d_name))
            continue;
        join_path(path, sizeof(path), root, e->d_name);
        if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) ||
            S_ISLNK(st.st_mode))
            continue;
        snprintf(albums[n], GALLERY_ALBUM_NAME_MAX, "%.*s",
                 GALLERY_ALBUM_NAME_MAX - 1, e->d_name);
        n++;
    }
    closedir(d);
    if (n > 1)
        qsort(albums, (size_t)n, GALLERY_ALBUM_NAME_MAX, album_name_cmp);
    return n;
}

/* P3-S1 pure path/name helpers. */
void
gallery_trim_name(const char *in, char *out, size_t out_sz)
{
    const char *s = in ? in : "";
    const char *e;
    size_t n;

    if (!out || out_sz == 0)
        return;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' ||
                     e[-1] == '\r' || e[-1] == '\n'))
        e--;
    n = (size_t)(e - s);
    if (n >= out_sz)
        n = out_sz - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

int
gallery_album_name_normalize(const char *raw, char *out, size_t out_sz)
{
    if (!out || out_sz == 0)
        return 0;
    out[0] = '\0';
    if (!raw)
        return 0;
    gallery_trim_name(raw, out, out_sz);
    return gallery_album_name_valid(out) ? 1 : 0;
}

void
gallery_entry_path(const char *root, const char *album, const char *name,
                   char *out, size_t out_sz)
{
    if (!out || out_sz == 0)
        return;
    if (!root)
        root = "";
    if (!album)
        album = "";
    if (!name)
        name = "";
    if (album[0])
        snprintf(out, out_sz, "%s/%s/%s", root, album, name);
    else
        snprintf(out, out_sz, "%s/%s", root, name);
}

void
gallery_album_path(const char *root, const char *album, char *out,
                   size_t out_sz)
{
    if (!out || out_sz == 0)
        return;
    snprintf(out, out_sz, "%s/%s", root ? root : "", album ? album : "");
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

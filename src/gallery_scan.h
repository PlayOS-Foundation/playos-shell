/**
 * gallery_scan.h — pure screenshot name parsing and ordering (Sprint 38)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_GALLERY_SCAN_H
#define PLAYOS_GALLERY_SCAN_H

#include <stddef.h>

#define GALLERY_NAME_MAX 64
#define GALLERY_ALBUM_NAME_MAX 64
#define GALLERY_ALBUM_MAX_LEN 32

struct gallery_entry {
    char name[GALLERY_NAME_MAX];
    char album[GALLERY_ALBUM_NAME_MAX];  /* "" = unfiled in root */
    long epoch;
    long msec;
};

/* Strictly parses "playos-<epoch>.<msec>.png"; 0 on success. */
int gallery_parse_name(const char *name, long *epoch, long *msec);

/* Scans dir, keeps the newest `max` entries by (epoch, msec), newest first.
 * `truncated` is set when more valid files existed than max.
 * Returns the number of entries written (0..max), or -1 on a directory error. */
int gallery_scan(const char *dir, struct gallery_entry *out, int max,
                 int *truncated);

/* 1 when `name` is a safe album directory name (1..32 bytes, no control
 * characters or path separators, no leading dot, not the reserved
 * "All Screenshots" pseudo-scope). */
int gallery_album_name_valid(const char *name);

/* Scans one album directory under root (album == NULL/"" scans root only).
 * Newest first; -1 when the directory cannot be opened. */
int gallery_scan_album(const char *root, const char *album,
                       struct gallery_entry *out, int max, int *truncated);

/* Lists valid album directories directly under root, sorted alphabetically. */
int gallery_list_albums(const char *root,
                        char albums[][GALLERY_ALBUM_NAME_MAX], int max);

/* P3-S1 pure path/name helpers. */
void gallery_trim_name(const char *in, char *out, size_t out_sz);
int gallery_album_name_normalize(const char *raw, char *out, size_t out_sz);
void gallery_entry_path(const char *root, const char *album, const char *name,
                        char *out, size_t out_sz);
void gallery_album_path(const char *root, const char *album, char *out,
                        size_t out_sz);

int gallery_clamp(int cursor, int count);
int gallery_page_for(int cursor);
int gallery_page_count(int count);

#endif /* PLAYOS_GALLERY_SCAN_H */

/**
 * gallery_scan.h — pure screenshot name parsing and ordering (Sprint 38)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_GALLERY_SCAN_H
#define PLAYOS_GALLERY_SCAN_H

#define GALLERY_NAME_MAX 64

struct gallery_entry {
    char name[GALLERY_NAME_MAX];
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

int gallery_clamp(int cursor, int count);
int gallery_page_for(int cursor);
int gallery_page_count(int count);

#endif /* PLAYOS_GALLERY_SCAN_H */

/**
 * timezone.h — IANA time zone list and display helpers (Sprint 49)
 *
 * The shell owns presentation; the system clock stays UTC (ADR-0019). The list
 * is curated rather than a browser over /usr/share/zoneinfo: it fits one screen
 * and every entry is known to exist in the image.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_TIMEZONE_H
#define PLAYOS_TIMEZONE_H

#include <stddef.h>
#include <time.h>

/* Curated zone ids, in display order. */
int         tz_count(void);
const char *tz_id(int index);

/* 1 when the id is one of the shipped zones (or "UTC"). */
int tz_valid(const char *id);

/* Offset of `id` from UTC at `when`, in minutes east. 0 for an unknown id. */
int tz_offset_min(const char *id, time_t when);

/* "UTC+02:00" — for the row value and the clock label. */
void tz_offset_label(const char *id, char *out, size_t out_sz);

/* "Europe/Athens" → "Athens"; "America/New_York" → "New York". */
void tz_city_label(const char *id, char *out, size_t out_sz);

#endif /* PLAYOS_TIMEZONE_H */

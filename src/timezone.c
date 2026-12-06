/**
 * timezone.c — IANA time zone list and display helpers (Sprint 49)
 *
 * Offsets come from the C library, never from arithmetic: set TZ, let
 * localtime_r() apply the zone and its DST rule, restore TZ. That is the whole
 * point of shipping tzdata (ADR-0019).
 *
 * SPDX-License-Identifier: MIT
 */

#define _GNU_SOURCE
#include "timezone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Ordered so the list reads like a PS Vita one: UTC first, then west-to-east
 * through Europe, the Americas, Asia and Oceania, Africa last. */
static const char *const k_zones[] = {
    "UTC",
    "Europe/London", "Europe/Lisbon", "Europe/Paris", "Europe/Berlin",
    "Europe/Madrid", "Europe/Rome", "Europe/Amsterdam", "Europe/Stockholm",
    "Europe/Warsaw", "Europe/Athens", "Europe/Helsinki", "Europe/Bucharest",
    "Europe/Istanbul", "Europe/Moscow",
    "America/Sao_Paulo", "America/New_York", "America/Toronto",
    "America/Chicago", "America/Denver", "America/Los_Angeles",
    "Asia/Dubai", "Asia/Kolkata", "Asia/Singapore", "Asia/Shanghai",
    "Asia/Tokyo", "Asia/Seoul",
    "Australia/Perth", "Australia/Sydney", "Pacific/Auckland",
    "Africa/Johannesburg", "Africa/Cairo",
};

#define ZONE_COUNT ((int)(sizeof(k_zones) / sizeof(k_zones[0])))

int
tz_count(void)
{
    return ZONE_COUNT;
}

const char *
tz_id(int index)
{
    if (index < 0 || index >= ZONE_COUNT)
        return "UTC";
    return k_zones[index];
}

int
tz_valid(const char *id)
{
    if (!id || !id[0])
        return 0;
    for (int i = 0; i < ZONE_COUNT; i++)
        if (strcmp(id, k_zones[i]) == 0)
            return 1;
    return 0;
}

/* Run `fn(when)` with TZ set to `id`, restoring the previous TZ afterwards.
 * localtime_r() is the only thing that knows the DST rule for a given instant. */
static void
with_zone(const char *id, time_t when, struct tm *out, int *ok)
{
    const char *saved = getenv("TZ");
    char saved_copy[64];

    saved_copy[0] = '\0';
    if (saved)
        snprintf(saved_copy, sizeof(saved_copy), "%s", saved);

    if (id && id[0])
        setenv("TZ", id, 1);
    else
        setenv("TZ", "UTC", 1);
    tzset();

    *ok = (localtime_r(&when, out) != NULL);

    if (saved_copy[0])
        setenv("TZ", saved_copy, 1);
    else
        unsetenv("TZ");
    tzset();
}

int
tz_offset_min(const char *id, time_t when)
{
    struct tm lt;
    int ok = 0;
    int diff;

    if (!tz_valid(id))
        return 0;

    with_zone(id, when, &lt, &ok);
    if (!ok)
        return 0;

    {
        struct tm gt;

        if (gmtime_r(&when, &gt) == NULL)
            return 0;

        diff = (lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec) -
               (gt.tm_hour * 3600 + gt.tm_min * 60 + gt.tm_sec);

        /* Same wall-clock day is not guaranteed: wrap into ±12 h. */
        if (diff > 12 * 3600)
            diff -= 24 * 3600;
        else if (diff < -12 * 3600)
            diff += 24 * 3600;
    }

    return diff / 60;
}

void
tz_offset_label(const char *id, char *out, size_t out_sz)
{
    int off = tz_offset_min(id, time(NULL));
    char sign = off < 0 ? '-' : '+';
    int abs_off = off < 0 ? -off : off;

    snprintf(out, out_sz, "UTC%c%02d:%02d", sign, abs_off / 60, abs_off % 60);
}

void
tz_city_label(const char *id, char *out, size_t out_sz)
{
    const char *slash;
    size_t j = 0;

    if (!id || !id[0]) {
        snprintf(out, out_sz, "UTC");
        return;
    }

    slash = strrchr(id, '/');
    slash = slash ? slash + 1 : id;

    for (size_t i = 0; slash[i] && j + 1 < out_sz; i++) {
        if (slash[i] == '_') {
            out[j++] = ' ';
            continue;
        }
        out[j++] = slash[i];
    }
    out[j] = '\0';
}

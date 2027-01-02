/* SPDX-License-Identifier: MIT */
/*
 * tests/test_timezone.c — IANA zone helpers (Sprint 49)
 *
 * The point of shipping tzdata is that DST comes from the zone, not from us, so
 * the assertions are about two dates in the same zone disagreeing by an hour.
 * Skips cleanly on a host without zoneinfo.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "timezone.h"

static time_t
utc_date(int year, int month, int day)
{
    struct tm tm;

    memset(&tm, 0, sizeof(tm));
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    return timegm(&tm);
}

int
main(void)
{
    time_t winter, summer;

    if (access("/usr/share/zoneinfo/Europe/Athens", R_OK) != 0) {
        printf("test_timezone: SKIP (no zoneinfo on this host)\n");
        return 0;
    }

    winter = utc_date(2026, 1, 15);
    summer = utc_date(2026, 7, 15);

    /* Athens: UTC+2 in January, UTC+3 in July. */
    assert(tz_offset_min("Europe/Athens", winter) == 120);
    assert(tz_offset_min("Europe/Athens", summer) == 180);

    /* New York: UTC-5 / UTC-4. */
    assert(tz_offset_min("America/New_York", winter) == -300);
    assert(tz_offset_min("America/New_York", summer) == -240);

    /* UTC never moves. */
    assert(tz_offset_min("UTC", winter) == 0);
    assert(tz_offset_min("UTC", summer) == 0);

    /* Validity: junk is rejected rather than silently becoming UTC. */
    assert(tz_valid("Europe/Athens"));
    assert(tz_valid("UTC"));
    assert(!tz_valid("Europe/Atlantis"));
    assert(!tz_valid(""));
    assert(!tz_valid(NULL));
    assert(tz_offset_min("Europe/Atlantis", winter) == 0);

    /* Labels: city name from the id, offset as UTC±HH:MM. */
    {
        char city[32], label[16];

        tz_city_label("Europe/Athens", city, sizeof(city));
        assert(strcmp(city, "Athens") == 0);
        tz_city_label("America/New_York", city, sizeof(city));
        assert(strcmp(city, "New York") == 0);
        tz_city_label("UTC", city, sizeof(city));
        assert(strcmp(city, "UTC") == 0);

        tz_offset_label("Europe/Athens", label, sizeof(label));
        /* Either +02:00 or +03:00 depending on the wall date. */
        assert(strcmp(label, "UTC+02:00") == 0 || strcmp(label, "UTC+03:00") == 0);
        tz_offset_label("UTC", label, sizeof(label));
        assert(strcmp(label, "UTC+00:00") == 0);
    }

    /* The list is ordered, non-empty and every entry is a real id. */
    assert(tz_count() > 10);
    for (int i = 0; i < tz_count(); i++) {
        const char *id = tz_id(i);
        char path[128];

        assert(id && id[0]);
        assert(tz_valid(id));
        snprintf(path, sizeof(path), "/usr/share/zoneinfo/%s", id);
        assert(access(path, R_OK) == 0);
    }
    assert(strcmp(tz_id(0), "UTC") == 0);
    assert(strcmp(tz_id(-1), "UTC") == 0);
    assert(strcmp(tz_id(tz_count()), "UTC") == 0);

    printf("test_timezone: all assertions passed (%d zones)\n", tz_count());
    return 0;
}

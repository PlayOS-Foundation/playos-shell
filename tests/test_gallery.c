/**
 * test_gallery.c — pure screenshot scan/sort tests (Sprint 38)
 *
 * SPDX-License-Identifier: MIT
 */

#define _DEFAULT_SOURCE 1

#include "gallery_scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static void
touch_file(const char *dir, const char *name)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    if (f)
        fclose(f);
}

int
main(void)
{
    long epoch = 0, msec = 0;

    CHECK(gallery_parse_name("playos-1746481670.561.png", &epoch, &msec) == 0,
          "valid name parses");
    CHECK(epoch == 1746481670L && msec == 561L, "epoch/msec values");
    CHECK(gallery_parse_name("playos-1.2.jpg", NULL, NULL) != 0,
          "wrong suffix rejected");
    CHECK(gallery_parse_name("foo-1.2.png", NULL, NULL) != 0,
          "wrong prefix rejected");
    CHECK(gallery_parse_name("playos-1..png", NULL, NULL) != 0,
          "missing msec rejected");
    CHECK(gallery_parse_name("playos-0.1.png", NULL, NULL) != 0,
          "zero epoch rejected");

    char dir[] = "/tmp/playos-gallery-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 2;
    }
    touch_file(dir, "playos-100.1.png");
    touch_file(dir, "playos-300.9.png");
    touch_file(dir, "playos-200.5.png");
    touch_file(dir, "playos-300.10.png");
    touch_file(dir, "junk.txt");

    struct gallery_entry out[8];
    int truncated = 0;
    int n = gallery_scan(dir, out, 8, &truncated);
    CHECK(n == 4 && !truncated, "four valid files");
    CHECK(out[0].epoch == 300 && out[0].msec == 10, "newest first (msec tie)");
    CHECK(out[1].epoch == 300 && out[1].msec == 9, "second msec");
    CHECK(out[2].epoch == 200, "third epoch");
    CHECK(out[3].epoch == 100, "oldest last");

    truncated = 0;
    n = gallery_scan(dir, out, 2, &truncated);
    CHECK(n == 2 && truncated, "cap keeps newest and flags truncation");

    CHECK(gallery_clamp(-5, 0) == 0, "clamp empty");
    CHECK(gallery_clamp(9, 4) == 3, "clamp high");
    CHECK(gallery_page_for(0) == 0 && gallery_page_for(6) == 1 &&
          gallery_page_for(11) == 1, "page derived");
    CHECK(gallery_page_count(0) == 0 && gallery_page_count(1) == 1 &&
          gallery_page_count(7) == 2, "page count");

    if (failures == 0)
        printf("test_gallery: all checks passed\n");
    return failures ? 1 : 0;
}

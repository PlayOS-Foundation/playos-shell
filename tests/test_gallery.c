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
#include <sys/stat.h>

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

    /* S61 albums: validation, directory list, scoped + recursive scan. */
    CHECK(gallery_album_name_valid("Trips"), "valid album name");
    CHECK(gallery_album_name_valid("Vacation 2026"), "valid album with space");
    CHECK(gallery_album_name_valid("\xc3\x89t\xc3\xa9") == 1, "valid UTF-8 name");
    CHECK(!gallery_album_name_valid(""), "empty rejected");
    CHECK(!gallery_album_name_valid(".hidden"), "leading dot rejected");
    CHECK(!gallery_album_name_valid("a/b"), "slash rejected");
    CHECK(!gallery_album_name_valid("a\\b"), "backslash rejected");
    CHECK(!gallery_album_name_valid("All Screenshots"), "reserved scope rejected");
    CHECK(!gallery_album_name_valid("123456789012345678901234567890123"),
          "overlong name rejected");
    CHECK(!gallery_album_name_valid("trail "), "trailing space rejected");
    CHECK(!gallery_album_name_valid("bad\x01name"), "control char rejected");

    char a1[320], a2[320], junkdir[320];
    snprintf(a1, sizeof(a1), "%s/Zeta", dir);
    snprintf(a2, sizeof(a2), "%s/Alpha", dir);
    snprintf(junkdir, sizeof(junkdir), "%s/.hidden", dir);
    mkdir(a1, 0755);
    mkdir(a2, 0755);
    mkdir(junkdir, 0755);
    touch_file(a1, "playos-500.1.png");
    touch_file(a2, "playos-400.2.png");
    touch_file(junkdir, "playos-999.1.png");

    char albums[8][GALLERY_ALBUM_NAME_MAX];
    int na = gallery_list_albums(dir, albums, 8);
    CHECK(na == 2, "lists two albums");
    CHECK(strcmp(albums[0], "Alpha") == 0 && strcmp(albums[1], "Zeta") == 0,
          "albums sorted alphabetically");

    n = gallery_scan(dir, out, 16, &truncated);
    CHECK(n == 6 && !truncated, "recursive all scan finds files + album files");
    CHECK(out[0].epoch == 500 && strcmp(out[0].album, "Zeta") == 0,
          "album file keeps album label and newest order");
    CHECK(out[1].epoch == 400 && strcmp(out[1].album, "Alpha") == 0,
          "second album file");
    int root_entries = 0;
    for (int i = 0; i < n; i++)
        if (out[i].album[0] == '\0')
            root_entries++;
    CHECK(root_entries == 4, "root files have empty album");

    n = gallery_scan_album(dir, "Alpha", out, 8, &truncated);
    CHECK(n == 1 && out[0].epoch == 400, "single album scan");
    CHECK(strcmp(out[0].album, "Alpha") == 0, "single album label");
    n = gallery_scan_album(dir, "Missing", out, 8, &truncated);
    CHECK(n == -1, "missing album scan fails");
    n = gallery_scan_album(dir, "../evil", out, 8, &truncated);
    CHECK(n == -1, "invalid album scope rejected");

    truncated = 0;
    n = gallery_scan(dir, out, 2, &truncated);
    CHECK(n == 2 && truncated && out[0].epoch == 500 && out[1].epoch == 400,
          "album scan applies cap/truncation");

    /* P3-S1: pure path and name helpers. */
    {
        char out[64];

        gallery_trim_name("  Trip 2026 \t\r\n", out, sizeof(out));
        CHECK(strcmp(out, "Trip 2026") == 0, "trim album name");
        gallery_trim_name("abcdef", out, 4);
        CHECK(strcmp(out, "abc") == 0, "trim name truncates");
        gallery_trim_name(NULL, out, sizeof(out));
        CHECK(out[0] == '\0', "trim NULL input");
        gallery_trim_name("x", NULL, 0);

        CHECK(gallery_album_name_normalize("  Vacation  ", out, sizeof(out)) == 1 &&
              strcmp(out, "Vacation") == 0, "normalize trims valid album");
        CHECK(!gallery_album_name_normalize("  ../x ", out, sizeof(out)),
              "normalize rejects traversal");
        CHECK(!gallery_album_name_normalize("a/b", out, sizeof(out)),
              "normalize rejects slash");
        CHECK(!gallery_album_name_normalize("", out, sizeof(out)),
              "normalize rejects empty");

        gallery_entry_path("/shots", "Trips", "playos-1.2.png", out,
                           sizeof(out));
        CHECK(strcmp(out, "/shots/Trips/playos-1.2.png") == 0,
              "entry path in album");
        gallery_entry_path("/shots", "", "playos-1.2.png", out, sizeof(out));
        CHECK(strcmp(out, "/shots/playos-1.2.png") == 0, "root entry path");
        gallery_entry_path("/shots", NULL, NULL, out, sizeof(out));
        CHECK(strcmp(out, "/shots/") == 0, "NULL album/name safe");
        gallery_album_path("/shots", "Trips", out, sizeof(out));
        CHECK(strcmp(out, "/shots/Trips") == 0, "album path");
        gallery_album_path("/shots", NULL, out, sizeof(out));
        CHECK(strcmp(out, "/shots/") == 0, "album path NULL safe");
        gallery_entry_path("/shots", "Trips", "playos-1.2.png", out, 8);
        CHECK(strlen(out) == 7, "entry path truncates to buffer");
        gallery_entry_path("/shots", "Trips", "x", NULL, 0);
        gallery_album_path("/shots", "Trips", NULL, 0);
    }

    if (failures == 0)
        printf("test_gallery: all checks passed\n");
    return failures ? 1 : 0;
}

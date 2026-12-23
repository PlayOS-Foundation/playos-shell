/**
 * test_downloads.c — host tests for the shared shell download queue
 *
 * SPDX-License-Identifier: MIT
 */

#include "downloads.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    struct shell_downloads q;
    struct shell_download_item *it;
    const struct shell_download_item *r;

    shell_downloads_init(&q);
    CHECK(shell_downloads_active_count(&q) == 0, "init active empty");
    CHECK(shell_downloads_recent_count(&q) == 0, "init recent empty");

    it = shell_downloads_begin(&q, "update", "update", "System Update",
                               "Version 0.3.22", 9000000, 10.0);
    CHECK(it != NULL, "begin returns item");
    CHECK(shell_downloads_active_count(&q) == 1, "active after begin");
    CHECK(strcmp(it->title, "System Update") == 0, "title stored");
    CHECK(strcmp(it->subtitle, "Version 0.3.22") == 0, "subtitle stored");

    shell_downloads_progress(&q, "update", 45, 4050000, "download", 11.0);
    it = (struct shell_download_item *)shell_downloads_active_at(&q, 0);
    CHECK(it != NULL && it->percent == 45, "progress percent");
    CHECK(it != NULL && it->done_bytes == 4050000, "progress bytes");
    shell_downloads_progress(&q, "update", 150, -1, "verify", 12.0);
    CHECK(it->percent == 100, "progress clamp");
    CHECK(strcmp(it->step, "verify") == 0, "progress step");

    shell_downloads_complete(&q, "update", 9000000, 13.0);
    CHECK(shell_downloads_active_count(&q) == 0, "no active after complete");
    CHECK(shell_downloads_recent_count(&q) == 1, "recent after complete");
    r = shell_downloads_recent_at(&q, 0);
    CHECK(r && r->state == SHELL_DOWNLOAD_COMPLETED, "completed state");
    CHECK(r && r->percent == 100 && r->done_bytes == 9000000,
          "completed bytes");

    /* A failed item is ordered ahead of an older completed item. */
    shell_downloads_begin(&q, "game:demo", "game", "Demo Game", "v1", 1234, 20.0);
    shell_downloads_fail(&q, "game:demo", "network lost", 21.0);
    CHECK(shell_downloads_active_count(&q) == 0, "failed leaves active");
    CHECK(shell_downloads_recent_count(&q) == 2, "recent includes failed");
    r = shell_downloads_recent_at(&q, 0);
    CHECK(r && strcmp(r->id, "game:demo") == 0, "newest failed first");
    CHECK(r && r->state == SHELL_DOWNLOAD_FAILED &&
                  strcmp(r->error, "network lost") == 0,
          "failure details");
    r = shell_downloads_recent_at(&q, 1);
    CHECK(r && strcmp(r->id, "update") == 0, "older completed second");

    /* Already-staged bundles can be recorded without a prior begin. */
    shell_downloads_record_completed(&q, "update", "update", "System Update",
                                     "Version 0.3.23", 8000000, 30.0);
    CHECK(shell_downloads_recent_count(&q) == 2, "record updates existing");

    /* Same id restarts instead of duplicating. */
    shell_downloads_begin(&q, "update", "update", "System Update",
                          "Version 0.3.24", 100, 40.0);
    CHECK(shell_downloads_active_count(&q) == 1, "restart active");
    CHECK(shell_downloads_recent_count(&q) == 1, "restart not recent");

    if (failures) {
        fprintf(stderr, "test_downloads: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_downloads: all checks passed\n");
    return 0;
}

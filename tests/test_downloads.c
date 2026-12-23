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
    CHECK(shell_downloads_count(&q) == 0, "init empty");
    CHECK(shell_downloads_active_count(&q) == 0, "init active empty");

    it = shell_downloads_begin(&q, "update", "update", "System Update",
                               "Version 0.3.22", 9000000, 10.0);
    CHECK(it != NULL, "begin returns item");
    CHECK(shell_downloads_active_count(&q) == 1, "active after begin");
    CHECK(strcmp(it->title, "System Update") == 0, "title stored");
    CHECK(strcmp(it->subtitle, "Version 0.3.22") == 0, "subtitle stored");

    shell_downloads_progress(&q, "update", 150, -1, "verify", 12.0);
    it = (struct shell_download_item *)shell_downloads_at(&q, 0);
    CHECK(it != NULL && it->percent == 100, "progress clamp");
    CHECK(strcmp(it->step, "verify") == 0, "progress step");

    /* Pause freezes progress and resume restarts updates. */
    CHECK(shell_downloads_pause(&q, "update", 13.0), "pause active");
    CHECK(it->state == SHELL_DOWNLOAD_PAUSED, "paused state");
    shell_downloads_progress(&q, "update", 10, -1, "download", 14.0);
    CHECK(it->percent == 100, "paused ignores progress");
    CHECK(shell_downloads_paused_count(&q) == 1, "paused count");
    CHECK(shell_downloads_active_count(&q) == 0, "paused not active");
    CHECK(shell_downloads_resume(&q, "update", 15.0), "resume paused");
    CHECK(it->state == SHELL_DOWNLOAD_ACTIVE, "active after resume");
    shell_downloads_progress(&q, "update", 70, 6300000, "download", 16.0);
    CHECK(it->percent == 70 && it->done_bytes == 6300000, "progress resumes");

    /* Stop ends the transfer but keeps the entry in the queue. */
    CHECK(shell_downloads_stop(&q, "update", 17.0), "stop active");
    CHECK(it->state == SHELL_DOWNLOAD_STOPPED, "stopped state");
    CHECK(shell_downloads_active_count(&q) == 0, "stopped not active");
    CHECK(shell_downloads_finished_count(&q) == 1, "stopped counted finished");

    /* Queue ordering is chronological, newest first. */
    shell_downloads_begin(&q, "game:demo", "game", "Demo Game", "v1", 1234, 20.0);
    shell_downloads_fail(&q, "game:demo", "network lost", 21.0);
    CHECK(shell_downloads_count(&q) == 2, "two items");
    r = shell_downloads_at(&q, 0);
    CHECK(r && strcmp(r->id, "game:demo") == 0, "newest failed first");
    CHECK(r && r->state == SHELL_DOWNLOAD_FAILED &&
                  strcmp(r->error, "network lost") == 0,
          "failure details");
    r = shell_downloads_at(&q, 1);
    CHECK(r && strcmp(r->id, "update") == 0, "older stopped second");

    /* Already-staged bundles can be recorded without a prior begin. */
    shell_downloads_record_completed(&q, "update", "update", "System Update",
                                     "Version 0.3.23", 8000000, 30.0);
    CHECK(shell_downloads_count(&q) == 2, "record reuses existing id");
    CHECK(shell_downloads_completed_count(&q) == 1, "completed count");
    r = shell_downloads_at(&q, 0);
    CHECK(r && strcmp(r->id, "game:demo") == 0,
          "record keeps existing item's order");

    /* Same id restarts instead of duplicating and moves to newest. */
    shell_downloads_begin(&q, "update", "update", "System Update",
                          "Version 0.3.24", 100, 40.0);
    CHECK(shell_downloads_count(&q) == 2, "restart no duplicate");
    CHECK(shell_downloads_active_count(&q) == 1, "restart active");
    r = shell_downloads_at(&q, 0);
    CHECK(r && strcmp(r->id, "update") == 0, "restart moved newest");

    /* Clear completed only removes downloaded entries. */
    shell_downloads_complete(&q, "update", 100, 41.0);
    shell_downloads_begin(&q, "game:two", "game", "Second Game", "v2", 50, 42.0);
    shell_downloads_complete(&q, "game:two", 50, 43.0);
    shell_downloads_begin(&q, "game:three", "game", "Third Game", "v3", 60, 44.0);
    CHECK(shell_downloads_clear_completed(&q) == 2, "clear two completed");
    CHECK(shell_downloads_count(&q) == 2, "failed and active kept");
    CHECK(shell_downloads_completed_count(&q) == 0, "no completed left");
    CHECK(shell_downloads_active_count(&q) == 1, "active kept");

    /* Remove deletes one entry by id. */
    CHECK(shell_downloads_remove(&q, "game:three"), "remove active");
    CHECK(shell_downloads_count(&q) == 1, "remove shrinks queue");
    CHECK(shell_downloads_remove(&q, "missing") == false, "remove missing");

    if (failures) {
        fprintf(stderr, "test_downloads: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_downloads: all checks passed\n");
    return 0;
}

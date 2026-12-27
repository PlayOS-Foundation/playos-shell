#define _GNU_SOURCE
/**
 * test_downloads.c — host tests for the shared shell download queue
 *
 * SPDX-License-Identifier: MIT
 */

#include "downloads.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

    /* ── Global persistence (Sprint 101 follow-up) ── */
    {
        char dir[] = "/tmp/playos-dl-XXXXXX";
        char path[320], bad[340], bak[340];
        struct shell_downloads q1, q2, q3;
        const struct shell_download_item *x;

        CHECK(mkdtemp(dir) != NULL, "mkdtemp");
        snprintf(path, sizeof(path), "%s/downloads.json", dir);
        snprintf(bad, sizeof(bad), "%s.bad", path);
        snprintf(bak, sizeof(bak), "%s.bak", path);

        shell_downloads_init(&q1);
        CHECK(!shell_downloads_dirty(&q1), "fresh queue clean");
        shell_downloads_record_completed(&q1, "update", "update",
                                         "System \"Update\"", "Version 0.3.25",
                                         1000, 10.0);
        shell_downloads_begin(&q1, "game:one", "game", "Game One", "v1",
                              2000, 20.0);
        shell_downloads_progress(&q1, "game:one", 70, 1400, "download", 21.0);
        shell_downloads_begin(&q1, "game:two", "game", "Game Two", "v2",
                              3000, 30.0);
        shell_downloads_fail(&q1, "game:two", "connection lost", 31.0);
        shell_downloads_begin(&q1, "game:three", "game", "Game Three", "v3",
                              4000, 40.0);
        shell_downloads_stop(&q1, "game:three", 41.0);
        CHECK(shell_downloads_dirty(&q1), "dirty after mutations");
        CHECK(shell_downloads_save(&q1, path) == 0, "save queue");
        CHECK(!shell_downloads_dirty(&q1), "clean after save");
        CHECK(access(path, F_OK) == 0, "store file exists");
        {
            char tmp[340];
            snprintf(tmp, sizeof(tmp), "%s.tmp", path);
            CHECK(access(tmp, F_OK) != 0, "tmp cleaned after save");
        }

        /* Load into a fresh queue: completed/failed/stopped survive, active
         * becomes paused/interrupted. */
        shell_downloads_load(&q2, path);
        CHECK(shell_downloads_count(&q2) == 4, "reload four items");
        CHECK(!shell_downloads_dirty(&q2), "loaded queue clean");
        x = &q2.items[0];
        CHECK(strcmp(x->id, "update") == 0 &&
              x->state == SHELL_DOWNLOAD_COMPLETED &&
              x->size_bytes == 1000 &&
              strcmp(x->title, "System \"Update\"") == 0,
              "completed item round-trips with escaped title");
        x = &q2.items[1];
        CHECK(strcmp(x->id, "game:one") == 0 &&
              x->state == SHELL_DOWNLOAD_PAUSED &&
              x->percent == 70 &&
              strcmp(x->step, "interrupted") == 0,
              "active item loads paused/interrupted");
        x = &q2.items[2];
        CHECK(x->state == SHELL_DOWNLOAD_FAILED &&
              strcmp(x->error, "connection lost") == 0,
              "failed item round-trips");
        x = &q2.items[3];
        CHECK(x->state == SHELL_DOWNLOAD_STOPPED, "stopped item round-trips");
        CHECK(q2.next_order == q1.next_order, "next_order persists");

        /* Backup + corrupt fallback: save a good state, then a changed state
         * (which backs up the previous one), corrupt the primary and reload. */
        CHECK(shell_downloads_save(&q2, path) == 0, "save loaded state");
        shell_downloads_remove(&q2, "game:three");
        CHECK(shell_downloads_save(&q2, path) == 0, "save changed state");
        CHECK(access(bak, F_OK) == 0, "backup exists");
        {
            FILE *f = fopen(path, "w");
            CHECK(f != NULL, "open primary for corruption");
            if (f) {
                fputs("{broken", f);
                fclose(f);
            }
        }
        shell_downloads_init(&q3);
        CHECK(shell_downloads_load(&q3, path) == 0, "fallback load succeeds");
        CHECK(shell_downloads_count(&q3) == 4, "backup restores previous queue");
        CHECK(access(bad, F_OK) == 0, "corrupt primary kept as .bad");

        /* Missing file: empty queue, no error. */
        struct shell_downloads qm;
        shell_downloads_init(&qm);
        CHECK(shell_downloads_load(&qm, "/nonexistent/downloads.json") == 0,
              "missing file is empty");
        CHECK(shell_downloads_count(&qm) == 0, "missing file empty queue");

        /* Legacy plain v1 downloads.json migrates transparently. */
        {
            char lp[340], leg[360];
            const char *plain =
                "{\"v\":1,\"next_order\":1,\"items\":[{\"id\":\"update\","
                "\"kind\":\"update\",\"title\":\"System Update\","
                "\"subtitle\":\"Version 0.3.24\",\"state\":1,"
                "\"percent\":20,\"size\":100,\"done\":20,"
                "\"step\":\"download\",\"error\":\"\","
                "\"started\":1000,\"updated\":2000,\"order\":1}]}";
            snprintf(lp, sizeof(lp), "%s/legacy-downloads.json", dir);
            snprintf(leg, sizeof(leg), "%s.legacy", lp);
            {
                FILE *f = fopen(lp, "w");
                if (f) { fputs(plain, f); fclose(f); }
            }
            struct shell_downloads ql;
            shell_downloads_init(&ql);
            CHECK(shell_downloads_load(&ql, lp) == 0, "legacy downloads load");
            CHECK(shell_downloads_count(&ql) == 1 &&
                  ql.items[0].state == SHELL_DOWNLOAD_PAUSED &&
                  strcmp(ql.items[0].step, "interrupted") == 0,
                  "legacy active -> paused");
            CHECK(access(leg, F_OK) == 0, "legacy downloads copy kept");
            CHECK(shell_downloads_save(&ql, lp) == 0, "legacy save envelope");
            {
                char raw[600];
                FILE *f = fopen(lp, "r");
                size_t rn = f ? fread(raw, 1, sizeof(raw) - 1, f) : 0;
                if (f) fclose(f);
                raw[rn] = '\0';
                CHECK(strstr(raw, "\"format\":\"playos-store\"") != NULL,
                      "legacy rewritten as envelope");
            }
        }

        /* Unsupported version rejected. */
        {
            char p2[340], b2[360];
            snprintf(p2, sizeof(p2), "%s/badver.json", dir);
            snprintf(b2, sizeof(b2), "%s.bad", p2);
            FILE *f = fopen(p2, "w");
            if (f) { fputs("{\"v\":99,\"items\":[]}", f); fclose(f); }
            shell_downloads_init(&q3);
            CHECK(shell_downloads_load(&q3, p2) != 0, "bad version rejected");
            CHECK(shell_downloads_count(&q3) == 0, "bad version empty");
            CHECK(access(b2, F_OK) == 0, "bad version renamed .bad");
        }
    }

    /* Sprint 119: QUEUED game items, fields and v1-compatible persistence. */
    {
        struct shell_downloads qq, qr;
        struct shell_download_item *qi;
        const struct shell_download_item *ro;
        char dir[] = "/tmp/playos-dlq-XXXXXX";
        char path[320];

        CHECK(mkdtemp(dir) != NULL, "dlq mkdtemp");
        snprintf(path, sizeof(path), "%s/downloads.json", dir);
        shell_downloads_init(&qq);
        qi = shell_downloads_queue(&qq, "com.example.game", "game",
                                   "Game", "1.0.0", 5000, "official",
                                   "install", "1.0.0", 50.0);
        CHECK(qi != NULL && qi->state == SHELL_DOWNLOAD_QUEUED,
              "queue creates QUEUED item");
        CHECK(strcmp(qi->source, "official") == 0 &&
              strcmp(qi->action, "install") == 0 &&
              strcmp(qi->version, "1.0.0") == 0 &&
              strcmp(qi->step, "queued") == 0,
              "queue stores source/action/version/step");
        CHECK(shell_downloads_save(&qq, path) == 0, "save queued queue");
        {
            char raw[4096];
            FILE *f = fopen(path, "r");
            size_t rn = f ? fread(raw, 1, sizeof(raw) - 1, f) : 0;
            if (f) fclose(f);
            raw[rn] = '\0';
            CHECK(strstr(raw, "\"source\":\"official\"") != NULL &&
                  strstr(raw, "\"action\":\"install\"") != NULL &&
                  strstr(raw, "\"version\":\"1.0.0\"") != NULL,
                  "queued fields persisted");
        }
        shell_downloads_init(&qr);
        CHECK(shell_downloads_load(&qr, path) == 0, "load queued queue");
        ro = shell_downloads_at(&qr, 0);
        CHECK(ro && ro->state == SHELL_DOWNLOAD_QUEUED &&
              strcmp(ro->source, "official") == 0 &&
              strcmp(ro->action, "install") == 0 &&
              strcmp(ro->version, "1.0.0") == 0,
              "queued item round-trips");
        CHECK(shell_downloads_activate(&qr, "com.example.game", 60.0),
              "activate queued");
        ro = shell_downloads_at(&qr, 0);
        CHECK(ro && ro->state == SHELL_DOWNLOAD_ACTIVE &&
              strcmp(ro->step, "download") == 0, "active after activate");
        CHECK(shell_downloads_stop(&qr, "com.example.game", 61.0),
              "stop active");
        CHECK(shell_downloads_requeue(&qr, "com.example.game", 62.0),
              "stop then requeue path");
        ro = shell_downloads_at(&qr, 0);
        CHECK(ro && ro->state == SHELL_DOWNLOAD_QUEUED &&
              strcmp(ro->step, "queued") == 0, "requeued item state");
        /* Fill with non-evictable items; queue must refuse instead of evicting. */
        shell_downloads_init(&qq);
        for (int i = 0; i < SHELL_DOWNLOAD_MAX; i++) {
            char id[32];
            snprintf(id, sizeof(id), "game.%d", i);
            CHECK(shell_downloads_queue(&qq, id, "game", "G", "v", 10,
                                        "official", "install", "1", 1.0) != NULL,
                  "fill queue");
        }
        shell_downloads_activate(&qq, "game.0", 2.0);
        CHECK(shell_downloads_queue(&qq, "game.extra", "game", "X", "v",
                                    10, "official", "install", "1",
                                    3.0) == NULL,
              "full non-evictable queue refuses");
        unlink(path);
        rmdir(dir);
    }

    if (failures) {
        fprintf(stderr, "test_downloads: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_downloads: all checks passed\n");
    return 0;
}

/**
 * test_shell_probe.c — P1-S1 host tests for the pure I/O helpers and the
 * one-shot probe worker
 *
 * SPDX-License-Identifier: MIT
 */

#include "io_util.h"
#include "shell_probe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

struct test_job {
    int value;
    int out;
};

static void
run_double(void *arg)
{
    struct test_job *j = arg;
    j->out = j->value * 2;
}

static int
wait_take(struct shell_probe *p, void **out, int max_ms)
{
    struct timespec ts = { 0, 1000000 }; /* 1 ms */

    for (int i = 0; i < max_ms; i++) {
        if (shell_probe_take(p, out))
            return 1;
        nanosleep(&ts, NULL);
    }
    return 0;
}

int
main(void)
{
    char lines[SHELL_TAIL_MAX_LINES][SHELL_TAIL_LINE_LEN];
    char buf[2048];

    /* ── shell_tail_parse ─────────────────────────────────────────────── */
    CHECK(shell_tail_parse("", lines, SHELL_TAIL_MAX_LINES) == 0,
          "empty buffer -> 0 lines");
    CHECK(shell_tail_parse(NULL, lines, SHELL_TAIL_MAX_LINES) == 0,
          "NULL buffer -> 0 lines");

    {
        size_t used = 0;
        for (int i = 0; i < 20; i++)
            used += (size_t)snprintf(buf + used, sizeof(buf) - used,
                                     "line%d\n", i);
        CHECK(shell_tail_parse(buf, lines, SHELL_TAIL_MAX_LINES) == 16,
              "20 lines -> last 16 kept");
        CHECK(strcmp(lines[0], "line4") == 0 && strcmp(lines[15], "line19") == 0,
              "tail keeps chronological order");
    }

    /* Consecutive newlines collapse (strtok semantics); a 250-char line is
     * truncated to the 199-char limit. */
    {
        char longline[SHELL_TAIL_LINE_LEN + 60];
        memset(longline, 'x', sizeof(longline) - 1);
        longline[sizeof(longline) - 1] = '\0';
        snprintf(buf, sizeof(buf), "a\n\n\nb\n%s\n", longline);
        CHECK(shell_tail_parse(buf, lines, SHELL_TAIL_MAX_LINES) == 3,
              "blank lines skipped, 3 tokens");
        CHECK(strcmp(lines[0], "a") == 0 && strcmp(lines[1], "b") == 0,
              "tokens preserved");
        CHECK(strlen(lines[2]) == SHELL_TAIL_LINE_LEN - 1,
              "long line truncated to limit");
    }

    /* ── shell_format_free_space_gb ───────────────────────────────────── */
    {
        char out[48];
        shell_format_free_space_gb(5ULL * 1024ULL * 1024ULL * 1024ULL, out,
                                   sizeof(out));
        CHECK(strcmp(out, "5 GB Free") == 0, "5 GiB -> \"5 GB Free\"");
        shell_format_free_space_gb(0, out, sizeof(out));
        CHECK(strcmp(out, "0 GB Free") == 0, "0 bytes -> \"0 GB Free\"");
        shell_format_free_space_gb(123, NULL, 0); /* must not crash */
    }

    /* ── shell_bundle_version_from_path ───────────────────────────────── */
    {
        char ver[64];
        shell_bundle_version_from_path("/data/updates/1.2.3.playosb",
                                       ver, sizeof(ver));
        CHECK(strcmp(ver, "1.2.3") == 0, "strips path + .playosb");
        shell_bundle_version_from_path("plain", ver, sizeof(ver));
        CHECK(strcmp(ver, "plain") == 0, "no suffix kept as-is");
        shell_bundle_version_from_path("/x/name.playosb", ver, sizeof(ver));
        CHECK(strcmp(ver, "name") == 0, "basename without suffix");
        shell_bundle_version_from_path(NULL, ver, sizeof(ver));
        CHECK(ver[0] == '\0', "NULL path -> empty");
    }

    /* ── shell_probe worker ───────────────────────────────────────────── */
    {
        struct shell_probe p;
        struct test_job *j;
        void *out = NULL;

        shell_probe_init(&p);
        CHECK(!shell_probe_busy(&p), "fresh probe not busy");
        CHECK(shell_probe_take(&p, &out) == 0, "no result before start");

        j = calloc(1, sizeof(*j));
        j->value = 21;
        CHECK(shell_probe_start(&p, run_double, j) == 1, "start succeeds");
        CHECK(shell_probe_busy(&p), "busy while pending");

        {
            struct test_job *second = calloc(1, sizeof(*second));
            CHECK(shell_probe_start(&p, run_double, second) == 0,
                  "second start refused while busy");
            free(second);
        }

        CHECK(wait_take(&p, &out, 2000) == 1, "result arrives");
        CHECK(out == j, "take returns the original job");
        CHECK(j->out == 42, "worker ran the job");
        CHECK(!shell_probe_busy(&p), "not busy after take");
        free(j);
        out = NULL;

        /* Reusable after a completed job. */
        j = calloc(1, sizeof(*j));
        j->value = 5;
        CHECK(shell_probe_start(&p, run_double, j) == 1, "restart succeeds");
        CHECK(wait_take(&p, &out, 2000) == 1 && j->out == 10,
              "second job completes");
        free(j);

        shell_probe_shutdown(&p);
    }

    if (failures) {
        fprintf(stderr, "test_shell_probe: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_shell_probe: all checks passed\n");
    return 0;
}

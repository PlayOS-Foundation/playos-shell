/**
 * test_fd_table.c — P1-S2 host tests for the reserved-fd path table
 *
 * SPDX-License-Identifier: MIT
 */

#include "fd_table.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
open_null(void)
{
    return open("/dev/null", O_RDONLY | O_CLOEXEC);
}

static int
fd_is_open(int fd)
{
    return fd >= 0 && fcntl(fd, F_GETFD) != -1;
}

int
main(void)
{
    struct shell_fd_entry t[SHELL_FD_TABLE_MAX];
    int count = 0;
    int f1, f2, f3;

    memset(t, 0, sizeof(t));

    CHECK(!shell_fd_table_has_path(t, count, "/dev/input/event1"),
          "empty table has no path");
    CHECK(!shell_fd_table_has_path(NULL, 1, "/dev/input/event1"),
          "NULL table safe");
    shell_fd_table_close_all(NULL, NULL); /* must not crash */

    CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, -1, "/x", "x") == -1,
          "invalid fd rejected");
    CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, 1, "", "x") == -1,
          "empty path rejected");
    CHECK(shell_fd_table_add(t, &count, 0, 1, "/dev/input/event1", "x") == -1,
          "zero max rejected");

    f1 = open_null();
    CHECK(f1 >= 0, "open #1");
    CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f1,
                             "/dev/input/event1", "home") == 1,
          "add first path");
    CHECK(count == 1 && t[0].fd == f1 &&
          strcmp(t[0].path, "/dev/input/event1") == 0 &&
          strcmp(t[0].name, "home") == 0,
          "entry fields recorded");
    CHECK(shell_fd_table_has_path(t, count, "/dev/input/event1"),
          "has_path finds added path");

    f2 = open_null();
    CHECK(f2 >= 0, "open #2");
    CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f2,
                             "/dev/input/event1", "vendor") == 0,
          "duplicate path rejected");
    CHECK(count == 1 && t[0].fd == f1, "table unchanged on duplicate");
    CHECK(fd_is_open(f2), "caller keeps duplicate fd");
    close(f2);

    f3 = open_null();
    CHECK(f3 >= 0, "open #3");
    CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f3,
                             "/dev/input/event2", "vendor") == 1,
          "second unique path added");
    CHECK(count == 2, "count is 2");

    while (count < SHELL_FD_TABLE_MAX) {
        char path[32];
        int f;

        snprintf(path, sizeof(path), "/dev/input/event%d", count + 10);
        f = open_null();
        CHECK(f >= 0, "open fill fd");
        CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f, path,
                                 "x") == 1,
              "fill add");
    }
    {
        int f = open_null();

        CHECK(f >= 0, "open overflow fd");
        CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f,
                                 "/dev/input/event99", "x") == -1,
              "full table rejects");
        CHECK(count == SHELL_FD_TABLE_MAX, "count stays at max");
        close(f);
    }

    {
        int saved[SHELL_FD_TABLE_MAX];

        for (int i = 0; i < SHELL_FD_TABLE_MAX; i++)
            saved[i] = t[i].fd;
        shell_fd_table_close_all(t, &count);
        CHECK(count == 0, "close_all resets count");
        for (int i = 0; i < SHELL_FD_TABLE_MAX; i++) {
            CHECK(!fd_is_open(saved[i]), "close_all closed fd");
            CHECK(t[i].fd == -1, "close_all marks fd -1");
        }
    }

    {
        int f = open_null();

        CHECK(f >= 0, "open after close");
        CHECK(shell_fd_table_add(t, &count, SHELL_FD_TABLE_MAX, f,
                                 "/dev/input/event1", "home") == 1,
              "table reusable after close_all");
        CHECK(count == 1, "count is 1 after reuse");
        shell_fd_table_close_all(t, &count);
    }

    if (failures) {
        fprintf(stderr, "test_fd_table: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_fd_table: all checks passed\n");
    return 0;
}

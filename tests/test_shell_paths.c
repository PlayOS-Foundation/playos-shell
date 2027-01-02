/* SPDX-License-Identifier: MIT */
/*
 * test_shell_paths.c — Sprint 135: shell path-root overrides.
 *
 * PLAYOS_DATA_DIR / PLAYOS_RUNTIME_DIR override the device roots (/data,
 * /run/playos); unset or empty values keep the device defaults.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shell_paths.h"

static int failures;

static void
check(int cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

int
main(void)
{
    char buf[128];

    unsetenv("PLAYOS_DATA_DIR");
    unsetenv("PLAYOS_RUNTIME_DIR");
    check(strcmp(shell_data_dir(), "/data") == 0, "default data dir");
    check(strcmp(shell_runtime_dir(), "/run/playos") == 0,
          "default runtime dir");
    check(shell_data_path(buf, sizeof(buf), "screenshots") == 0,
          "default data path ok");
    check(strcmp(buf, "/data/screenshots") == 0, "default data path value");
    check(shell_data_path(buf, sizeof(buf), "") == 0, "bare data dir ok");
    check(strcmp(buf, "/data") == 0, "bare data dir value");

    setenv("PLAYOS_DATA_DIR", "/tmp/s135/data", 1);
    setenv("PLAYOS_RUNTIME_DIR", "/tmp/s135/run", 1);
    check(strcmp(shell_data_dir(), "/tmp/s135/data") == 0,
          "data dir override");
    check(strcmp(shell_runtime_dir(), "/tmp/s135/run") == 0,
          "runtime dir override");
    check(shell_data_path(buf, sizeof(buf), "profiles/default/screenshots")
          == 0, "override data path ok");
    check(strcmp(buf, "/tmp/s135/data/profiles/default/screenshots") == 0,
          "override data path value");
    check(shell_runtime_path(buf, sizeof(buf), "payload-check") == 0,
          "override runtime path ok");
    check(strcmp(buf, "/tmp/s135/run/payload-check") == 0,
          "override runtime path value");

    setenv("PLAYOS_DATA_DIR", "", 1);
    setenv("PLAYOS_RUNTIME_DIR", "", 1);
    check(strcmp(shell_data_dir(), "/data") == 0, "empty data dir falls back");
    check(strcmp(shell_runtime_dir(), "/run/playos") == 0,
          "empty runtime dir falls back");

    check(shell_data_path(buf, 6, "screenshots") != 0, "truncation reported");
    check(shell_runtime_path(buf, 6, "payload-check") != 0,
          "runtime truncation reported");

    if (failures) {
        fprintf(stderr, "test_shell_paths: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_shell_paths: ok\n");
    return 0;
}

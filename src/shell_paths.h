/* SPDX-License-Identifier: MIT */
/*
 * shell_paths.h — environment-overridable data/runtime roots (Sprint 135)
 *
 * Defaults are the device paths (/data, /run/playos). A desktop-hosted
 * PlayOS session sets PLAYOS_DATA_DIR and PLAYOS_RUNTIME_DIR so nothing in
 * the shell touches /data or /run/playos. Header-only so every translation
 * unit (including the per-file host tests) can use it without link changes.
 */
#ifndef PLAYOS_SHELL_PATHS_H
#define PLAYOS_SHELL_PATHS_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

static inline const char *
shell_data_dir(void)
{
    const char *v = getenv("PLAYOS_DATA_DIR");
    return (v && v[0]) ? v : "/data";
}

static inline const char *
shell_runtime_dir(void)
{
    const char *v = getenv("PLAYOS_RUNTIME_DIR");
    return (v && v[0]) ? v : "/run/playos";
}

static inline int
shell_data_path(char *out, size_t outsz, const char *leaf)
{
    int n = (leaf && leaf[0])
        ? snprintf(out, outsz, "%s/%s", shell_data_dir(), leaf)
        : snprintf(out, outsz, "%s", shell_data_dir());
    return (n < 0 || (size_t)n >= outsz) ? -1 : 0;
}

static inline int
shell_runtime_path(char *out, size_t outsz, const char *leaf)
{
    int n = (leaf && leaf[0])
        ? snprintf(out, outsz, "%s/%s", shell_runtime_dir(), leaf)
        : snprintf(out, outsz, "%s", shell_runtime_dir());
    return (n < 0 || (size_t)n >= outsz) ? -1 : 0;
}

#endif /* PLAYOS_SHELL_PATHS_H */

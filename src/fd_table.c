/**
 * fd_table.c — small table of open evdev fds keyed by device path (P1-S2)
 *
 * SPDX-License-Identifier: MIT
 */

#include "fd_table.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

int
shell_fd_table_has_path(const struct shell_fd_entry *entries, int count,
                        const char *path)
{
    if (!entries || !path || !path[0])
        return 0;
    for (int i = 0; i < count; i++) {
        if (entries[i].path[0] && strcmp(entries[i].path, path) == 0)
            return 1;
    }
    return 0;
}

int
shell_fd_table_add(struct shell_fd_entry *entries, int *count, int max,
                   int fd, const char *path, const char *name)
{
    struct shell_fd_entry *e;

    if (!entries || !count || !path || !path[0] || fd < 0 || max <= 0)
        return -1;
    if (*count >= max)
        return -1;
    if (shell_fd_table_has_path(entries, *count, path))
        return 0;

    e = &entries[*count];
    memset(e, 0, sizeof(*e));
    e->fd = fd;
    snprintf(e->path, sizeof(e->path), "%s", path);
    snprintf(e->name, sizeof(e->name), "%s", name ? name : "");
    (*count)++;
    return 1;
}

void
shell_fd_table_close_all(struct shell_fd_entry *entries, int *count)
{
    if (!entries || !count)
        return;
    for (int i = 0; i < *count; i++) {
        if (entries[i].fd >= 0)
            close(entries[i].fd);
        entries[i].fd = -1;
    }
    *count = 0;
}

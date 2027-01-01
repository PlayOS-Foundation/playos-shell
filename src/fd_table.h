/**
 * fd_table.h — small table of open evdev fds keyed by device path (P1-S2)
 *
 * Pure helper (no raylib/shell state) so host tests can compile it alone.
 * One entry per unique device path; the table never closes a duplicate fd
 * itself — the caller keeps ownership of fds that were not added.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_FD_TABLE_H
#define PLAYOS_FD_TABLE_H

#include <stddef.h>

#define SHELL_FD_TABLE_MAX 8
#define SHELL_FD_PATH_MAX  64

struct shell_fd_entry {
    int  fd;
    char name[16];                  /* short diagnostic label: home/asus/... */
    char path[SHELL_FD_PATH_MAX];   /* device path, e.g. /dev/input/event6 */
};

/* True when `path` is already present in the first `count` entries. */
int  shell_fd_table_has_path(const struct shell_fd_entry *entries, int count,
                             const char *path);

/* Record an open fd under its device path unless that path is already in the
 * table. Returns 1 when added, 0 when the path is a duplicate, -1 when the
 * table is full or the arguments are invalid. The caller owns fd on 0/-1 and
 * must close it. */
int  shell_fd_table_add(struct shell_fd_entry *entries, int *count, int max,
                        int fd, const char *path, const char *name);

/* Close every stored fd (ignoring entries with fd < 0) and reset the count. */
void shell_fd_table_close_all(struct shell_fd_entry *entries, int *count);

#endif /* PLAYOS_FD_TABLE_H */

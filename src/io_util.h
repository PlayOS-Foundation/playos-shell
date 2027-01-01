/**
 * io_util.h — pure helpers for shell I/O caches (P1-S1)
 *
 * Kept free of raylib / shell state so host tests can compile them alone.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_IO_UTIL_H
#define PLAYOS_IO_UTIL_H

#include <stddef.h>

#define SHELL_TAIL_MAX_LINES 16
#define SHELL_TAIL_LINE_LEN  200

/* Parse a NUL-terminated text buffer into its last `max_lines` non-empty
 * lines in chronological order (each truncated to SHELL_TAIL_LINE_LEN-1).
 * Returns the number of lines stored (0..min(max_lines, SHELL_TAIL_MAX_LINES)). */
int  shell_tail_parse(const char *buf, char lines[][SHELL_TAIL_LINE_LEN],
                      int max_lines);

/* Format a byte count as "N GB Free" (1024^3 units). */
void shell_format_free_space_gb(unsigned long long bytes, char *out,
                                size_t outsz);

/* /data/updates/<version>.playosb -> <version>. */
void shell_bundle_version_from_path(const char *path, char *out, size_t outsz);

#endif /* PLAYOS_IO_UTIL_H */

/**
 * downloads.h — shared shell download queue (Downloads screen)
 *
 * Pure C model, no raylib/IPC. The System update flow feeds it today; the
 * Store/game downloader can reuse the same queue later.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_DOWNLOADS_H
#define PLAYOS_DOWNLOADS_H

#include <stdbool.h>

#define SHELL_DOWNLOAD_MAX 8

enum shell_download_state {
    SHELL_DOWNLOAD_NONE = 0,
    SHELL_DOWNLOAD_ACTIVE,
    SHELL_DOWNLOAD_COMPLETED,
    SHELL_DOWNLOAD_FAILED
};

struct shell_download_item {
    char id[64];
    char kind[16];          /* "update", "game", ... */
    char title[96];
    char subtitle[128];
    enum shell_download_state state;
    int percent;
    long long size_bytes;
    long long done_bytes;
    char step[32];
    char error[128];
    double updated_at;
};

struct shell_downloads {
    struct shell_download_item items[SHELL_DOWNLOAD_MAX];
    int count;
};

void shell_downloads_init(struct shell_downloads *q);

/* Start/restart an active item; returns NULL if the queue is full of active
 * items. Same id updates the existing entry. */
struct shell_download_item *shell_downloads_begin(struct shell_downloads *q,
                                                  const char *id,
                                                  const char *kind,
                                                  const char *title,
                                                  const char *subtitle,
                                                  long long size_bytes,
                                                  double now);
void shell_downloads_progress(struct shell_downloads *q, const char *id,
                              int percent, long long done_bytes,
                              const char *step, double now);
void shell_downloads_complete(struct shell_downloads *q, const char *id,
                              long long size_bytes, double now);
/* Mark/create a completed history entry (e.g. an already-staged bundle). */
void shell_downloads_record_completed(struct shell_downloads *q,
                                      const char *id, const char *kind,
                                      const char *title, const char *subtitle,
                                      long long size_bytes, double now);
void shell_downloads_fail(struct shell_downloads *q, const char *id,
                          const char *error, double now);

int shell_downloads_active_count(const struct shell_downloads *q);
const struct shell_download_item *
shell_downloads_active_at(const struct shell_downloads *q, int index);

/* Completed + failed history, newest first. */
int shell_downloads_recent_count(const struct shell_downloads *q);
const struct shell_download_item *
shell_downloads_recent_at(const struct shell_downloads *q, int index);

#endif /* PLAYOS_DOWNLOADS_H */

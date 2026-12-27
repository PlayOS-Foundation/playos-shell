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
    SHELL_DOWNLOAD_PAUSED,
    SHELL_DOWNLOAD_COMPLETED,
    SHELL_DOWNLOAD_FAILED,
    SHELL_DOWNLOAD_STOPPED,
    SHELL_DOWNLOAD_QUEUED = 6   /* persisted as PAUSED + step "queued" */
};

struct shell_download_item {
    char id[64];
    char kind[16];          /* "update", "game", ... */
    char title[96];
    char subtitle[128];
    char source[64];        /* store id for game items */
    char action[16];        /* "install" | "update" for game items */
    char version[32];       /* target version for game items */
    enum shell_download_state state;
    int percent;
    long long size_bytes;
    long long done_bytes;
    char step[32];
    char error[128];
    double started_at;
    double updated_at;
    unsigned long order;    /* higher = newer; never reused */
};

struct shell_downloads {
    struct shell_download_item items[SHELL_DOWNLOAD_MAX];
    int count;
    unsigned long next_order;
    bool dirty;             /* in-memory state changed since last save */
};

/* Global (device-wide, not per-profile) queue store. Versioned JSON,
 * atomic temp+fsync+rename with a .bak copy; active entries loaded after a
 * reboot are surfaced as paused/interrupted. */
#define SHELL_DOWNLOADS_STORE_PATH "/data/config/downloads.json"
int  shell_downloads_load(struct shell_downloads *q, const char *path);
int  shell_downloads_save(struct shell_downloads *q, const char *path);
bool shell_downloads_dirty(const struct shell_downloads *q);

void shell_downloads_init(struct shell_downloads *q);

/* Start/restart an active item; returns NULL if the queue is full of active
 * items. Same id updates the existing entry and moves it to the newest slot. */
struct shell_download_item *shell_downloads_begin(struct shell_downloads *q,
                                                  const char *id,
                                                  const char *kind,
                                                  const char *title,
                                                  const char *subtitle,
                                                  long long size_bytes,
                                                  double now);
struct shell_download_item *shell_downloads_queue(
    struct shell_downloads *q, const char *id, const char *kind,
    const char *title, const char *subtitle, long long size_bytes,
    const char *source, const char *action, const char *version, double now);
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

/* Per-item actions. Return true when the state changed. */
bool shell_downloads_pause(struct shell_downloads *q, const char *id,
                           double now);
bool shell_downloads_resume(struct shell_downloads *q, const char *id,
                            double now);
bool shell_downloads_stop(struct shell_downloads *q, const char *id,
                          double now);
bool shell_downloads_activate(struct shell_downloads *q, const char *id,
                              double now);
bool shell_downloads_requeue(struct shell_downloads *q, const char *id,
                             double now);
bool shell_downloads_remove(struct shell_downloads *q, const char *id);
int  shell_downloads_clear_completed(struct shell_downloads *q);

/* Single chronological queue: newest item first. */
int shell_downloads_count(const struct shell_downloads *q);
const struct shell_download_item *
shell_downloads_at(const struct shell_downloads *q, int index);

int shell_downloads_active_count(const struct shell_downloads *q);
int shell_downloads_paused_count(const struct shell_downloads *q);
int shell_downloads_completed_count(const struct shell_downloads *q);
int shell_downloads_finished_count(const struct shell_downloads *q);
const struct shell_download_item *
shell_downloads_active_at(const struct shell_downloads *q, int index);

#endif /* PLAYOS_DOWNLOADS_H */

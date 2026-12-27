/**
 * store_model.h — pure PlayOS Store view/status/error model (Sprint 119)
 *
 * Converts S24 `PlayOSStoreItem`/`PlayOSStoreSource` structs + the shared
 * download queue into Store UI status, labels and actions. No raylib or I/O.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_STORE_MODEL_H
#define PLAYOS_STORE_MODEL_H

#include <stddef.h>
#include <stdint.h>

#include "downloads.h"
#include "playos/playos_store.h"

enum store_status {
    STORE_STATUS_NOT_INSTALLED = 0,
    STORE_STATUS_QUEUED,
    STORE_STATUS_DOWNLOADING,
    STORE_STATUS_INSTALLING,
    STORE_STATUS_INSTALLED,
    STORE_STATUS_UPDATE_AVAILABLE,
    STORE_STATUS_PAUSED,
    STORE_STATUS_FAILED,
    STORE_STATUS_STOPPED
};

enum store_action {
    STORE_ACTION_INSTALL = 0,
    STORE_ACTION_UPDATE,
    STORE_ACTION_PLAY,
    STORE_ACTION_VIEW_DOWNLOADS,
    STORE_ACTION_RETRY
};

struct store_item_view {
    char     app_id[128];
    char     name[128];
    char     version[32];
    char     installed_version[32];
    char     source[64];
    uint64_t size;
    char     description[256];
    int      status;
    char     status_label[32];
    int      percent;
    char     error[64];
};

/* Derive status from API installed state + optional queue entry. */
int  store_model_status(const PlayOSStoreItem *it,
                        const struct shell_download_item *q);
const char *store_model_status_label(int status);
int  store_model_primary_action(const PlayOSStoreItem *it,
                                const struct shell_download_item *q);
const char *store_model_action_label(int action);

void store_model_item_view(const PlayOSStoreItem *it,
                           const struct shell_download_item *q,
                           const char *source_id,
                           struct store_item_view *out);
void store_model_format_size(uint64_t bytes, char *out, size_t out_sz);
const char *store_model_error_text(const char *code);

int  store_model_find_item(const PlayOSStoreItem *items, int count,
                           const char *app_id);
int  store_model_cycle_source(int current, int delta, int count);

/* Inline validation helpers (API remains authoritative). */
int  store_model_valid_store_id(const char *id);
int  store_model_valid_catalog_url(const char *url, int allow_http);
int  store_model_valid_public_key(const char *key);

/* Returns the queue item for `app_id` (game kind) or NULL. */
const struct shell_download_item *store_model_queue_item(
    const struct shell_downloads *q, const char *app_id);

#endif /* PLAYOS_STORE_MODEL_H */

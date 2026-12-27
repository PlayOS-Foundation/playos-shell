/**
 * store_backend.h — PlayOS Store API provider seam (Sprint 119)
 *
 * Real provider calls the S24 playos_store_* trusted API. The mock provider is
 * deterministic, network-free and only selected when PLAYOS_STORE_MOCK=1 and
 * /etc/playos/devd.enable exists (dev images / tests).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_STORE_BACKEND_H
#define PLAYOS_STORE_BACKEND_H

#include "playos/playos_store.h"

struct store_backend_ops {
    int  (*list_sources)(PlayOSStoreSource *out, int max);
    int  (*add_source)(const PlayOSStoreSource *src);
    int  (*remove_source)(const char *store_id);
    int  (*list_items)(const char *store_id, PlayOSStoreItem *out, int max);
    int  (*refresh_catalog)(const char *store_id);
    int  (*install)(const char *store_id, const char *app_id);
    int  (*update)(const char *app_id);
    int  (*uninstall)(const char *app_id);
    int  (*poll)(PlayOSStoreEvent *ev);
    void (*reset_mock)(void);
};

const struct store_backend_ops *store_backend_ops(void);
int store_backend_is_mock(void);

#endif /* PLAYOS_STORE_BACKEND_H */

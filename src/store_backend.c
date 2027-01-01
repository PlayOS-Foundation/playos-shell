/**
 * store_backend.c — PlayOS Store API provider seam (Sprint 119)
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ── mock provider (dev/test only) ─────────────────────────────────── */

#define MOCK_MAX_SOURCES 8
#define MOCK_MAX_ITEMS   16
#define MOCK_EVENTS_MAX  64

static PlayOSStoreSource g_mock_sources[MOCK_MAX_SOURCES];
static int g_mock_source_count = -1;
static PlayOSStoreItem g_mock_items[MOCK_MAX_ITEMS];
static int g_mock_item_count;
static PlayOSStoreEvent g_mock_events[MOCK_EVENTS_MAX];
static int g_mock_event_head, g_mock_event_count;
static char g_mock_active_app[128];
static int g_mock_active_action; /* 1 install, 2 update */
static int g_mock_uninstall_active;
static int g_mock_pending_progress;

static void
mock_push_event(const char *event, const char *store, const char *app,
                int percent, const char *error, const char *message)
{
    PlayOSStoreEvent ev;
    int type = PLAYOS_STORE_EVENT_CATALOG_READY;

    if (strcmp(event, "download_progress") == 0)
        type = PLAYOS_STORE_EVENT_DOWNLOAD_PROGRESS;
    else if (strcmp(event, "install_progress") == 0)
        type = PLAYOS_STORE_EVENT_INSTALL_PROGRESS;
    else if (strcmp(event, "complete") == 0)
        type = PLAYOS_STORE_EVENT_COMPLETE;
    else if (strcmp(event, "error") == 0)
        type = PLAYOS_STORE_EVENT_ERROR;
    if (g_mock_event_count >= MOCK_EVENTS_MAX)
        return;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    snprintf(ev.store_id, sizeof(ev.store_id), "%s", store ? store : "");
    snprintf(ev.app_id, sizeof(ev.app_id), "%s", app ? app : "");
    ev.percent = percent;
    snprintf(ev.error, sizeof(ev.error), "%s", error ? error : "");
    snprintf(ev.message, sizeof(ev.message), "%s", message ? message : "");
    g_mock_events[(g_mock_event_head + g_mock_event_count) %
                  MOCK_EVENTS_MAX] = ev;
    g_mock_event_count++;
}

static void
mock_item_set(int idx, const char *id, const char *type, const char *name,
              const char *desc, const char *version,
              const char *installed_version, int installed, uint64_t size,
              const char *url, const char *icon, int min_api)
{
    PlayOSStoreItem *it = &g_mock_items[idx];
    memset(it, 0, sizeof(*it));
    snprintf(it->app_id, sizeof(it->app_id), "%s", id);
    snprintf(it->type, sizeof(it->type), "%s", type);
    snprintf(it->name, sizeof(it->name), "%s", name);
    snprintf(it->description, sizeof(it->description), "%s", desc);
    snprintf(it->version, sizeof(it->version), "%s", version);
    snprintf(it->installed_version, sizeof(it->installed_version), "%s",
             installed_version ? installed_version : "");
    it->installed = installed;
    it->size = size;
    memset(it->sha256, 'a', 64);
    it->sha256[64] = '\0';
    snprintf(it->url, sizeof(it->url), "%s", url);
    snprintf(it->icon_url, sizeof(it->icon_url), "%s", icon ? icon : "");
    it->min_api = min_api;
}

static void
mock_reset(void)
{
    memset(g_mock_sources, 0, sizeof(g_mock_sources));
    memset(g_mock_items, 0, sizeof(g_mock_items));
    memset(g_mock_events, 0, sizeof(g_mock_events));
    g_mock_event_head = 0;
    g_mock_event_count = 0;
    g_mock_active_app[0] = '\0';
    g_mock_active_action = 0;
    g_mock_uninstall_active = 0;
    g_mock_pending_progress = 0;

    g_mock_source_count = 2;
    snprintf(g_mock_sources[0].store_id, sizeof(g_mock_sources[0].store_id),
             "official");
    snprintf(g_mock_sources[0].name, sizeof(g_mock_sources[0].name),
             "PlayOS Store");
    snprintf(g_mock_sources[0].catalog_url,
             sizeof(g_mock_sources[0].catalog_url),
             "https://store.playos.dev/api/v1/marketplace/catalog.json");
    snprintf(g_mock_sources[0].public_key,
             sizeof(g_mock_sources[0].public_key),
             "iowa/PpxkcHy9mxvqGNwrDw4ca5Wix7wTx24vnLsyqo=");
    snprintf(g_mock_sources[1].store_id, sizeof(g_mock_sources[1].store_id),
             "lan-store");
    snprintf(g_mock_sources[1].name, sizeof(g_mock_sources[1].name),
             "LAN Store");
    snprintf(g_mock_sources[1].catalog_url,
             sizeof(g_mock_sources[1].catalog_url),
             "http://192.168.0.147:18080/catalog.json");
    snprintf(g_mock_sources[1].public_key,
             sizeof(g_mock_sources[1].public_key),
             "6FgZF2qm4ihbPW9F8WZik9cL6qUgG/F+CjmZGqdb6LA=");

    g_mock_item_count = 4;
    mock_item_set(0, "com.playos.s24-devtest", "game", "PlayOS Store Test",
                  "Sprint 24 device store test package v1.2 (ELF)",
                  "1.2.0", "", 0, 14660,
                  "https://store.playos.dev/packages/com.playos.s24-devtest/1.2.0/com.playos.s24-devtest-1.2.0.gpk",
                  "https://store.playos.dev/packages/com.playos.s24-devtest/1.2.0/icon.png", 1);
    mock_item_set(1, "com.example.starlight", "game", "Starlight Odyssey",
                  "Handheld-verified space adventure with adaptive controls.",
                  "2.1.0", "1.0.0", 2, 148897792,
                  "https://store.playos.dev/packages/com.example.starlight/2.1.0/com.example.starlight-2.1.0.gpk",
                  "https://store.playos.dev/packages/com.example.starlight/2.1.0/icon.png", 1);
    mock_item_set(2, "com.example.iron-vanguard", "game", "Iron Vanguard",
                  "Fast arcade mech action, best played with a controller.",
                  "1.0.0", "1.0.0", 1, 52428800,
                  "https://store.playos.dev/packages/com.example.iron-vanguard/1.0.0/com.example.iron-vanguard-1.0.0.gpk",
                  "https://store.playos.dev/packages/com.example.iron-vanguard/1.0.0/icon.png", 1);
    mock_item_set(3, "com.example.pixel-drift", "game", "Pixel Drift",
                  "Retro drift racer with local split-screen.",
                  "1.4.0", "", 0, 8388608,
                  "https://store.playos.dev/packages/com.example.pixel-drift/1.4.0/com.example.pixel-drift-1.4.0.gpk",
                  "", 1);
}

static int
mock_list_sources(PlayOSStoreSource *out, int max)
{
    int n = g_mock_source_count;
    if (g_mock_source_count < 0) {
        mock_reset();
        n = g_mock_source_count;
    }
    if (!out || max <= 0)
        return 0;
    if (n > max)
        n = max;
    for (int i = 0; i < n; i++)
        out[i] = g_mock_sources[i];
    return n;
}

static int
mock_add_source(const PlayOSStoreSource *src)
{
    if (!src)
        return -1;
    if (g_mock_source_count < 0)
        mock_reset();
    for (int i = 0; i < g_mock_source_count; i++)
        if (strcmp(g_mock_sources[i].store_id, src->store_id) == 0)
            return -17; /* -EEXIST */
    if (g_mock_source_count >= MOCK_MAX_SOURCES)
        return -28; /* -ENOSPC */
    g_mock_sources[g_mock_source_count++] = *src;
    return 0;
}

static int
mock_remove_source(const char *store_id)
{
    if (!store_id || g_mock_source_count < 0)
        return -1;
    for (int i = 0; i < g_mock_source_count; i++) {
        if (strcmp(g_mock_sources[i].store_id, store_id) == 0) {
            for (int j = i; j + 1 < g_mock_source_count; j++)
                g_mock_sources[j] = g_mock_sources[j + 1];
            g_mock_source_count--;
            return 0;
        }
    }
    return -2; /* -ENOENT */
}

static int
mock_list_items(const char *store_id, PlayOSStoreItem *out, int max)
{
    int n;
    if (g_mock_source_count < 0)
        mock_reset();
    if (!store_id || !out || max <= 0)
        return -1;
    n = g_mock_item_count;
    if (n > max)
        n = max;
    for (int i = 0; i < n; i++)
        out[i] = g_mock_items[i];
    return n;
}

static int
mock_refresh_catalog(const char *store_id)
{
    if (!store_id || g_mock_source_count < 0)
        return -1;
    mock_push_event("catalog_ready", store_id, "", 100, "", "");
    mock_push_event("complete", store_id, "", 100, "", "");
    return 0;
}

static int
mock_start_install(const char *store_id, const char *app_id, int action)
{
    if (!store_id || !app_id)
        return -1;
    if (g_mock_source_count < 0)
        mock_reset();
    snprintf(g_mock_active_app, sizeof(g_mock_active_app), "%s", app_id);
    g_mock_active_action = action;
    g_mock_pending_progress = 0;
    mock_push_event("catalog_ready", store_id, "", 100, "", "");
    mock_push_event("download_progress", store_id, app_id, 25, "", "");
    mock_push_event("download_progress", store_id, app_id, 100, "", "");
    mock_push_event("install_progress", store_id, app_id, 50, "", "");
    mock_push_event("install_progress", store_id, app_id, 100, "", "");
    mock_push_event("complete", store_id, app_id, 100, "", "");
    return 0;
}

static int
mock_install(const char *store_id, const char *app_id)
{
    return mock_start_install(store_id, app_id, 1);
}

static int
mock_update(const char *app_id)
{
    const char *sid = (g_mock_source_count > 0) ? g_mock_sources[0].store_id
                                                 : "official";
    return mock_start_install(sid, app_id, 2);
}

static int
mock_uninstall(const char *app_id)
{
    if (!app_id)
        return -1;
    if (g_mock_source_count < 0)
        mock_reset();
    snprintf(g_mock_active_app, sizeof(g_mock_active_app), "%s", app_id);
    g_mock_uninstall_active = 1;
    mock_push_event("complete", "", app_id, 100, "", "");
    return 0;
}

static int
mock_poll(PlayOSStoreEvent *ev)
{
    PlayOSStoreEvent next;
    if (!ev || g_mock_event_count <= 0)
        return 0;
    next = g_mock_events[g_mock_event_head];
    g_mock_event_head = (g_mock_event_head + 1) % MOCK_EVENTS_MAX;
    g_mock_event_count--;
    *ev = next;
    if (next.type == PLAYOS_STORE_EVENT_COMPLETE) {
        if (g_mock_uninstall_active) {
            for (int i = 0; i < g_mock_item_count; i++)
                if (strcmp(g_mock_items[i].app_id, next.app_id) == 0) {
                    g_mock_items[i].installed = 0;
                    g_mock_items[i].installed_version[0] = '\0';
                }
            g_mock_uninstall_active = 0;
        } else if (g_mock_active_app[0]) {
            for (int i = 0; i < g_mock_item_count; i++) {
                if (strcmp(g_mock_items[i].app_id, g_mock_active_app) == 0) {
                    char ver[sizeof(g_mock_items[i].installed_version)];
                    g_mock_items[i].installed = 1;
                    snprintf(ver, sizeof(ver), "%.31s",
                             g_mock_items[i].version);
                    memcpy(g_mock_items[i].installed_version, ver,
                           sizeof(ver));
                }
            }
            g_mock_active_app[0] = '\0';
            g_mock_active_action = 0;
        }
    }
    return 1;
}

static const struct store_backend_ops k_mock_ops = {
    .list_sources = mock_list_sources,
    .add_source = mock_add_source,
    .remove_source = mock_remove_source,
    .list_items = mock_list_items,
    .refresh_catalog = mock_refresh_catalog,
    .install = mock_install,
    .update = mock_update,
    .uninstall = mock_uninstall,
    .poll = mock_poll,
    .reset_mock = mock_reset
};

/* ── real provider (S24 libplayos API) ─────────────────────────────── */

static int real_list_sources(PlayOSStoreSource *o, int m)
{ return playos_store_list_sources(o, m); }
static int real_add_source(const PlayOSStoreSource *s)
{ return playos_store_add_source(s); }
static int real_remove_source(const char *id)
{ return playos_store_remove_source(id); }
static int real_list_items(const char *id, PlayOSStoreItem *o, int m)
{ return playos_store_list_items(id, o, m); }
static int real_refresh_catalog(const char *id)
{ return playos_store_refresh_catalog(id); }
static int real_install(const char *s, const char *a)
{ return playos_store_install(s, a); }
static int real_update(const char *a)
{ return playos_store_update(a); }
static int real_uninstall(const char *a)
{ return playos_store_uninstall(a); }
static int real_poll(PlayOSStoreEvent *ev)
{ return playos_store_poll(ev); }
static void real_reset_mock(void) { }

static const struct store_backend_ops k_real_ops = {
    .list_sources = real_list_sources,
    .add_source = real_add_source,
    .remove_source = real_remove_source,
    .list_items = real_list_items,
    .refresh_catalog = real_refresh_catalog,
    .install = real_install,
    .update = real_update,
    .uninstall = real_uninstall,
    .poll = real_poll,
    .reset_mock = real_reset_mock
};

int
store_backend_is_mock(void)
{
    const char *env = getenv("PLAYOS_STORE_MOCK");
    if (!env || strcmp(env, "1") != 0)
        return 0;
    return access("/etc/playos/devd.enable", F_OK) == 0;
}

const struct store_backend_ops *
store_backend_ops(void)
{
    return store_backend_is_mock() ? &k_mock_ops : &k_real_ops;
}

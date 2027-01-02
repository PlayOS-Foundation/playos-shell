/**
 * store_runtime.c — PlayOS Store screen runtime (Sprint 119)
 *
 * Owns the S24 playos_store_* async request lifecycle, worker event mapping
 * into the shared downloads queue, single-request queueing (QUEUED items
 * auto-start after terminal events), source/catalog loading and Library refresh.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "shell_strings.h"
#include "store_backend.h"
#include "store_model.h"
#include "downloads_ui.h"
#include "store_icon_cache.h"
#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <errno.h>
#include <stdio.h>
#include <string.h>

static void
store_copy(char *dst, size_t n, const char *src)
{
    if (!dst || !n)
        return;
    if (!src)
        src = "";
    {
        size_t len = strlen(src);
        if (len >= n)
            len = n - 1;
        memcpy(dst, src, len);
        dst[len] = '\0';
    }
}

static const char *
store_active_id(const struct playos_shell *s)
{
    const PlayOSStoreSource *src = shell_store_active_source(s);
    return src ? src->store_id : "";
}

static void
store_clear_error(struct playos_shell *s)
{
    s->store.error_code[0] = '\0';
    s->store.error_msg[0] = '\0';
}

static void
store_set_error(struct playos_shell *s, const char *code, const char *msg)
{
    store_copy(s->store.error_code, sizeof(s->store.error_code),
               code ? code : "install_failed");
    store_copy(s->store.error_msg, sizeof(s->store.error_msg), msg);
}

static void
store_error_toast(struct playos_shell *s, const char *code)
{
    char msg[160];
    snprintf(msg, sizeof(msg), "Store: %s", store_model_error_text(code));
    shell_toast_push(s, msg, 3.2);
    shell_ui_tone_play(s, SHELL_TONE_ERROR);
}

const PlayOSStoreSource *
shell_store_active_source(const struct playos_shell *s)
{
    if (!s || s->store.source_count <= 0 || s->store.active_source < 0 ||
        s->store.active_source >= s->store.source_count)
        return NULL;
    return &s->store.sources[s->store.active_source];
}

void
shell_store_init(struct playos_shell *s)
{
    const struct store_backend_ops *ops;

    if (!s)
        return;
    store_icon_cache_clear();
    shell_store_state_reset(&s->store);
    shell_store_detail_state_reset(&s->store_detail);
    shell_store_sources_state_reset(&s->store_sources);
    shell_store_downloads_state_reset(&s->store_downloads);
    ops = store_backend_ops();
    s->store.mock_mode = store_backend_is_mock();
    if (ops->reset_mock && s->store.mock_mode)
        ops->reset_mock();
}

void
shell_store_load_sources(struct playos_shell *s)
{
    const struct store_backend_ops *ops;
    int n;

    if (!s)
        return;
    ops = store_backend_ops();
    memset(s->store.sources, 0, sizeof(s->store.sources));
    s->store.source_count = 0;
    n = ops->list_sources(s->store.sources, SHELL_STORE_MAX_SOURCES);
    if (n > SHELL_STORE_MAX_SOURCES)
        n = SHELL_STORE_MAX_SOURCES;
    if (n > 0)
        s->store.source_count = n;
    if (s->store.active_source < 0 ||
        s->store.active_source >= s->store.source_count)
        s->store.active_source = s->store.source_count > 0 ? 0 : -1;
}

void
shell_store_load_items(struct playos_shell *s)
{
    const struct store_backend_ops *ops;
    const char *sid;
    int n;

    if (!s)
        return;
    sid = store_active_id(s);
    if (!sid[0]) {
        s->store.item_count = 0;
        s->store.catalog_loaded = 0;
        return;
    }
    ops = store_backend_ops();
    n = ops->list_items(sid, s->store.items, SHELL_STORE_MAX_ITEMS);
    if (n >= 0) {
        if (n > SHELL_STORE_MAX_ITEMS)
            n = SHELL_STORE_MAX_ITEMS;
        s->store.item_count = n;
        s->store.catalog_loaded = 1;
    } else {
        s->store.item_count = 0;
        s->store.catalog_loaded = 0;
    }
    if (s->store.cursor < 0)
        s->store.cursor = 0;
    if (s->store.cursor >= s->store.item_count)
        s->store.cursor = s->store.item_count > 0
                        ? s->store.item_count - 1 : 0;
}

void
shell_store_refresh_active(struct playos_shell *s)
{
    const struct store_backend_ops *ops;
    const char *sid;
    int rc;

    if (!s)
        return;
    sid = store_active_id(s);
    if (!sid[0]) {
        shell_set_toast(s, shell_str(SHELL_STR_NO_STORE_SOURCE_CONFIGURED));
        return;
    }
    if (s->store.op_active) {
        shell_set_toast(s, shell_str(SHELL_STR_ANOTHER_STORE_OPERATION_IS_IN_PROGRESS));
        return;
    }
    ops = store_backend_ops();
    store_clear_error(s);
    if (s->store.mock_mode)
        s->store.item_count = 0;
    rc = ops->refresh_catalog(sid);
    if (rc == 0) {
        s->store.loading = 1;
        s->store.op_active = 1;
        s->store.op = SHELL_STORE_OP_REFRESH;
        store_copy(s->store.op_store, sizeof(s->store.op_store), sid);
        s->store.op_app[0] = '\0';
        s->store.op_started_at = s->elapsed_time;
    } else if (rc == -EBUSY) {
        shell_set_toast(s, shell_str(SHELL_STR_ANOTHER_STORE_OPERATION_IS_IN_PROGRESS));
    } else {
        store_set_error(s, "catalog_fetch_failed", "refresh request failed");
        store_error_toast(s, "catalog_fetch_failed");
    }
}

void
shell_store_retry(struct playos_shell *s)
{
    if (!s)
        return;
    if (s->store.source_count <= 0) {
        shell_toast_push(s, shell_str(SHELL_STR_ADD_A_STORE_SOURCE_FIRST), 2.5);
        return;
    }
    store_clear_error(s);
    shell_store_refresh_active(s);
}

void
shell_store_enter(struct playos_shell *s)
{
    if (!s)
        return;
    if (s->store.source_count <= 0)
        shell_store_load_sources(s);
    if (s->store.source_count <= 0) {
        s->store.item_count = 0;
        s->store.catalog_loaded = 0;
        s->store.loading = 0;
        return;
    }
    if (s->store.active_source < 0 ||
        s->store.active_source >= s->store.source_count)
        s->store.active_source = 0;
    shell_store_load_items(s);
    if (s->store.item_count == 0 && !s->store.op_active &&
        !s->store.loading && !s->store.error_code[0])
        shell_store_refresh_active(s);
}

void
shell_store_select_source(struct playos_shell *s, int index, int refresh)
{
    if (!s || s->store.source_count <= 0)
        return;
    if (index < 0 || index >= s->store.source_count)
        index = 0;
    s->store.active_source = index;
    s->store.cursor = 0;
    s->store.top = 0;
    store_clear_error(s);
    shell_store_load_items(s);
    if (refresh && !s->store.op_active)
        shell_store_refresh_active(s);
}

/* Find the oldest queued game item to start next. */
static int
oldest_queued_game(const struct playos_shell *s, struct shell_download_item *out)
{
    const struct shell_download_item *best = NULL;
    int n = shell_downloads_count(&s->downloads);

    for (int i = 0; i < n; i++) {
        const struct shell_download_item *it = shell_downloads_at(&s->downloads, i);
        if (!it || it->state != SHELL_DOWNLOAD_QUEUED)
            continue;
        if (strcmp(it->kind, "update") == 0 || strcmp(it->id, "update") == 0)
            continue;
        if (!best || it->order < best->order)
            best = it;
    }
    if (!best)
        return 0;
    *out = *best;
    return 1;
}

void
shell_store_kick_queue(struct playos_shell *s)
{
    const struct store_backend_ops *ops;

    if (!s || s->store.op_active)
        return;
    ops = store_backend_ops();
    for (int guard = 0; guard < 8; guard++) {
        struct shell_download_item next;
        char id[64], source[64], action[16];
        int rc;
        int is_update;

        if (!oldest_queued_game(s, &next)) {
            s->store.kick_pending = 0;
            return;
        }
        store_copy(id, sizeof(id), next.id);
        store_copy(source, sizeof(source), next.source);
        store_copy(action, sizeof(action), next.action);
        is_update = strcmp(action, "update") == 0;
        if (is_update)
            rc = ops->update(id);
        else
            rc = ops->install(source[0] ? source : store_active_id(s), id);
        if (rc == 0) {
            shell_downloads_activate(&s->downloads, id, s->elapsed_time);
            s->store.op_active = 1;
            s->store.op = is_update ? SHELL_STORE_OP_UPDATE
                                    : SHELL_STORE_OP_INSTALL;
            store_copy(s->store.op_store, sizeof(s->store.op_store),
                       source[0] ? source : store_active_id(s));
            store_copy(s->store.op_app, sizeof(s->store.op_app), id);
            s->store.op_started_at = s->elapsed_time;
            s->store.kick_pending = 0;
            store_clear_error(s);
            return;
        }
        if (rc == -EBUSY) {
            s->store.kick_pending = 1;
            return;
        }
        shell_downloads_fail(&s->downloads, id, "install_failed",
                             s->elapsed_time);
        store_error_toast(s, "install_failed");
        PLAYOS_LOG_W("store", "queue start failed app=%s rc=%d", id, rc);
    }
}

int
shell_store_start_action(struct playos_shell *s, const PlayOSStoreItem *it,
                         const char *action)
{
    const struct shell_download_item *existing;
    struct shell_download_item *q;
    const char *sid;
    char subtitle[128];
    const char *app_id;
    int is_update;

    if (!s || !it)
        return -1;
    app_id = it->app_id;
    is_update = action && strcmp(action, "update") == 0;
    existing = store_model_queue_item(&s->downloads, app_id);
    if (existing && (existing->state == SHELL_DOWNLOAD_ACTIVE ||
                     existing->state == SHELL_DOWNLOAD_QUEUED)) {
        shell_set_toast(s, shell_str(SHELL_STR_THIS_GAME_IS_ALREADY_DOWNLOADING));
        return 1;
    }
    sid = store_active_id(s);
    if (it->size == 0) {
        snprintf(subtitle, sizeof(subtitle), "%s", it->version);
    } else {
        char sz[32];
        store_model_format_size(it->size, sz, sizeof(sz));
        snprintf(subtitle, sizeof(subtitle), "%s • %s", it->version, sz);
    }
    q = shell_downloads_queue(&s->downloads, app_id, "game",
                              it->name[0] ? it->name : app_id, subtitle,
                              (long long)it->size, sid ? sid : "",
                              is_update ? "update" : "install",
                              it->version, s->elapsed_time);
    if (!q) {
        shell_toast_push(s, shell_str(SHELL_STR_DOWNLOAD_QUEUE_IS_FULL), 2.5);
        shell_ui_tone_play(s, SHELL_TONE_ERROR);
        return -1;
    }
    shell_store_kick_queue(s);
    if (q->state == SHELL_DOWNLOAD_QUEUED)
        shell_toast_push(s, shell_str(SHELL_STR_ADDED_TO_DOWNLOAD_QUEUE), 2.2);
    return 0;
}

int
shell_store_start_uninstall(struct playos_shell *s, const char *app_id)
{
    const struct store_backend_ops *ops;
    int rc;

    if (!s || !app_id || !app_id[0])
        return -1;
    if (s->store.op_active) {
        shell_set_toast(s, shell_str(SHELL_STR_ANOTHER_STORE_OPERATION_IS_IN_PROGRESS));
        return -1;
    }
    ops = store_backend_ops();
    store_clear_error(s);
    rc = ops->uninstall(app_id);
    if (rc == 0) {
        s->store.op_active = 1;
        s->store.op = SHELL_STORE_OP_UNINSTALL;
        store_copy(s->store.op_store, sizeof(s->store.op_store), store_active_id(s));
        store_copy(s->store.op_app, sizeof(s->store.op_app), app_id);
        s->store.op_started_at = s->elapsed_time;
        return 0;
    }
    shell_toast_push(s, shell_str(SHELL_STR_COULD_NOT_START_UNINSTALL), 2.5);
    shell_ui_tone_play(s, SHELL_TONE_ERROR);
    return rc;
}

static void
store_launch_game(struct playos_shell *s, const char *app_id)
{
    if (!s || !app_id || !app_id[0])
        return;
#ifdef PLAYOS_TRUSTED_IPC
    {
        int ret = playos_trusted_launch_game(-1, app_id);
        if (ret == 0) {
            snprintf(s->session_game_id, sizeof(s->session_game_id), "%s",
                     app_id);
            s->game_running = true;
            PLAYOS_LOG_I("store", "launch accepted for '%s'", app_id);
        } else {
            PLAYOS_LOG_E("store", "launch failed for '%s'", app_id);
            shell_toast_push(s, shell_str(SHELL_STR_COULD_NOT_LAUNCH_GAME), 2.5);
            shell_ui_tone_play(s, SHELL_TONE_ERROR);
        }
    }
#else
    PLAYOS_LOG_W("store", "launch requested for '%s' (IPC unavailable)", app_id);
    shell_toast_push(s, shell_str(SHELL_STR_LAUNCH_UNAVAILABLE), 2.5);
#endif
}

void
shell_store_open_detail(struct playos_shell *s, const char *app_id)
{
    if (!s || !app_id)
        return;
    shell_store_detail_state_reset(&s->store_detail);
    store_copy(s->store_detail.app_id, sizeof(s->store_detail.app_id), app_id);
    store_copy(s->store_detail.store_id, sizeof(s->store_detail.store_id),
               store_active_id(s));
    s->store_detail.origin = SCREEN_STORE;
    shell_switch_screen(s, SCREEN_STORE_DETAIL);
}

void
shell_store_open_downloads(struct playos_shell *s, enum playos_screen origin)
{
    if (!s)
        return;
    s->store_downloads.origin = (int)origin;
    s->store_downloads.actions = 0;
    s->store_downloads.action = 0;
    shell_switch_screen(s, SCREEN_STORE_DOWNLOADS);
}

void
shell_store_detail_primary(struct playos_shell *s)
{
    const PlayOSStoreItem *item = NULL;
    const struct shell_download_item *q;
    int idx, action;

    if (!s)
        return;
    idx = store_model_find_item(s->store.items, s->store.item_count,
                                s->store_detail.app_id);
    if (idx >= 0)
        item = &s->store.items[idx];
    q = store_model_queue_item(&s->downloads, s->store_detail.app_id);
    if (!item && !q) {
        store_copy(s->store_detail.message,
                   sizeof(s->store_detail.message),
                   "This item is no longer in the store catalog");
        s->store_detail.message_error = 1;
        s->store_detail.message_at = s->elapsed_time;
        return;
    }
    action = store_model_primary_action(item, q);
    s->store_detail.message[0] = '\0';
    s->store_detail.message_error = 0;
    switch (action) {
    case STORE_ACTION_PLAY:
        store_launch_game(s, s->store_detail.app_id);
        break;
    case STORE_ACTION_VIEW_DOWNLOADS:
        shell_store_open_downloads(s, SCREEN_STORE_DETAIL);
        break;
    case STORE_ACTION_RETRY:
        if (shell_downloads_requeue(&s->downloads, s->store_detail.app_id,
                                    s->elapsed_time)) {
            shell_store_kick_queue(s);
            shell_toast_push(s, shell_str(SHELL_STR_ADDED_TO_DOWNLOAD_QUEUE), 2.2);
        }
        break;
    case STORE_ACTION_UPDATE:
    case STORE_ACTION_INSTALL:
        if (!item) {
            store_copy(s->store_detail.message,
                       sizeof(s->store_detail.message),
                       "Item not available in catalog");
            s->store_detail.message_error = 1;
            s->store_detail.message_at = s->elapsed_time;
            break;
        }
        (void)shell_store_start_action(s, item,
            action == STORE_ACTION_UPDATE ? "update" : "install");
        break;
    default:
        break;
    }
}

static void
store_finish_event(struct playos_shell *s, const PlayOSStoreEvent *ev)
{
    char app[128];
    int was_update = (s->store.op == SHELL_STORE_OP_UPDATE);

    store_copy(app, sizeof(app), ev->app_id[0] ? ev->app_id
                                               : s->store.op_app);
    if (s->store.op == SHELL_STORE_OP_REFRESH) {
        s->store.loading = 0;
        s->store.last_refresh_at = s->elapsed_time;
        store_clear_error(s);
        if (ev->store_id[0] &&
            strcmp(ev->store_id, store_active_id(s)) == 0)
            shell_store_load_items(s);
        store_icon_cache_clear();
    } else if (s->store.op == SHELL_STORE_OP_INSTALL ||
               s->store.op == SHELL_STORE_OP_UPDATE) {
        const struct shell_download_item *q =
            store_model_queue_item(&s->downloads, app);
        if (q) {
            long long size = q->size_bytes;
            shell_downloads_complete(&s->downloads, app, size, s->elapsed_time);
        }
        s->store.library_dirty = 1;
        shell_store_load_items(s);
        store_clear_error(s);
        shell_toast_push(s, was_update ? shell_str(SHELL_STR_GAME_UPDATED) : shell_str(SHELL_STR_GAME_INSTALLED), 2.5);
        PLAYOS_LOG_I("store", "%s app=%s", was_update ? "updated" : "installed",
                     app);
    } else if (s->store.op == SHELL_STORE_OP_UNINSTALL) {
        const struct shell_download_item *q =
            store_model_queue_item(&s->downloads, app);
        if (q && q->state != SHELL_DOWNLOAD_ACTIVE)
            shell_downloads_remove(&s->downloads, app);
        s->store.library_dirty = 1;
        shell_store_load_items(s);
        store_clear_error(s);
        if (strcmp(s->store_detail.app_id, app) == 0) {
            s->store_detail.message[0] = '\0';
            s->store_detail.message_error = 0;
        }
        shell_toast_push(s, shell_str(SHELL_STR_GAME_UNINSTALLED), 2.5);
        PLAYOS_LOG_I("store", "uninstalled app=%s", app);
    }
    s->store.op_active = 0;
    s->store.loading = 0;
    s->store.op = SHELL_STORE_OP_NONE;
    s->store.op_store[0] = '\0';
    s->store.op_app[0] = '\0';
}

static void
store_error_event(struct playos_shell *s, const PlayOSStoreEvent *ev)
{
    const char *code = ev->error[0] ? ev->error : "install_failed";
    char app[128];

    store_copy(app, sizeof(app), ev->app_id[0] ? ev->app_id
                                               : s->store.op_app);
    if (s->store.op == SHELL_STORE_OP_REFRESH) {
        s->store.loading = 0;
        store_set_error(s, code, ev->message);
        shell_ui_tone_play(s, SHELL_TONE_ERROR);
    } else if (s->store.op == SHELL_STORE_OP_INSTALL ||
               s->store.op == SHELL_STORE_OP_UPDATE) {
        const struct shell_download_item *q =
            store_model_queue_item(&s->downloads, app);
        if (q)
            shell_downloads_fail(&s->downloads, app, code, s->elapsed_time);
        store_error_toast(s, code);
    } else if (s->store.op == SHELL_STORE_OP_UNINSTALL) {
        store_error_toast(s, code);
        if (strcmp(s->store_detail.app_id, app) == 0) {
            store_copy(s->store_detail.message,
                       sizeof(s->store_detail.message),
                       store_model_error_text(code));
            s->store_detail.message_error = 1;
            s->store_detail.message_at = s->elapsed_time;
        }
    } else {
        store_error_toast(s, code);
    }
    PLAYOS_LOG_W("store", "error op=%d app=%s code=%s message=%s",
                 s->store.op, app, code, ev->message);
    s->store.op_active = 0;
    s->store.loading = 0;
    s->store.op = SHELL_STORE_OP_NONE;
    s->store.op_store[0] = '\0';
    s->store.op_app[0] = '\0';
}

void
shell_store_tick(struct playos_shell *s)
{
    const struct store_backend_ops *ops;
    PlayOSStoreEvent ev;
    int guard = 0;

    if (!s)
        return;
    if (s->store.library_dirty && !s->is_suspended) {
        screen_library_load(s, true);
        library_view_rebuild(s);
        s->store.library_dirty = 0;
    }
    ops = store_backend_ops();
    while (guard++ < 16 && ops->poll(&ev) == 1) {
        switch (ev.type) {
        case PLAYOS_STORE_EVENT_CATALOG_READY:
            if (ev.store_id[0] &&
                strcmp(ev.store_id, store_active_id(s)) == 0)
                shell_store_load_items(s);
            break;
        case PLAYOS_STORE_EVENT_DOWNLOAD_PROGRESS: {
            const struct shell_download_item *q =
                store_model_queue_item(&s->downloads, ev.app_id);
            if (q && q->state == SHELL_DOWNLOAD_ACTIVE) {
                long long done = q->size_bytes > 0
                    ? (long long)((q->size_bytes * ev.percent) / 100)
                    : -1;
                shell_downloads_progress(&s->downloads, ev.app_id,
                                         ev.percent, done, "download",
                                         s->elapsed_time);
            }
            break;
        }
        case PLAYOS_STORE_EVENT_INSTALL_PROGRESS: {
            const struct shell_download_item *q =
                store_model_queue_item(&s->downloads, ev.app_id);
            if (q && q->state == SHELL_DOWNLOAD_ACTIVE)
                shell_downloads_progress(&s->downloads, ev.app_id,
                                         ev.percent, -1, "install",
                                         s->elapsed_time);
            break;
        }
        case PLAYOS_STORE_EVENT_COMPLETE:
            store_finish_event(s, &ev);
            break;
        case PLAYOS_STORE_EVENT_ERROR:
            store_error_event(s, &ev);
            break;
        default:
            break;
        }
    }
    if (!s->store.op_active)
        shell_store_kick_queue(s);
}

int
shell_store_busy(const struct playos_shell *s)
{
    if (!s)
        return 0;
    return s->store.loading || s->store.op_active ||
           s->store.kick_pending;
}

int
shell_store_add_source_api(struct playos_shell *s, const PlayOSStoreSource *src)
{
    const struct store_backend_ops *ops;
    int rc, i, found = -1;

    if (!s || !src)
        return -EINVAL;
    ops = store_backend_ops();
    rc = ops->add_source(src);
    if (rc == 0) {
        shell_store_load_sources(s);
        for (i = 0; i < s->store.source_count; i++) {
            if (strcmp(s->store.sources[i].store_id, src->store_id) == 0) {
                found = i;
                break;
            }
        }
        if (found >= 0)
            shell_store_select_source(s, found, 1);
    }
    return rc;
}

int
shell_store_remove_source_api(struct playos_shell *s, const char *store_id)
{
    const struct store_backend_ops *ops;
    int rc;
    int was_active;

    if (!s || !store_id)
        return -EINVAL;
    ops = store_backend_ops();
    was_active = (strcmp(store_id, store_active_id(s)) == 0);
    rc = ops->remove_source(store_id);
    if (rc == 0) {
        shell_store_load_sources(s);
        if (was_active) {
            s->store.cursor = 0;
            s->store.top = 0;
            shell_store_load_items(s);
            if (s->store.source_count > 0 && !s->store.catalog_loaded &&
                !s->store.op_active)
                shell_store_refresh_active(s);
        }
    }
    return rc;
}

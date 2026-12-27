/**
 * store_model.c — pure PlayOS Store view/status/error model (Sprint 119)
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_model.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static void
copy_trunc(char *dst, size_t dst_sz, const char *src)
{
    if (!dst || !dst_sz)
        return;
    if (!src)
        src = "";
    {
        size_t n = strlen(src);
        if (n >= dst_sz)
            n = dst_sz - 1;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
}

const struct shell_download_item *
store_model_queue_item(const struct shell_downloads *q, const char *app_id)
{
    int n;
    if (!q || !app_id || !app_id[0])
        return NULL;
    n = shell_downloads_count(q);
    for (int i = 0; i < n; i++) {
        const struct shell_download_item *it = shell_downloads_at(q, i);
        if (!it)
            continue;
        if (strcmp(it->kind, "update") == 0 || strcmp(it->id, "update") == 0)
            continue;
        if (strcmp(it->id, app_id) == 0)
            return it;
    }
    return NULL;
}

int
store_model_status(const PlayOSStoreItem *it,
                   const struct shell_download_item *q)
{
    if (q) {
        switch (q->state) {
        case SHELL_DOWNLOAD_ACTIVE:
            if (strcmp(q->step, "install") == 0)
                return STORE_STATUS_INSTALLING;
            return STORE_STATUS_DOWNLOADING;
        case SHELL_DOWNLOAD_QUEUED:
            return STORE_STATUS_QUEUED;
        case SHELL_DOWNLOAD_PAUSED:
            return STORE_STATUS_PAUSED;
        case SHELL_DOWNLOAD_FAILED:
            return STORE_STATUS_FAILED;
        case SHELL_DOWNLOAD_STOPPED:
            return STORE_STATUS_STOPPED;
        default:
            break;
        }
    }
    if (!it)
        return STORE_STATUS_NOT_INSTALLED;
    if (it->installed == 2)
        return STORE_STATUS_UPDATE_AVAILABLE;
    if (it->installed == 1)
        return STORE_STATUS_INSTALLED;
    return STORE_STATUS_NOT_INSTALLED;
}

const char *
store_model_status_label(int status)
{
    switch (status) {
    case STORE_STATUS_QUEUED:          return "QUEUED";
    case STORE_STATUS_DOWNLOADING:     return "DOWNLOADING";
    case STORE_STATUS_INSTALLING:      return "INSTALLING";
    case STORE_STATUS_INSTALLED:       return "INSTALLED";
    case STORE_STATUS_UPDATE_AVAILABLE:return "UPDATE";
    case STORE_STATUS_PAUSED:          return "PAUSED";
    case STORE_STATUS_FAILED:          return "FAILED";
    case STORE_STATUS_STOPPED:         return "STOPPED";
    default:                           return "INSTALL";
    }
}

int
store_model_primary_action(const PlayOSStoreItem *it,
                           const struct shell_download_item *q)
{
    if (q) {
        if (q->state == SHELL_DOWNLOAD_ACTIVE ||
            q->state == SHELL_DOWNLOAD_QUEUED)
            return STORE_ACTION_VIEW_DOWNLOADS;
        if (q->state == SHELL_DOWNLOAD_PAUSED ||
            q->state == SHELL_DOWNLOAD_STOPPED)
            return STORE_ACTION_RETRY;
        if (q->state == SHELL_DOWNLOAD_FAILED) {
            if (strcmp(q->error, "not_entitled") == 0 && it &&
                it->installed_version[0])
                return STORE_ACTION_INSTALL;
            return STORE_ACTION_RETRY;
        }
    }
    if (!it)
        return STORE_ACTION_INSTALL;
    if (it->installed == 2)
        return STORE_ACTION_UPDATE;
    if (it->installed == 1)
        return STORE_ACTION_PLAY;
    return STORE_ACTION_INSTALL;
}

const char *
store_model_action_label(int action)
{
    switch (action) {
    case STORE_ACTION_UPDATE:         return "Update";
    case STORE_ACTION_PLAY:           return "Play";
    case STORE_ACTION_VIEW_DOWNLOADS: return "View Downloads";
    case STORE_ACTION_RETRY:          return "Retry";
    default:                          return "Download & Install";
    }
}

void
store_model_item_view(const PlayOSStoreItem *it,
                      const struct shell_download_item *q,
                      const char *source_id,
                      struct store_item_view *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!it) {
        out->status = store_model_status(NULL, q);
        return;
    }
    copy_trunc(out->app_id, sizeof(out->app_id), it->app_id);
    copy_trunc(out->name, sizeof(out->name),
               it->name[0] ? it->name : it->app_id);
    copy_trunc(out->version, sizeof(out->version), it->version);
    copy_trunc(out->installed_version, sizeof(out->installed_version),
               it->installed_version);
    copy_trunc(out->source, sizeof(out->source),
               source_id ? source_id : "");
    out->size = it->size;
    copy_trunc(out->description, sizeof(out->description), it->description);
    out->status = store_model_status(it, q);
    copy_trunc(out->status_label, sizeof(out->status_label),
               store_model_status_label(out->status));
    if (q) {
        out->percent = q->percent;
        copy_trunc(out->error, sizeof(out->error), q->error);
    }
    if (out->status == STORE_STATUS_DOWNLOADING ||
        out->status == STORE_STATUS_INSTALLING ||
        out->status == STORE_STATUS_QUEUED) {
        if (q && q->percent > 0 && q->percent <= 100) {
            char lbl[32];
            snprintf(lbl, sizeof(lbl), "%s %d%%",
                     store_model_status_label(out->status), q->percent);
            copy_trunc(out->status_label, sizeof(out->status_label), lbl);
        }
    }
}

void
store_model_format_size(uint64_t bytes, char *out, size_t out_sz)
{
    if (!out || out_sz == 0)
        return;
    if (bytes >= 1024ULL * 1024ULL * 1024ULL)
        snprintf(out, out_sz, "%.1f GB",
                 (double)bytes / (1024.0 * 1024.0 * 1024.0));
    else if (bytes >= 1024ULL * 1024ULL)
        snprintf(out, out_sz, "%.1f MB",
                 (double)bytes / (1024.0 * 1024.0));
    else if (bytes >= 1024ULL)
        snprintf(out, out_sz, "%.1f KB", (double)bytes / 1024.0);
    else
        snprintf(out, out_sz, "%llu B", (unsigned long long)bytes);
}

const char *
store_model_error_text(const char *code)
{
    if (!code || !code[0])
        return "Something went wrong";
    if (strcmp(code, "catalog_fetch_failed") == 0)
        return "Store unreachable. Check your connection and try again.";
    if (strcmp(code, "catalog_signature_invalid") == 0)
        return "Store catalog failed verification. Check the store source.";
    if (strcmp(code, "package_unsupported_format") == 0)
        return "This package format is not supported.";
    if (strcmp(code, "package_signature_invalid") == 0)
        return "This package failed signature verification.";
    if (strcmp(code, "package_hash_mismatch") == 0)
        return "This package failed integrity verification.";
    if (strcmp(code, "api_too_new") == 0)
        return "This game needs a newer PlayOS version.";
    if (strcmp(code, "arch_mismatch") == 0)
        return "This package is not built for this device.";
    if (strcmp(code, "insufficient_space") == 0)
        return "Not enough free space to download or install.";
    if (strcmp(code, "not_entitled") == 0)
        return "Installed outside the Store — use Install to replace it.";
    if (strcmp(code, "install_failed") == 0)
        return "Installation failed. The previous version is unchanged.";
    return code;
}

int
store_model_find_item(const PlayOSStoreItem *items, int count,
                      const char *app_id)
{
    if (!items || !app_id || count <= 0)
        return -1;
    for (int i = 0; i < count; i++) {
        if (strcmp(items[i].app_id, app_id) == 0)
            return i;
    }
    return -1;
}

int
store_model_cycle_source(int current, int delta, int count)
{
    if (count <= 0)
        return -1;
    if (current < 0 || current >= count)
        current = 0;
    return ((current + delta) % count + count) % count;
}

int
store_model_valid_store_id(const char *id)
{
    size_t n;
    if (!id)
        return 0;
    n = strlen(id);
    if (n == 0 || n > 63 || strstr(id, ".."))
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') ||
                 (i > 0 && (c == '.' || c == '_' || c == '-'));
        if (!ok)
            return 0;
    }
    return 1;
}

int
store_model_valid_catalog_url(const char *url, int allow_http)
{
    const char *p;
    if (!url || !*url)
        return 0;
    if (strncmp(url, "https://", 8) == 0)
        p = url + 8;
    else if (allow_http && strncmp(url, "http://", 7) == 0)
        p = url + 7;
    else
        return 0;
    if (!*p || strlen(url) >= 512)
        return 0;
    for (; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
            return 0;
    }
    return 1;
}

static int
hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int
store_model_valid_public_key(const char *key)
{
    size_t n;
    int i;
    if (!key)
        return 0;
    n = strlen(key);
    if (n == 64) {
        for (i = 0; i < 64; i++)
            if (hexval((unsigned char)key[i]) < 0)
                return 0;
        return 1;
    }
    if (n == 44) {
        static const char *alpha =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (i = 0; i < 43; i++)
            if (!strchr(alpha, key[i]))
                return 0;
        return key[43] == '=';
    }
    return 0;
}

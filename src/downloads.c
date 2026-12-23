/**
 * downloads.c — shared shell download queue
 *
 * SPDX-License-Identifier: MIT
 */

#include "downloads.h"

#include <stdio.h>
#include <string.h>

static void
copy_str(char *dst, size_t dst_sz, const char *src)
{
    if (!dst || dst_sz == 0)
        return;
    if (!src)
        src = "";
    snprintf(dst, dst_sz, "%s", src);
}

static struct shell_download_item *
downloads_find(struct shell_downloads *q, const char *id)
{
    if (!q || !id || !id[0])
        return NULL;
    for (int i = 0; i < q->count; i++) {
        if (strcmp(q->items[i].id, id) == 0)
            return &q->items[i];
    }
    return NULL;
}

static struct shell_download_item *
downloads_alloc(struct shell_downloads *q)
{
    if (!q)
        return NULL;
    if (q->count < SHELL_DOWNLOAD_MAX)
        return &q->items[q->count++];

    /* Recycle the oldest finished entry; never evict an active download. */
    struct shell_download_item *oldest = NULL;
    for (int i = 0; i < q->count; i++) {
        struct shell_download_item *it = &q->items[i];
        if (it->state == SHELL_DOWNLOAD_ACTIVE)
            continue;
        if (!oldest || it->updated_at < oldest->updated_at)
            oldest = it;
    }
    if (oldest) {
        memset(oldest, 0, sizeof(*oldest));
        return oldest;
    }
    return NULL;
}

static void
downloads_fill(struct shell_download_item *it, const char *id,
               const char *kind, const char *title, const char *subtitle)
{
    memset(it, 0, sizeof(*it));
    copy_str(it->id, sizeof(it->id), id);
    copy_str(it->kind, sizeof(it->kind), kind ? kind : "download");
    copy_str(it->title, sizeof(it->title), title ? title : id);
    copy_str(it->subtitle, sizeof(it->subtitle), subtitle);
}

void
shell_downloads_init(struct shell_downloads *q)
{
    if (q)
        memset(q, 0, sizeof(*q));
}

struct shell_download_item *
shell_downloads_begin(struct shell_downloads *q, const char *id,
                      const char *kind, const char *title,
                      const char *subtitle, long long size_bytes, double now)
{
    struct shell_download_item *it;

    if (!q || !id || !id[0])
        return NULL;
    it = downloads_find(q, id);
    if (!it)
        it = downloads_alloc(q);
    if (!it)
        return NULL;

    downloads_fill(it, id, kind, title, subtitle);
    it->state = SHELL_DOWNLOAD_ACTIVE;
    it->percent = 0;
    it->size_bytes = size_bytes > 0 ? size_bytes : 0;
    it->done_bytes = 0;
    copy_str(it->step, sizeof(it->step), "download");
    it->updated_at = now;
    return it;
}

void
shell_downloads_progress(struct shell_downloads *q, const char *id,
                         int percent, long long done_bytes,
                         const char *step, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || it->state != SHELL_DOWNLOAD_ACTIVE)
        return;
    if (percent >= 0) {
        if (percent > 100)
            percent = 100;
        it->percent = percent;
    }
    if (done_bytes >= 0)
        it->done_bytes = done_bytes;
    if (step && step[0])
        copy_str(it->step, sizeof(it->step), step);
    it->updated_at = now;
}

void
shell_downloads_complete(struct shell_downloads *q, const char *id,
                         long long size_bytes, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it)
        return;
    if (size_bytes > 0)
        it->size_bytes = size_bytes;
    it->state = SHELL_DOWNLOAD_COMPLETED;
    it->percent = 100;
    it->done_bytes = it->size_bytes;
    copy_str(it->step, sizeof(it->step), "ready");
    it->error[0] = '\0';
    it->updated_at = now;
}

void
shell_downloads_record_completed(struct shell_downloads *q, const char *id,
                                 const char *kind, const char *title,
                                 const char *subtitle, long long size_bytes,
                                 double now)
{
    struct shell_download_item *it;

    if (!q || !id || !id[0])
        return;
    it = downloads_find(q, id);
    if (!it) {
        it = downloads_alloc(q);
        if (!it)
            return;
        downloads_fill(it, id, kind, title, subtitle);
    } else if (it->state == SHELL_DOWNLOAD_ACTIVE) {
        shell_downloads_complete(q, id, size_bytes, now);
        return;
    }
    shell_downloads_complete(q, id, size_bytes, now);
}

void
shell_downloads_fail(struct shell_downloads *q, const char *id,
                     const char *error, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || it->state != SHELL_DOWNLOAD_ACTIVE)
        return;
    it->state = SHELL_DOWNLOAD_FAILED;
    copy_str(it->error, sizeof(it->error), error ? error : "Download failed");
    copy_str(it->step, sizeof(it->step), "error");
    it->updated_at = now;
}

int
shell_downloads_active_count(const struct shell_downloads *q)
{
    int n = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; i++)
        if (q->items[i].state == SHELL_DOWNLOAD_ACTIVE)
            n++;
    return n;
}

const struct shell_download_item *
shell_downloads_active_at(const struct shell_downloads *q, int index)
{
    if (!q || index < 0)
        return NULL;
    for (int i = 0; i < q->count; i++) {
        if (q->items[i].state != SHELL_DOWNLOAD_ACTIVE)
            continue;
        if (index-- == 0)
            return &q->items[i];
    }
    return NULL;
}

static bool
downloads_is_recent(const struct shell_download_item *it)
{
    return it->state == SHELL_DOWNLOAD_COMPLETED ||
           it->state == SHELL_DOWNLOAD_FAILED;
}

int
shell_downloads_recent_count(const struct shell_downloads *q)
{
    int n = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; i++)
        if (downloads_is_recent(&q->items[i]))
            n++;
    return n;
}

const struct shell_download_item *
shell_downloads_recent_at(const struct shell_downloads *q, int index)
{
    if (!q || index < 0)
        return NULL;
    for (int i = 0; i < q->count; i++) {
        const struct shell_download_item *it = &q->items[i];
        int rank = 0;

        if (!downloads_is_recent(it))
            continue;
        for (int j = 0; j < q->count; j++) {
            const struct shell_download_item *other = &q->items[j];
            if (i == j || !downloads_is_recent(other))
                continue;
            if (other->updated_at > it->updated_at ||
                (other->updated_at == it->updated_at && j > i))
                rank++;
        }
        if (rank == index)
            return it;
    }
    return NULL;
}

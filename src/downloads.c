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

    /* Recycle the oldest finished entry; never evict an active/paused one. */
    struct shell_download_item *oldest = NULL;
    for (int i = 0; i < q->count; i++) {
        struct shell_download_item *it = &q->items[i];
        if (it->state == SHELL_DOWNLOAD_ACTIVE ||
            it->state == SHELL_DOWNLOAD_PAUSED)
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
    it->started_at = now;
    it->updated_at = now;
    it->order = ++q->next_order;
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
        it->started_at = now;
        it->order = ++q->next_order;
    }
    shell_downloads_complete(q, id, size_bytes, now);
}

void
shell_downloads_fail(struct shell_downloads *q, const char *id,
                     const char *error, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || (it->state != SHELL_DOWNLOAD_ACTIVE &&
                it->state != SHELL_DOWNLOAD_PAUSED))
        return;
    it->state = SHELL_DOWNLOAD_FAILED;
    copy_str(it->error, sizeof(it->error), error ? error : "Download failed");
    copy_str(it->step, sizeof(it->step), "error");
    it->updated_at = now;
}

bool
shell_downloads_pause(struct shell_downloads *q, const char *id, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || it->state != SHELL_DOWNLOAD_ACTIVE)
        return false;
    it->state = SHELL_DOWNLOAD_PAUSED;
    copy_str(it->step, sizeof(it->step), "paused");
    it->updated_at = now;
    return true;
}

bool
shell_downloads_resume(struct shell_downloads *q, const char *id, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || it->state != SHELL_DOWNLOAD_PAUSED)
        return false;
    it->state = SHELL_DOWNLOAD_ACTIVE;
    copy_str(it->step, sizeof(it->step), "download");
    it->updated_at = now;
    return true;
}

bool
shell_downloads_stop(struct shell_downloads *q, const char *id, double now)
{
    struct shell_download_item *it = downloads_find(q, id);

    if (!it || (it->state != SHELL_DOWNLOAD_ACTIVE &&
                it->state != SHELL_DOWNLOAD_PAUSED))
        return false;
    it->state = SHELL_DOWNLOAD_STOPPED;
    copy_str(it->step, sizeof(it->step), "stopped");
    it->updated_at = now;
    return true;
}

bool
shell_downloads_remove(struct shell_downloads *q, const char *id)
{
    if (!q || !id || !id[0])
        return false;
    for (int i = 0; i < q->count; i++) {
        if (strcmp(q->items[i].id, id) != 0)
            continue;
        if (i + 1 < q->count)
            memmove(&q->items[i], &q->items[i + 1],
                    (size_t)(q->count - i - 1) * sizeof(q->items[0]));
        q->count--;
        memset(&q->items[q->count], 0, sizeof(q->items[0]));
        return true;
    }
    return false;
}

int
shell_downloads_clear_completed(struct shell_downloads *q)
{
    int removed = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; ) {
        if (q->items[i].state != SHELL_DOWNLOAD_COMPLETED) {
            i++;
            continue;
        }
        if (i + 1 < q->count)
            memmove(&q->items[i], &q->items[i + 1],
                    (size_t)(q->count - i - 1) * sizeof(q->items[0]));
        q->count--;
        memset(&q->items[q->count], 0, sizeof(q->items[0]));
        removed++;
    }
    return removed;
}

int
shell_downloads_count(const struct shell_downloads *q)
{
    return q ? q->count : 0;
}

const struct shell_download_item *
shell_downloads_at(const struct shell_downloads *q, int index)
{
    if (!q || index < 0 || index >= q->count)
        return NULL;
    for (int i = 0; i < q->count; i++) {
        const struct shell_download_item *it = &q->items[i];
        int rank = 0;

        for (int j = 0; j < q->count; j++) {
            const struct shell_download_item *other = &q->items[j];
            if (i == j)
                continue;
            if (other->order > it->order ||
                (other->order == it->order && j > i))
                rank++;
        }
        if (rank == index)
            return it;
    }
    return NULL;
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

int
shell_downloads_paused_count(const struct shell_downloads *q)
{
    int n = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; i++)
        if (q->items[i].state == SHELL_DOWNLOAD_PAUSED)
            n++;
    return n;
}

int
shell_downloads_completed_count(const struct shell_downloads *q)
{
    int n = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; i++)
        if (q->items[i].state == SHELL_DOWNLOAD_COMPLETED)
            n++;
    return n;
}

int
shell_downloads_finished_count(const struct shell_downloads *q)
{
    int n = 0;

    if (!q)
        return 0;
    for (int i = 0; i < q->count; i++)
        if (q->items[i].state == SHELL_DOWNLOAD_COMPLETED ||
            q->items[i].state == SHELL_DOWNLOAD_FAILED ||
            q->items[i].state == SHELL_DOWNLOAD_STOPPED)
            n++;
    return n;
}

const struct shell_download_item *
shell_downloads_active_at(const struct shell_downloads *q, int index)
{
    int total;

    if (!q || index < 0)
        return NULL;
    total = shell_downloads_count(q);
    for (int i = 0; i < total; i++) {
        const struct shell_download_item *it = shell_downloads_at(q, i);

        if (!it || it->state != SHELL_DOWNLOAD_ACTIVE)
            continue;
        if (index-- == 0)
            return it;
    }
    return NULL;
}

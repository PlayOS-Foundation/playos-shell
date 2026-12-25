#define _GNU_SOURCE
/**
 * downloads.c — shared shell download queue
 *
 * SPDX-License-Identifier: MIT
 */

#include "downloads.h"
#include "json_util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
    q->dirty = true;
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
    q->dirty = true;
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
    q->dirty = true;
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
    q->dirty = true;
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
    q->dirty = true;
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
    q->dirty = true;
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
    q->dirty = true;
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
        q->dirty = true;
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
        q->dirty = true;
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

/* ── Global queue persistence ────────────────────────────────────────── */

#define DOWNLOADS_STORE_MAX 32768
#define DOWNLOADS_STORE_VERSION 1

bool
shell_downloads_dirty(const struct shell_downloads *q)
{
    return q && q->dirty;
}

static int
dl_escape(const char *in, char *out, size_t outsz)
{
    size_t o = 0;
    if (!out || outsz == 0)
        return -1;
    for (const char *p = in ? in : ""; *p; p++) {
        unsigned char c = (unsigned char)*p;
        const char *esc = NULL;
        char buf[8];
        if (c == '"') esc = "\\\"";
        else if (c == '\\') esc = "\\\\";
        else if (c == '\n') esc = "\\n";
        else if (c == '\r') esc = "\\r";
        else if (c == '\t') esc = "\\t";
        else if (c < 0x20) {
            snprintf(buf, sizeof(buf), "\\u%04x", c);
            esc = buf;
        }
        if (esc) {
            size_t n = strlen(esc);
            if (o + n + 1 >= outsz) return -1;
            memcpy(out + o, esc, n);
            o += n;
        } else {
            if (o + 2 >= outsz) return -1;
            out[o++] = (char)c;
        }
    }
    out[o] = '\0';
    return 0;
}

static int
dl_append(char *buf, size_t bufsz, size_t *pos, const char *text)
{
    size_t n = strlen(text);
    if (*pos + n + 1 > bufsz)
        return -1;
    memcpy(buf + *pos, text, n);
    *pos += n;
    buf[*pos] = '\0';
    return 0;
}

static int
dl_append_item(char *buf, size_t bufsz, size_t *pos,
               const struct shell_download_item *it, int first)
{
    char e_id[160], e_kind[64], e_title[256], e_subtitle[320];
    char e_step[96], e_error[320], chunk[2048];

    if (dl_escape(it->id, e_id, sizeof(e_id)) != 0 ||
        dl_escape(it->kind, e_kind, sizeof(e_kind)) != 0 ||
        dl_escape(it->title, e_title, sizeof(e_title)) != 0 ||
        dl_escape(it->subtitle, e_subtitle, sizeof(e_subtitle)) != 0 ||
        dl_escape(it->step, e_step, sizeof(e_step)) != 0 ||
        dl_escape(it->error, e_error, sizeof(e_error)) != 0)
        return -1;
    snprintf(chunk, sizeof(chunk),
             "%s{\"id\":\"%s\",\"kind\":\"%s\",\"title\":\"%s\","
             "\"subtitle\":\"%s\",\"state\":%d,\"percent\":%d,"
             "\"size\":%lld,\"done\":%lld,\"step\":\"%s\",\"error\":\"%s\","
             "\"started\":%lld,\"updated\":%lld,\"order\":%llu}",
             first ? "" : ",", e_id, e_kind, e_title, e_subtitle,
             (int)it->state, it->percent, it->size_bytes, it->done_bytes,
             e_step, e_error,
             (long long)(it->started_at * 1000.0),
             (long long)(it->updated_at * 1000.0),
             (unsigned long long)it->order);
    return dl_append(buf, bufsz, pos, chunk);
}

static int
dl_build_json(const struct shell_downloads *q, char *buf, size_t bufsz)
{
    char chunk[128];
    size_t pos = 0;
    buf[0] = '\0';
    snprintf(chunk, sizeof(chunk), "{\"v\":%d,\"next_order\":%llu,\"items\":[",
             DOWNLOADS_STORE_VERSION, (unsigned long long)q->next_order);
    if (dl_append(buf, bufsz, &pos, chunk) != 0)
        return -1;
    int first = 1;
    for (int i = 0; i < q->count && i < SHELL_DOWNLOAD_MAX; i++) {
        if (dl_append_item(buf, bufsz, &pos, &q->items[i], first) != 0)
            return -1;
        first = 0;
    }
    return dl_append(buf, bufsz, &pos, "]}");
}

static int
dl_ensure_parent(const char *path)
{
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash)
        return 0;
    *slash = '\0';
    if (!dir[0])
        return 0;
    for (char *p = dir + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(dir, 0755) != 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }
    if (mkdir(dir, 0755) != 0 && errno != EEXIST)
        return -1;
    return 0;
}

static int
dl_copy_file(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY);
    if (in < 0) return -1;
    char data[DOWNLOADS_STORE_MAX];
    ssize_t n = read(in, data, sizeof(data));
    close(in);
    if (n < 0) return -1;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) return -1;
    int ok = (write(out, data, (size_t)n) == n);
    if (ok) (void)fsync(out);
    close(out);
    return ok ? 0 : -1;
}

int
shell_downloads_save(struct shell_downloads *q, const char *path)
{
    char json[DOWNLOADS_STORE_MAX];
    char tmp[600], bak[600], dir[512];
    int fd;

    if (!q || !path || !path[0])
        return -1;
    if (dl_build_json(q, json, sizeof(json)) != 0)
        return -1;
    if (dl_ensure_parent(path) != 0)
        return -1;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    size_t len = strlen(json);
    if (write(fd, json, len) != (ssize_t)len || fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    close(fd);
    if (access(path, F_OK) == 0) {
        (void)unlink(bak);
        (void)dl_copy_file(path, bak);
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        int dfd = open(dir[0] ? dir : "/", O_RDONLY | O_DIRECTORY);
        if (dfd >= 0) {
            (void)fsync(dfd);
            close(dfd);
        }
    }
    q->dirty = false;
    return 0;
}

static int
dl_parse_store(struct shell_downloads *q, const char *json)
{
    int v = 0;
    long long next_order = 0;
    struct shell_downloads out;

    if (!json_util_get_int(json, "v", &v) || v != DOWNLOADS_STORE_VERSION)
        return -1;
    shell_downloads_init(&out);
    if (json_util_get_ll(json, "next_order", &next_order) && next_order > 0)
        out.next_order = (unsigned long)next_order;
    for (int i = 0; i < SHELL_DOWNLOAD_MAX; i++) {
        char obj[2048];
        struct shell_download_item it;
        int state = 0, percent = 0;
        long long size = 0, done = 0, started = 0, updated = 0, order = 0;

        if (!json_util_get_array_object(json, "items", i, obj, sizeof(obj)))
            break;
        memset(&it, 0, sizeof(it));
        if (!json_util_get_string(obj, "id", it.id, sizeof(it.id)) ||
            !it.id[0])
            continue;
        (void)json_util_get_string(obj, "kind", it.kind, sizeof(it.kind));
        (void)json_util_get_string(obj, "title", it.title, sizeof(it.title));
        (void)json_util_get_string(obj, "subtitle", it.subtitle,
                                   sizeof(it.subtitle));
        (void)json_util_get_string(obj, "step", it.step, sizeof(it.step));
        (void)json_util_get_string(obj, "error", it.error, sizeof(it.error));
        if (!json_util_get_int(obj, "state", &state) ||
            state < SHELL_DOWNLOAD_ACTIVE || state > SHELL_DOWNLOAD_STOPPED)
            continue;
        it.state = (enum shell_download_state)state;
        (void)json_util_get_int(obj, "percent", &percent);
        if (percent < 0) percent = 0;
        if (percent > 100) percent = 100;
        it.percent = percent;
        (void)json_util_get_ll(obj, "size", &size);
        (void)json_util_get_ll(obj, "done", &done);
        (void)json_util_get_ll(obj, "started", &started);
        (void)json_util_get_ll(obj, "updated", &updated);
        (void)json_util_get_ll(obj, "order", &order);
        it.size_bytes = size > 0 ? size : 0;
        it.done_bytes = done > 0 ? done : 0;
        it.started_at = (double)started / 1000.0;
        it.updated_at = (double)updated / 1000.0;
        it.order = (unsigned long)(order > 0 ? order : 0);
        if (it.order > out.next_order)
            out.next_order = it.order;
        if (it.state == SHELL_DOWNLOAD_ACTIVE) {
            it.state = SHELL_DOWNLOAD_PAUSED;
            copy_str(it.step, sizeof(it.step), "interrupted");
        }
        out.items[out.count++] = it;
    }
    out.dirty = false;
    *q = out;
    return 0;
}

int
shell_downloads_load(struct shell_downloads *q, const char *path)
{
    FILE *f;
    char *buf;
    size_t n;
    char bad[600], bak[600];

    if (!q)
        return -1;
    shell_downloads_init(q);
    if (!path || !path[0] || access(path, F_OK) != 0)
        return 0;
    buf = malloc(DOWNLOADS_STORE_MAX);
    if (!buf)
        return -1;
    f = fopen(path, "r");
    if (!f) {
        free(buf);
        return -1;
    }
    n = fread(buf, 1, DOWNLOADS_STORE_MAX - 1, f);
    fclose(f);
    buf[n] = '\0';
    if (dl_parse_store(q, buf) == 0) {
        free(buf);
        return 0;
    }
    free(buf);
    snprintf(bad, sizeof(bad), "%s.bad", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);
    (void)unlink(bad);
    (void)rename(path, bad);
    shell_downloads_init(q);
    f = fopen(bak, "r");
    if (!f)
        return -1;
    buf = malloc(DOWNLOADS_STORE_MAX);
    if (!buf) {
        fclose(f);
        return -1;
    }
    n = fread(buf, 1, DOWNLOADS_STORE_MAX - 1, f);
    fclose(f);
    buf[n] = '\0';
    int rc = dl_parse_store(q, buf);
    free(buf);
    return rc;
}

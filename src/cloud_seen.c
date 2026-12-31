/**
 * cloud_seen.c — persistent last-seen trophy unlocks (Sprint 113)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_paths.h"
#include "cloud_seen.h"
#include "json_util.h"
#include "playos-runtime/store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CLOUD_SEEN_STORE_MAX 32768U
#define CLOUD_SEEN_DEFAULT_PATH "/data/config/cloud-last-seen.json"

static const char *seen_path(void)
{
    static char path[512];
    const char *p = getenv("PLAYOS_CLOUD_SEEN_PATH");
    if (p && p[0])
        return p;
    if (path[0] == '\0' &&
        shell_data_path(path, sizeof(path), "config/cloud-last-seen.json") != 0)
        snprintf(path, sizeof(path), "%s", CLOUD_SEEN_DEFAULT_PATH);
    return path;
}

int cloud_seen_load(const char *profile_id, struct cloud_seen_state *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    const char *pid = (profile_id && profile_id[0]) ? profile_id : "default";
    struct playos_store st;
    char buf[CLOUD_SEEN_STORE_MAX];
    size_t len = 0;
    char detail[256];

    if (playos_store_init(&st, seen_path(), 0644, CLOUD_SEEN_STORE_MAX) !=
        PLAYOS_STORE_OK)
        return -1;
    int rc = playos_store_load(&st, buf, sizeof(buf), &len, detail,
                               sizeof(detail));
    if (rc != PLAYOS_STORE_OK)
        return -1;
    char prof[33] = {0};
    if (!json_util_get_string(buf, "profile", prof, sizeof(prof)) ||
        strcmp(prof, pid) != 0)
        return 0;
    for (int i = 0; i < CLOUD_SEEN_MAX; i++) {
        char id[CLOUD_SEEN_ID_LEN];
        if (!json_util_get_array_string(buf, "seen", i, id, sizeof(id)))
            break;
        if (id[0] && !cloud_seen_contains(out, id)) {
            snprintf(out->ids[out->count++], CLOUD_SEEN_ID_LEN, "%s", id);
        }
    }
    return 0;
}

int cloud_seen_save(const char *profile_id, const struct cloud_seen_state *st)
{
    if (!st) return -1;
    const char *pid = (profile_id && profile_id[0]) ? profile_id : "default";
    char json[CLOUD_SEEN_STORE_MAX];
    int off = snprintf(json, sizeof(json),
                       "{\"v\":1,\"profile\":\"%.32s\",\"seen\":[", pid);
    for (int i = 0; i < st->count && off < (int)sizeof(json) - 80; i++) {
        off += snprintf(json + off, sizeof(json) - (size_t)off, "%s\"%.80s\"",
                        i ? "," : "", st->ids[i]);
    }
    if (off >= (int)sizeof(json) - 3)
        off = (int)sizeof(json) - 3;
    snprintf(json + off, sizeof(json) - (size_t)off, "]}");

    struct playos_store stt;
    if (playos_store_init(&stt, seen_path(), 0644, CLOUD_SEEN_STORE_MAX) !=
        PLAYOS_STORE_OK)
        return -1;
    stt.lock_timeout_ms = 250;
    return playos_store_save(&stt, json, strlen(json)) == PLAYOS_STORE_OK ? 0 : -1;
}

int cloud_seen_contains(const struct cloud_seen_state *st, const char *id)
{
    if (!st || !id) return 0;
    for (int i = 0; i < st->count; i++)
        if (strcmp(st->ids[i], id) == 0) return 1;
    return 0;
}

void cloud_seen_add(struct cloud_seen_state *st, const char *id)
{
    if (!st || !id || !id[0] || cloud_seen_contains(st, id)) return;
    if (st->count >= CLOUD_SEEN_MAX) return;
    snprintf(st->ids[st->count++], CLOUD_SEEN_ID_LEN, "%s", id);
}

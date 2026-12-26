/**
 * cloud_ui.c — shared shell cloud worker ownership (Sprint 113)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "cloud_worker.h"
#include "playos/playos_cloud.h"

static int cloud_fetch_default(const char *profile_id, const char *service,
                               const char *title, const char *path,
                               char **json_out, size_t *len)
{
    return playos_cloud_shell_get(profile_id, service, title, path,
                                  json_out, len);
}

struct cloud_worker *shell_cloud_worker(struct playos_shell *s)
{
    if (!s) return NULL;
    if (!s->cloud_worker)
        s->cloud_worker = cloud_worker_create(cloud_fetch_default);
    return s->cloud_worker;
}

void shell_cloud_worker_shutdown(struct playos_shell *s)
{
    if (!s) return;
    if (s->cloud_worker) {
        cloud_worker_destroy(s->cloud_worker);
        s->cloud_worker = NULL;
    }
}

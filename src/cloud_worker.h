/**
 * cloud_worker.h — bounded background cloud refresh worker (Sprint 113)
 *
 * One pthread owns the network call; update/draw only poll a mutex-protected
 * result slot. Results carry a generation so stale replies are ignored.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_CLOUD_WORKER_H
#define PLAYOS_CLOUD_WORKER_H

#include <stddef.h>

struct cloud_worker;

struct cloud_request {
    int  generation;
    char profile[33];
    char service[65];
    char title[128];
    char path[320];
};

struct cloud_result {
    int    generation;
    int    rc;
    char  *json;
    size_t len;
};

/* Provider signature matches playos_cloud_shell_get (and a fake in tests). */
typedef int (*cloud_fetch_fn)(const char *profile_id, const char *service,
                              const char *title, const char *path,
                              char **json_out, size_t *len);

struct cloud_worker *cloud_worker_create(cloud_fetch_fn fetch);
void cloud_worker_destroy(struct cloud_worker *w);
int  cloud_worker_submit(struct cloud_worker *w, const struct cloud_request *req);
/* Returns 1 when a result was taken (caller frees out->json), 0 when none. */
int  cloud_worker_poll(struct cloud_worker *w, struct cloud_result *out);
int  cloud_worker_busy(struct cloud_worker *w);

/* Pure generation guard for tests and screens. */
struct cloud_refresh_guard {
    int generation;
    int pending;
    int refreshing;
    int last_rc;
};
void cloud_refresh_init(struct cloud_refresh_guard *g);
int  cloud_refresh_begin(struct cloud_refresh_guard *g);
int  cloud_refresh_complete(struct cloud_refresh_guard *g, int generation,
                            int rc);

#endif /* PLAYOS_CLOUD_WORKER_H */

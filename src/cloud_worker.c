/**
 * cloud_worker.c — bounded background cloud refresh worker (Sprint 113)
 *
 * SPDX-License-Identifier: MIT
 */

#include "cloud_worker.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct cloud_worker {
    pthread_t       thread;
    pthread_mutex_t lock;
    pthread_cond_t  cond;
    cloud_fetch_fn  fetch;
    int             stop;
    int             has_req;
    int             has_res;
    struct cloud_request req;
    struct cloud_result  res;
};

static void *worker_main(void *arg)
{
    struct cloud_worker *w = arg;
    for (;;) {
        struct cloud_request req;
        cloud_fetch_fn fetch;
        pthread_mutex_lock(&w->lock);
        while (!w->stop && !w->has_req)
            pthread_cond_wait(&w->cond, &w->lock);
        if (w->stop) {
            pthread_mutex_unlock(&w->lock);
            break;
        }
        req = w->req;
        fetch = w->fetch;
        w->has_req = 0;
        pthread_mutex_unlock(&w->lock);

        char *json = NULL;
        size_t len = 0;
        int rc = fetch ? fetch(req.profile, req.service, req.title, req.path,
                               &json, &len) : -1;

        pthread_mutex_lock(&w->lock);
        if (w->res.json) free(w->res.json);
        w->res.generation = req.generation;
        w->res.rc = rc;
        w->res.json = json;
        w->res.len = len;
        w->has_res = 1;
        pthread_mutex_unlock(&w->lock);
    }
    return NULL;
}

struct cloud_worker *cloud_worker_create(cloud_fetch_fn fetch)
{
    struct cloud_worker *w = calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->fetch = fetch;
    pthread_mutex_init(&w->lock, NULL);
    pthread_cond_init(&w->cond, NULL);
    if (pthread_create(&w->thread, NULL, worker_main, w) != 0) {
        pthread_mutex_destroy(&w->lock);
        pthread_cond_destroy(&w->cond);
        free(w);
        return NULL;
    }
    return w;
}

void cloud_worker_destroy(struct cloud_worker *w)
{
    if (!w) return;
    pthread_mutex_lock(&w->lock);
    w->stop = 1;
    pthread_cond_signal(&w->cond);
    pthread_mutex_unlock(&w->lock);
    pthread_join(w->thread, NULL);
    free(w->res.json);
    pthread_mutex_destroy(&w->lock);
    pthread_cond_destroy(&w->cond);
    free(w);
}

int cloud_worker_submit(struct cloud_worker *w, const struct cloud_request *req)
{
    if (!w || !req) return -1;
    pthread_mutex_lock(&w->lock);
    w->req = *req;
    w->has_req = 1;
    pthread_cond_signal(&w->cond);
    pthread_mutex_unlock(&w->lock);
    return 0;
}

int cloud_worker_poll(struct cloud_worker *w, struct cloud_result *out)
{
    if (!w || !out) return 0;
    pthread_mutex_lock(&w->lock);
    if (!w->has_res) {
        pthread_mutex_unlock(&w->lock);
        return 0;
    }
    *out = w->res;
    w->has_res = 0;
    w->res.json = NULL;
    w->res.len = 0;
    pthread_mutex_unlock(&w->lock);
    return 1;
}

int cloud_worker_busy(struct cloud_worker *w)
{
    int busy;
    if (!w) return 0;
    pthread_mutex_lock(&w->lock);
    busy = w->has_req || w->has_res;
    pthread_mutex_unlock(&w->lock);
    return busy;
}

void cloud_refresh_init(struct cloud_refresh_guard *g)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
}

int cloud_refresh_begin(struct cloud_refresh_guard *g)
{
    if (!g) return -1;
    g->generation++;
    g->pending = 1;
    g->refreshing = 1;
    g->last_rc = 0;
    return g->generation;
}

int cloud_refresh_complete(struct cloud_refresh_guard *g, int generation,
                           int rc)
{
    if (!g) return 0;
    if (generation != g->generation) return 0; /* stale */
    g->pending = 0;
    g->refreshing = 0;
    g->last_rc = rc;
    return 1;
}

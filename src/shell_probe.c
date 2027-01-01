/**
 * shell_probe.c — one-shot background probe worker (P1-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_probe.h"

#include <stdlib.h>
#include <string.h>

static void *
probe_thread_main(void *arg)
{
    struct shell_probe *p = arg;
    shell_probe_run_fn run;
    void *job;

    pthread_mutex_lock(&p->lock);
    run = p->run;
    job = p->job;
    pthread_mutex_unlock(&p->lock);

    if (run)
        run(job);

    pthread_mutex_lock(&p->lock);
    p->done = true;
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

void
shell_probe_init(struct shell_probe *p)
{
    if (!p)
        return;
    memset(p, 0, sizeof(*p));
    pthread_mutex_init(&p->lock, NULL);
}

int
shell_probe_start(struct shell_probe *p, shell_probe_run_fn run, void *job)
{
    if (!p || !run || !job)
        return 0;

    pthread_mutex_lock(&p->lock);
    if (p->running) {
        pthread_mutex_unlock(&p->lock);
        return 0;
    }
    p->job = job;
    p->run = run;
    p->done = false;
    p->running = true;
    pthread_mutex_unlock(&p->lock);

    if (pthread_create(&p->thread, NULL, probe_thread_main, p) != 0) {
        pthread_mutex_lock(&p->lock);
        p->running = false;
        p->job = NULL;
        p->run = NULL;
        pthread_mutex_unlock(&p->lock);
        return 0;
    }
    return 1;
}

int
shell_probe_take(struct shell_probe *p, void **out)
{
    void *job;

    if (!p || !out)
        return 0;

    pthread_mutex_lock(&p->lock);
    if (!p->running || !p->done) {
        pthread_mutex_unlock(&p->lock);
        return 0;
    }
    /* The worker sets done just before returning; join it before reusing. */
    pthread_mutex_unlock(&p->lock);
    pthread_join(p->thread, NULL);

    pthread_mutex_lock(&p->lock);
    job = p->job;
    p->job = NULL;
    p->run = NULL;
    p->done = false;
    p->running = false;
    pthread_mutex_unlock(&p->lock);

    *out = job;
    return 1;
}

bool
shell_probe_busy(struct shell_probe *p)
{
    bool busy;

    if (!p)
        return false;
    pthread_mutex_lock(&p->lock);
    busy = p->running;
    pthread_mutex_unlock(&p->lock);
    return busy;
}

void
shell_probe_shutdown(struct shell_probe *p)
{
    bool running;

    if (!p)
        return;

    pthread_mutex_lock(&p->lock);
    running = p->running;
    pthread_mutex_unlock(&p->lock);
    if (running)
        pthread_join(p->thread, NULL);

    pthread_mutex_lock(&p->lock);
    if (p->job)
        free(p->job);
    p->job = NULL;
    p->run = NULL;
    p->done = false;
    p->running = false;
    pthread_mutex_unlock(&p->lock);
    pthread_mutex_destroy(&p->lock);
}

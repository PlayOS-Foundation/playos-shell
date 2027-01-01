/**
 * shell_probe.h — one-shot background probe worker (P1-S1)
 *
 * Offloads bounded I/O probes (directory scans, mount checks, sysfs scans)
 * from the render thread. One job at a time; the worker only writes into the
 * heap job struct; the main loop polls for completion and consumes the result.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_PROBE_H
#define PLAYOS_SHELL_PROBE_H

#include <pthread.h>
#include <stdbool.h>

typedef void (*shell_probe_run_fn)(void *job);

struct shell_probe {
    pthread_mutex_t    lock;
    pthread_t          thread;
    void              *job;      /* malloc'd job payload, owned by the probe */
    shell_probe_run_fn run;
    bool               running;  /* thread created and not yet joined */
    bool               done;     /* run() returned; result sits in job */
};

void shell_probe_init(struct shell_probe *p);
/* Starts a one-shot job. The job must be heap-allocated; the probe owns it
 * until shell_probe_take() hands it back or shell_probe_shutdown() frees it.
 * Returns 1 when started, 0 when a job is already pending/running or the
 * thread could not be created (p is left unchanged, caller keeps ownership). */
int  shell_probe_start(struct shell_probe *p, shell_probe_run_fn run,
                       void *job);
/* Main-thread poll. Returns 1 and writes the finished job to *out when the
 * worker completed (caller owns/frees it); 0 otherwise. */
int  shell_probe_take(struct shell_probe *p, void **out);
bool shell_probe_busy(struct shell_probe *p);
/* Joins a running worker, frees an unconsumed job and destroys the mutex. */
void shell_probe_shutdown(struct shell_probe *p);

#endif /* PLAYOS_SHELL_PROBE_H */

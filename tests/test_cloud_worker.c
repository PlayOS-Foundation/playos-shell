/* SPDX-License-Identifier: MIT */
/* test_cloud_worker.c — S113 async worker fake-provider tests. */
#include "cloud_worker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static int fake_fetch(const char *profile, const char *service,
                      const char *title, const char *path,
                      char **json_out, size_t *len)
{
    (void)profile; (void)service; (void)title;
    if (strstr(path, "fail"))
        return -5;
    const char *body = "{\"ok\":true}";
    *json_out = strdup(body);
    if (len) *len = strlen(body);
    usleep(20000);
    return 0;
}

int main(void)
{
    struct cloud_worker *w = cloud_worker_create(fake_fetch);
    CHECK(w != NULL, "worker create");
    if (!w) return 1;

    struct cloud_request req;
    memset(&req, 0, sizeof(req));
    req.generation = 1;
    strcpy(req.profile, "default");
    strcpy(req.service, "achievements");
    strcpy(req.title, "com.example.cloud-demo");
    strcpy(req.path, "/api/v1/achievements/com.example.cloud-demo");
    CHECK(cloud_worker_submit(w, &req) == 0, "worker submit");

    struct cloud_result res;
    int got = 0;
    for (int i = 0; i < 200 && !got; i++) {
        got = cloud_worker_poll(w, &res);
        if (!got) usleep(5000);
    }
    CHECK(got == 1, "worker result polled");
    CHECK(got && res.generation == 1 && res.rc == 0 &&
          res.json && strstr(res.json, "ok"), "worker result content");
    free(res.json);

    /* Newer request supersedes a pending older one; generation is preserved. */
    req.generation = 2;
    strcpy(req.path, "/api/v1/leaderboards/t/b");
    cloud_worker_submit(w, &req);
    req.generation = 3;
    strcpy(req.path, "/api/v1/leaderboards/t/c");
    cloud_worker_submit(w, &req);
    got = 0;
    for (int i = 0; i < 200 && !got; i++) {
        got = cloud_worker_poll(w, &res);
        if (!got) usleep(5000);
    }
    CHECK(got && (res.generation == 3 || res.generation == 2),
          "latest generation result");
    free(res.json);

    cloud_worker_destroy(w);
    if (failures) {
        fprintf(stderr, "%d cloud worker failure(s)\n", failures);
        return 1;
    }
    printf("cloud_worker: OK\n");
    return 0;
}

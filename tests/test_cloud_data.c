/* SPDX-License-Identifier: MIT */
/* test_cloud_data.c — S113 local loader + last-seen store tests. */
#include "cloud_data.h"
#include "cloud_seen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static void write_file(const char *path, const char *data)
{
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "mkdir -p \"%s\"", path);
    char *slash = strrchr(cmd, '/');
    (void)slash;
    /* caller creates dirs; this helper only writes */
    FILE *f = fopen(path, "wb");
    if (f) { fputs(data, f); fclose(f); }
}

int main(void)
{
    char root[] = "/tmp/pl-cloud-shell-XXXXXX";
    if (!mkdtemp(root)) return 1;
    char cmd[768];
    snprintf(cmd, sizeof(cmd),
             "mkdir -p %s/games/com.example.cloud-demo %s/default/saves/com.example.cloud-demo/.playos/cloud",
             root, root);
    CHECK(system(cmd) == 0, "create fixture tree");
    {
        char games_root[768];
        snprintf(games_root, sizeof(games_root), "%s/games", root);
        setenv("PLAYOS_CLOUD_GAMES_DIR", games_root, 1);
    }
    setenv("PLAYOS_CLOUD_SAVES_ROOT", root, 1);
    char path[768];
    snprintf(path, sizeof(path), "%s/games/com.example.cloud-demo/manifest.json", root);
    write_file(path,
        "{\"id\":\"com.example.cloud-demo\",\"leaderboards\":[{\"id\":\"high\",\"name\":\"High\",\"score_type\":\"integer\",\"order\":\"higher\",\"unit\":\"pts\"}],"
        "\"achievements\":[{\"id\":\"first-run\",\"name\":\"First run\",\"description\":\"d\",\"points\":10},"
        "{\"id\":\"score-100\",\"name\":\"Century\",\"description\":\"d\",\"points\":25,\"target\":100}]}");
    snprintf(path, sizeof(path),
             "%s/default/saves/com.example.cloud-demo/.playos/cloud/achievements.json", root);
    write_file(path, "{\"v\":1,\"unlocks\":[\"first-run\"],\"progress\":{\"score-100\":40}}");
    snprintf(path, sizeof(path),
             "%s/default/saves/com.example.cloud-demo/.playos/cloud/leaderboards.json", root);
    write_file(path, "{\"v\":1,\"boards\":{\"high\":{\"local_best\":321,\"pending\":true}}}");

    struct cloud_game_data data;
    CHECK(cloud_data_load_game("default", "com.example.cloud-demo", &data) == 0,
          "load game data");
    CHECK(data.manifest.nboards == 1 && data.manifest.nach == 2, "manifest loaded");
    CHECK(data.trophies.count == 2 && data.trophies.unlocked_count == 1 &&
          data.trophies.points_earned == 10, "trophy merge from local");
    CHECK(data.nboards == 1 && data.boards[0].best == 321.0, "local board loaded");
    CHECK(data.summary.total == 2 && data.summary.unlocked == 1 &&
          data.summary.has_best && data.summary.best == 321.0, "summary loaded");

    struct cloud_game_summary sums[8];
    const char ids[2][128] = { "com.example.cloud-demo", "missing.game" };
    int n = cloud_data_load_summaries("default", ids, 2, sums, 8);
    CHECK(n == 1 && sums[0].total == 2, "summaries list");

    struct cloud_seen_state seen;
    snprintf(path, sizeof(path), "%s/seen.json", root);
    setenv("PLAYOS_CLOUD_SEEN_PATH", path, 1);
    CHECK(cloud_seen_load("default", &seen) == -1 && seen.count == 0,
          "missing seen store empty");
    cloud_seen_add(&seen, "com.example.cloud-demo:first-run");
    cloud_seen_add(&seen, "com.example.cloud-demo:first-run");
    CHECK(seen.count == 1 && cloud_seen_contains(&seen, "com.example.cloud-demo:first-run"),
          "seen add dedupe");
    CHECK(cloud_seen_save("default", &seen) == 0, "seen save");
    struct cloud_seen_state loaded;
    CHECK(cloud_seen_load("default", &loaded) == 0 &&
          loaded.count == 1 &&
          cloud_seen_contains(&loaded, "com.example.cloud-demo:first-run"),
          "seen reload");
    CHECK(cloud_seen_load("other", &loaded) == 0 && loaded.count == 0,
          "seen profile isolation");

    snprintf(cmd, sizeof(cmd), "rm -rf %s", root);
    if (system(cmd) != 0) { /* best-effort cleanup */ }
    if (failures) {
        fprintf(stderr, "%d cloud data failure(s)\n", failures);
        return 1;
    }
    printf("cloud_data: OK\n");
    return 0;
}

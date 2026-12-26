/**
 * cloud_data.c — read-only local cloud data + manifest loader (Sprint 113)
 *
 * SPDX-License-Identifier: MIT
 */

#include "cloud_data.h"

#include "playos/playos_storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *cloud_data_read_file(const char *path, size_t max_bytes)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 0 || (size_t)sz > max_bytes) { fclose(f); return NULL; }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

int cloud_data_game_dir(const char *game_id, char *out, size_t out_sz)
{
    if (!game_id || !game_id[0] || !out || out_sz == 0) return -1;
    const char *root = getenv("PLAYOS_CLOUD_GAMES_DIR");
    if (!root || !root[0]) root = playos_storage_get_games_path();
    if (!root || !root[0]) return -1;
    int n = snprintf(out, out_sz, "%s/%s", root, game_id);
    return (n > 0 && (size_t)n < out_sz) ? 0 : -1;
}

int cloud_data_cloud_dir(const char *profile_id, const char *game_id,
                         char *out, size_t out_sz)
{
    if (!game_id || !game_id[0] || !out || out_sz == 0) return -1;
    const char *pid = (profile_id && profile_id[0]) ? profile_id : "default";
    const char *override = getenv("PLAYOS_CLOUD_SAVES_ROOT");
    int n;
    if (override && override[0]) {
        n = snprintf(out, out_sz, "%s/%s/saves/%s/.playos/cloud",
                     override, pid, game_id);
    } else {
        char pdir[384];
        if (playos_storage_get_profile_dir(pid, pdir, sizeof(pdir)) != 0)
            return -1;
        n = snprintf(out, out_sz, "%s/saves/%s/.playos/cloud", pdir, game_id);
    }
    return (n > 0 && (size_t)n < out_sz) ? 0 : -1;
}

int cloud_data_load_game(const char *profile_id, const char *game_id,
                         struct cloud_game_data *out)
{
    if (!game_id || !game_id[0] || !out) return -1;
    memset(out, 0, sizeof(*out));

    char gdir[512];
    if (cloud_data_game_dir(game_id, gdir, sizeof(gdir)) != 0) return -1;
    char path[640];
    snprintf(path, sizeof(path), "%s/manifest.json", gdir);
    char *manifest = cloud_data_read_file(path, 262144);
    if (manifest) {
        cloud_parse_manifest(manifest, &out->manifest);
        free(manifest);
    }

    char cdir[512];
    if (cloud_data_cloud_dir(profile_id, game_id, cdir, sizeof(cdir)) == 0) {
        snprintf(path, sizeof(path), "%s/achievements.json", cdir);
        char *ach = cloud_data_read_file(path, 262144);
        if (ach) {
            cloud_parse_local_achievements(ach, &out->ach);
            free(ach);
        }
        snprintf(path, sizeof(path), "%s/leaderboards.json", cdir);
        char *lb = cloud_data_read_file(path, 262144);
        if (lb) {
            out->nboards = cloud_parse_local_boards(lb, out->boards,
                                                    CLOUD_MAX_BOARDS);
            free(lb);
        }
    }

    cloud_build_trophies(&out->manifest, &out->ach, &out->trophies);
    cloud_summary(&out->manifest, &out->ach, out->boards, out->nboards,
                  &out->summary);
    return 0;
}

int cloud_data_load_summaries(const char *profile_id,
                              const char (*game_ids)[128], int game_count,
                              struct cloud_game_summary *out, int max)
{
    int n = 0;
    if (!game_ids || !out || max <= 0) return 0;
    for (int i = 0; i < game_count && n < max; i++) {
        struct cloud_game_data data;
        if (cloud_data_load_game(profile_id, game_ids[i], &data) != 0)
            continue;
        if (data.summary.total == 0 && data.summary.boards == 0)
            continue;
        out[n++] = data.summary;
    }
    return n;
}

/**
 * cloud_data.h — read-only local cloud data + manifest loader (Sprint 113)
 *
 * Shell reads game manifests and the game's saves/.playos/cloud JSON files
 * read-only. No network, no writes to game files.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_CLOUD_DATA_H
#define PLAYOS_CLOUD_DATA_H

#include "cloud_models.h"

/* Completed local view for one game. */
struct cloud_game_data {
    struct cloud_manifest      manifest;
    struct cloud_local_ach     ach;
    struct cloud_local_board   boards[CLOUD_MAX_BOARDS];
    int                        nboards;
    struct cloud_trophy_model  trophies;
    struct cloud_game_summary  summary;
};

int cloud_data_load_game(const char *profile_id, const char *game_id,
                         struct cloud_game_data *out);

/* Load every installed game's summary (global Trophies overview). */
int cloud_data_load_summaries(const char *profile_id,
                              const char (*game_ids)[128], int game_count,
                              struct cloud_game_summary *out, int max);

/* Read a small text file (malloc'd, caller frees). NULL if missing/too big. */
char *cloud_data_read_file(const char *path, size_t max_bytes);

/* Build the saves/.playos/cloud directory for profile/game. */
int cloud_data_cloud_dir(const char *profile_id, const char *game_id,
                         char *out, size_t out_sz);

/* Build the installed game directory (games root override + id). */
int cloud_data_game_dir(const char *game_id, char *out, size_t out_sz);

#endif /* PLAYOS_CLOUD_DATA_H */

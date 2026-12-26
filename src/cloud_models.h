/**
 * cloud_models.h — pure PlayOSUniverse cloud UI models (Sprint 113)
 *
 * Tolerant parsing and formatting helpers for manifests, local saves files and
 * trusted-shell cloud responses. No raylib, no threads, no file I/O.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_CLOUD_MODELS_H
#define PLAYOS_CLOUD_MODELS_H

#include <stddef.h>

#define CLOUD_MAX_BOARDS       32
#define CLOUD_MAX_ACHIEVEMENTS 128
#define CLOUD_MAX_ROWS         32

struct cloud_board_def {
    char   id[65];
    char   name[81];
    char   description[241];
    char   score_type[16];
    char   order[8];
    char   unit[17];
    int    lower;
    int    has_min;
    int    has_max;
    double min_value;
    double max_value;
};

struct cloud_ach_def {
    char   id[65];
    char   name[81];
    char   description[241];
    int    hidden;
    int    points;
    double target;
};

struct cloud_manifest {
    int                    nboards;
    struct cloud_board_def boards[CLOUD_MAX_BOARDS];
    int                    nach;
    struct cloud_ach_def   achievements[CLOUD_MAX_ACHIEVEMENTS];
};

struct cloud_ach_item {
    struct cloud_ach_def def;
    int    unlocked;
    double progress;
};

struct cloud_local_board {
    char   id[65];
    int    has_best;
    double best;
    int    pending;
};

struct cloud_local_ach {
    char   unlocks[CLOUD_MAX_ACHIEVEMENTS][65];
    int    nunlocks;
    char   progress_ids[CLOUD_MAX_ACHIEVEMENTS][65];
    double progress_vals[CLOUD_MAX_ACHIEVEMENTS];
    int    nprogress;
};

struct cloud_trophy_model {
    int                    count;
    struct cloud_ach_item  items[CLOUD_MAX_ACHIEVEMENTS];
    int                    unlocked_count;
    int                    points_total;
    int                    points_earned;
};

struct cloud_leader_row {
    int    rank;
    char   player[96];
    double score;
    int    is_me;
};

struct cloud_leader_view {
    char   board_id[65];
    int    nrows;
    struct cloud_leader_row rows[CLOUD_MAX_ROWS];
    int    total;
    int    has_me;
    int    me_rank;
    double me_score;
};

struct cloud_game_summary {
    int total;
    int unlocked;
    int points;
    int boards;
    int has_best;
    double best;
};

/* Parsing */
int cloud_parse_manifest(const char *json, struct cloud_manifest *out);
int cloud_parse_local_boards(const char *json, struct cloud_local_board *out,
                             int max);
int cloud_parse_local_achievements(const char *json, struct cloud_local_ach *out);
int cloud_parse_achievement_list(const char *json, struct cloud_trophy_model *model);
int cloud_parse_leaderboard_response(const char *json, struct cloud_leader_view *view);

/* Model building / merging */
void cloud_build_trophies(const struct cloud_manifest *man,
                          const struct cloud_local_ach *local,
                          struct cloud_trophy_model *out);
int  cloud_find_board(const struct cloud_manifest *man, const char *id);
const struct cloud_ach_item *cloud_find_trophy(const struct cloud_trophy_model *m,
                                               const char *id);
int  cloud_new_unlocks(const struct cloud_trophy_model *m,
                       const char seen[][96], int seen_count,
                       char out[][96], int max);
void cloud_summary(const struct cloud_manifest *man,
                   const struct cloud_local_ach *ach,
                   const struct cloud_local_board *boards, int nboards,
                   struct cloud_game_summary *out);

/* Formatting / presentation */
double cloud_progress_fraction(const struct cloud_ach_item *item);
void   cloud_mask_text(const struct cloud_ach_item *item,
                       char *name, size_t name_sz,
                       char *desc, size_t desc_sz);
void   cloud_format_score(double score, const struct cloud_board_def *def,
                          char *out, size_t out_sz);
void   cloud_player_label(const char *display_name, const char *account_id,
                          char *out, size_t out_sz);
void   cloud_status_label(int linked, int offline, int refreshing, int error,
                          char *out, size_t out_sz);

#endif /* PLAYOS_CLOUD_MODELS_H */

/**
 * library_view.h — pure Games-column view model (Sprint 35)
 *
 * Builds the grouped row list (Favorites, Recently Played, All Games) from
 * plain arrays so it can be unit-tested without Raylib or the shell state.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_LIBRARY_VIEW_H
#define PLAYOS_LIBRARY_VIEW_H

#include <stdbool.h>

#define LIBRARY_MAX_GAMES     64
#define LIBRARY_MAX_FAVORITES 64
#define LIBRARY_MAX_FILTER    32

enum library_group {
    LIB_GROUP_FAVORITES = 0,
    LIB_GROUP_RECENT,
    LIB_GROUP_ALL,
    LIB_GROUP_COUNT
};

/* game == -1 marks a group header row. */
struct library_row {
    int game;
    int group;
};

struct library_view {
    struct library_row rows[LIBRARY_MAX_GAMES + LIB_GROUP_COUNT];
    int  count;
    char filter[LIBRARY_MAX_FILTER + 1];
};

struct library_view_input {
    int         count;
    const char *const *ids;
    const char *const *names;
    const long *last_epochs;    /* [count]; 0 = never played */
    int         favorite_count;
    const char *const *favorite_ids;
};

const char *library_group_label(int group);

int  library_id_in_favorites(const char *id,
                             const char *const *favorites, int count);
int  library_id_valid(const char *id);

/* Rebuilds v from in + the filter stored in v->filter. */
void library_view_build(struct library_view *v,
                        const struct library_view_input *in);

int  library_view_row_for_game(const struct library_view *v, int game);
int  library_view_first_game_row(const struct library_view *v);
int  library_view_step_game_row(const struct library_view *v, int row,
                                int direction);

#endif /* PLAYOS_LIBRARY_VIEW_H */

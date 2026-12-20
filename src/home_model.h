/**
 * home_model.h — pure OpenXMB Home recent row/tile model (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_HOME_MODEL_H
#define PLAYOS_HOME_MODEL_H

/* Maximum number of recent games on the Home row (Store + games + Library). */
#define HOME_RECENT_LIMIT 10

struct home_recent_input {
    const int *order;
    int order_count;
    const long *last_epochs;
    int filter_active;
};

int home_model_recent(const struct home_recent_input *in, int *out, int max);
int home_model_tile_count(int game_count);
int home_model_tile_kind(int game_count, int tile);
int home_model_tile_game(const int *list, int game_count, int tile);

#endif /* PLAYOS_HOME_MODEL_H */

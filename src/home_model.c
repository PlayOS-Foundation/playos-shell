/**
 * home_model.c — pure OpenXMB Home recent row/tile model (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#include "home_model.h"

#include <string.h>

int
home_model_recent(const struct home_recent_input *in, int *out, int max)
{
    int used[64];
    int n;
    int mode;

    if (!in || !out || max <= 0 || !in->order || in->order_count <= 0)
        return 0;
    n = in->order_count;
    if (n > 64)
        n = 64;
    if (n > max)
        n = max;
    if (n <= 0)
        return 0;

    memset(used, 0, sizeof(used));
    mode = in->filter_active;

    if (mode) {
        int out_n = in->order_count < max ? in->order_count : max;
        if (out_n > HOME_RECENT_LIMIT)
            out_n = HOME_RECENT_LIMIT;
        for (int i = 0; i < out_n; i++)
            out[i] = in->order[i];
        return out_n;
    }

    {
        int out_n = 0;
        int limit = max < HOME_RECENT_LIMIT ? max : HOME_RECENT_LIMIT;
        int count = in->order_count < 64 ? in->order_count : 64;

        if (limit > count)
            limit = count;

        for (int k = 0; k < limit; k++) {
            int best = -1;
            long best_ep = 0;
            for (int i = 0; i < count; i++) {
                long ep;
                int gi;
                if (used[i])
                    continue;
                gi = in->order[i];
                ep = (in->last_epochs && gi >= 0) ? in->last_epochs[gi] : 0;
                if (ep > best_ep) {
                    best_ep = ep;
                    best = i;
                }
            }
            if (best < 0)
                break;
            used[best] = 1;
            out[out_n++] = in->order[best];
        }
        for (int i = 0; i < count && out_n < limit; i++) {
            if (!used[i])
                out[out_n++] = in->order[i];
        }
        return out_n;
    }
}

int
home_model_tile_count(int game_count)
{
    if (game_count < 0)
        game_count = 0;
    return game_count + 2;
}

int
home_model_tile_kind(int game_count, int tile)
{
    if (game_count < 0)
        game_count = 0;
    if (tile <= 0)
        return 0;
    if (tile >= game_count + 1)
        return 2;
    return 1;
}

int
home_model_tile_game(const int *list, int game_count, int tile)
{
    if (game_count < 0)
        game_count = 0;
    if (!list || tile < 1 || tile > game_count)
        return -1;
    return list[tile - 1];
}

/**
 * library_model.h — pure Game Library provider/filter/selection model (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_LIBRARY_MODEL_H
#define PLAYOS_LIBRARY_MODEL_H

#define LIBRARY_MAX_ENTRIES 64

struct library_entry {
    const char *id;
    const char *title;
    const char *source;
    const char *size;
    int installed;
    int demo;
    const char *cover;
};

enum library_filter {
    LIBRARY_FILTER_ALL = 0,
    LIBRARY_FILTER_INSTALLED,
    LIBRARY_FILTER_DEMOS,
    LIBRARY_FILTER_COUNT
};

enum library_move {
    LIBRARY_MOVE_LEFT = 0,
    LIBRARY_MOVE_RIGHT,
    LIBRARY_MOVE_UP,
    LIBRARY_MOVE_DOWN
};

struct library_provider {
    void *ctx;
    int (*count)(void *ctx);
    const struct library_entry *(*get)(void *ctx, int index);
};

int library_model_count(const struct library_provider *p, int filter);
int library_model_visible(const struct library_provider *p, int filter,
                          int *out_indices, int out_max);
int library_model_next_filter(int filter, int dir);
int library_model_move(int cursor, enum library_move dir,
                       int visible_count, int columns);

#endif /* PLAYOS_LIBRARY_MODEL_H */

/**
 * library_model.c — pure Game Library provider/filter/selection model (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#include "library_model.h"

static int
library_entry_matches(const struct library_entry *e, int filter)
{
    if (!e)
        return 0;
    if (filter == LIBRARY_FILTER_INSTALLED)
        return e->installed != 0;
    if (filter == LIBRARY_FILTER_DEMOS)
        return e->demo != 0;
    return 1;
}

static int
provider_total(const struct library_provider *p)
{
    int n;
    if (!p || !p->count || !p->get)
        return 0;
    n = p->count(p->ctx);
    if (n < 0)
        n = 0;
    if (n > LIBRARY_MAX_ENTRIES)
        n = LIBRARY_MAX_ENTRIES;
    return n;
}

int
library_model_count(const struct library_provider *p, int filter)
{
    int n = provider_total(p);
    int total = 0;
    for (int i = 0; i < n; i++) {
        if (library_entry_matches(p->get(p->ctx, i), filter))
            total++;
    }
    return total;
}

int
library_model_visible(const struct library_provider *p, int filter,
                      int *out_indices, int out_max)
{
    int n = provider_total(p);
    int total = 0;
    for (int i = 0; i < n; i++) {
        if (!library_entry_matches(p->get(p->ctx, i), filter))
            continue;
        if (out_indices && total < out_max)
            out_indices[total] = i;
        total++;
    }
    return total;
}

int
library_model_next_filter(int filter, int dir)
{
    if (filter < 0 || filter >= LIBRARY_FILTER_COUNT)
        filter = 0;
    if (dir < 0)
        return (filter + LIBRARY_FILTER_COUNT - 1) % LIBRARY_FILTER_COUNT;
    return (filter + 1) % LIBRARY_FILTER_COUNT;
}

int
library_model_move(int cursor, enum library_move dir, int visible_count,
                   int columns)
{
    if (visible_count <= 0)
        return 0;
    if (columns <= 0)
        columns = 1;
    if (cursor < 0)
        cursor = 0;
    if (cursor >= visible_count)
        cursor = visible_count - 1;

    switch (dir) {
    case LIBRARY_MOVE_LEFT:
        if (cursor % columns > 0)
            cursor--;
        break;
    case LIBRARY_MOVE_RIGHT:
        if (cursor + 1 < visible_count)
            cursor++;
        break;
    case LIBRARY_MOVE_UP:
        if (cursor >= columns)
            cursor -= columns;
        break;
    case LIBRARY_MOVE_DOWN:
        if (cursor + columns < visible_count)
            cursor += columns;
        break;
    default:
        break;
    }
    return cursor;
}

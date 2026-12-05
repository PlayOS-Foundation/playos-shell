/**
 * library_view.c — pure Games-column view model (Sprint 35)
 *
 * SPDX-License-Identifier: MIT
 */

#include "library_view.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

const char *
library_group_label(int group)
{
    switch (group) {
    case LIB_GROUP_FAVORITES: return "Favorites";
    case LIB_GROUP_RECENT:    return "Recently Played";
    case LIB_GROUP_ALL:       return "All Games";
    default:                  return "";
    }
}

int
library_id_valid(const char *id)
{
    if (!id || !id[0] || strlen(id) >= 128)
        return 0;
    for (const char *p = id; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '.' || *p == '_' ||
              *p == '-'))
            return 0;
    }
    return 1;
}

int
library_id_in_favorites(const char *id, const char *const *favorites,
                        int count)
{
    if (!id)
        return 0;
    for (int i = 0; i < count; i++) {
        if (favorites[i] && strcmp(favorites[i], id) == 0)
            return 1;
    }
    return 0;
}

static int
name_cmp(const struct library_view_input *in, int a, int b)
{
    int r = strcasecmp(in->names[a] ? in->names[a] : "",
                       in->names[b] ? in->names[b] : "");
    if (r != 0)
        return r;
    return strcmp(in->ids[a] ? in->ids[a] : "", in->ids[b] ? in->ids[b] : "");
}

static int
filter_match(const char *name, const char *filter)
{
    size_t nlen, flen;

    if (!filter || !filter[0])
        return 1;
    if (!name)
        return 0;

    nlen = strlen(name);
    flen = strlen(filter);
    if (flen > nlen)
        return 0;

    for (size_t i = 0; i + flen <= nlen; i++) {
        size_t j = 0;
        while (j < flen) {
            char a = name[i + j];
            char b = filter[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b)
                break;
            j++;
        }
        if (j == flen)
            return 1;
    }
    return 0;
}

/* Insertion sort of game indices by name; `by_last` prefers newest first. */
static void
sort_indices(const struct library_view_input *in, int *idx, int n, int by_last)
{
    for (int i = 1; i < n; i++) {
        int v = idx[i];
        int j = i - 1;
        while (j >= 0) {
            int swap;
            if (by_last) {
                long a = in->last_epochs[idx[j]];
                long b = in->last_epochs[v];
                swap = (a < b) || (a == b && name_cmp(in, v, idx[j]) < 0);
            } else {
                swap = name_cmp(in, v, idx[j]) < 0;
            }
            if (!swap)
                break;
            idx[j + 1] = idx[j];
            j--;
        }
        idx[j + 1] = v;
    }
}

static void
append_header(struct library_view *v, int group)
{
    v->rows[v->count].game = -1;
    v->rows[v->count].group = group;
    v->count++;
}

static void
append_game(struct library_view *v, int game, int group)
{
    v->rows[v->count].game = game;
    v->rows[v->count].group = group;
    v->count++;
}

void
library_view_build(struct library_view *v, const struct library_view_input *in)
{
    int fav[LIBRARY_MAX_GAMES];
    int recent[LIBRARY_MAX_GAMES];
    int all[LIBRARY_MAX_GAMES];
    int nfav = 0, nrecent = 0, nall = 0;

    if (!v || !in)
        return;

    v->count = 0;
    if (in->count <= 0)
        return;

    for (int g = 0; g < in->count && g < LIBRARY_MAX_GAMES; g++) {
        if (!filter_match(in->names[g], v->filter))
            continue;

        all[nall++] = g;
        if (library_id_in_favorites(in->ids[g], in->favorite_ids,
                                    in->favorite_count)) {
            fav[nfav++] = g;
        } else if (in->last_epochs && in->last_epochs[g] > 0) {
            recent[nrecent++] = g;
        }
    }

    sort_indices(in, fav, nfav, 0);
    sort_indices(in, recent, nrecent, 1);
    sort_indices(in, all, nall, 0);

    if (nfav > 0) {
        append_header(v, LIB_GROUP_FAVORITES);
        for (int i = 0; i < nfav; i++)
            append_game(v, fav[i], LIB_GROUP_FAVORITES);
    }

    if (nrecent > 0) {
        append_header(v, LIB_GROUP_RECENT);
        for (int i = 0; i < nrecent && i < 5; i++)
            append_game(v, recent[i], LIB_GROUP_RECENT);
    }

    if (nall > 0) {
        append_header(v, LIB_GROUP_ALL);
        for (int i = 0; i < nall; i++)
            append_game(v, all[i], LIB_GROUP_ALL);
    }
}

int
library_view_row_for_game(const struct library_view *v, int game)
{
    if (!v)
        return -1;
    for (int i = 0; i < v->count; i++) {
        if (v->rows[i].game == game)
            return i;
    }
    return -1;
}

int
library_view_first_game_row(const struct library_view *v)
{
    if (!v)
        return -1;
    for (int i = 0; i < v->count; i++) {
        if (v->rows[i].game >= 0)
            return i;
    }
    return -1;
}

int
library_view_step_game_row(const struct library_view *v, int row, int direction)
{
    if (!v || direction == 0)
        return row;

    for (int i = row + direction; i >= 0 && i < v->count; i += direction) {
        if (v->rows[i].game >= 0)
            return i;
    }
    return row;
}

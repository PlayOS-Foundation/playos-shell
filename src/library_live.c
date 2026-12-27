/**
 * library_live.c — real installed-game Library provider (Sprint 119)
 *
 * Builds `library_entry` views over the real `/data/games` scan held in
 * `struct playos_shell` (screen_library_load). No fictional entries.
 *
 * SPDX-License-Identifier: MIT
 */
#include "library_live.h"
#include "shell.h"

#include <stdio.h>
#include <string.h>

static void
live_format_size(long bytes, char *out, size_t out_sz)
{
    if (bytes < 0) {
        snprintf(out, out_sz, "Local");
    } else if (bytes >= 1024LL * 1024LL * 1024LL) {
        snprintf(out, out_sz, "%.1f GB",
                 (double)bytes / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024LL * 1024LL) {
        snprintf(out, out_sz, "%.1f MB",
                 (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024LL) {
        snprintf(out, out_sz, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, out_sz, "%ld B", bytes);
    }
}

void
library_live_rebuild(struct playos_shell *s)
{
    struct shell_library_view_state *st;

    if (!s)
        return;
    st = &s->library_view;
    memset(st->live_entries, 0, sizeof(st->live_entries));
    memset(st->live_sizes, 0, sizeof(st->live_sizes));
    for (int i = 0; i < s->game_count && i < LIBRARY_MAX_ENTRIES; i++) {
        struct library_entry *e = &st->live_entries[i];
        long size = screen_library_game_size(s->game_ids[i]);
        live_format_size(size, st->live_sizes[i], sizeof(st->live_sizes[i]));
        e->id = s->game_ids[i];
        e->title = s->game_names[i][0] ? s->game_names[i] : s->game_ids[i];
        e->source = "Local";
        e->size = st->live_sizes[i];
        e->installed = 1;
        e->demo = 0;
        e->cover = NULL;
    }
}

static int
live_count(void *ctx)
{
    const struct playos_shell *s = ctx;
    return s ? s->game_count : 0;
}

static const struct library_entry *
live_get(void *ctx, int index)
{
    struct playos_shell *s = ctx;
    if (!s || index < 0 || index >= s->game_count ||
        index >= LIBRARY_MAX_ENTRIES)
        return NULL;
    return &s->library_view.live_entries[index];
}

void
library_live_provider_init(struct library_provider *p, struct playos_shell *s)
{
    if (!p)
        return;
    p->ctx = s;
    p->count = live_count;
    p->get = live_get;
}

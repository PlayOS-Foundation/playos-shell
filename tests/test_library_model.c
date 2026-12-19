/**
 * test_library_model.c — Sprint 69 host tests for the pure Game Library model
 *
 * SPDX-License-Identifier: MIT
 */

#include "library_model.h"
#include "library_placeholder.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static const struct library_entry k_test_entries[] = {
    { "a", "Alpha",   "Steam", "1 GB", 1, 0, "a" },
    { "b", "Bravo",   "Steam", "2 GB", 0, 1, "b" },
    { "c", "Charlie", "Steam", "3 GB", 1, 1, "c" },
    { "d", "Delta",   "Steam", "4 GB", 0, 0, "d" },
    { "e", "Echo",    "Steam", "5 GB", 1, 0, "e" },
};

static int
test_count(void *ctx)
{
    (void)ctx;
    return (int)(sizeof(k_test_entries) / sizeof(k_test_entries[0]));
}

static const struct library_entry *
test_get(void *ctx, int index)
{
    (void)ctx;
    if (index < 0 || index >= (int)(sizeof(k_test_entries) / sizeof(k_test_entries[0])))
        return NULL;
    return &k_test_entries[index];
}

int
main(void)
{
    struct library_provider p = { NULL, test_count, test_get };
    const struct library_provider *ph;
    int vis[8];
    int n;

    CHECK(library_model_count(&p, LIBRARY_FILTER_ALL) == 5, "test all 5");
    CHECK(library_model_count(&p, LIBRARY_FILTER_INSTALLED) == 3, "test installed 3");
    CHECK(library_model_count(&p, LIBRARY_FILTER_DEMOS) == 2, "test demos 2");
    CHECK(library_model_count(NULL, LIBRARY_FILTER_ALL) == 0, "null provider 0");

    n = library_model_visible(&p, LIBRARY_FILTER_ALL, NULL, 0);
    CHECK(n == 5, "visible total with NULL out");
    n = library_model_visible(&p, LIBRARY_FILTER_ALL, vis, 8);
    CHECK(n == 5 && vis[0] == 0 && vis[4] == 4, "visible all order");
    n = library_model_visible(&p, LIBRARY_FILTER_INSTALLED, vis, 8);
    CHECK(n == 3 && vis[0] == 0 && vis[1] == 2 && vis[2] == 4,
          "visible installed indices");
    n = library_model_visible(&p, LIBRARY_FILTER_DEMOS, vis, 1);
    CHECK(n == 2 && vis[0] == 1, "visible demos truncates output but returns total");

    CHECK(library_model_next_filter(LIBRARY_FILTER_ALL, 1) == LIBRARY_FILTER_INSTALLED,
          "next filter +1");
    CHECK(library_model_next_filter(LIBRARY_FILTER_DEMOS, 1) == LIBRARY_FILTER_ALL,
          "next filter +1 wraps");
    CHECK(library_model_next_filter(LIBRARY_FILTER_ALL, -1) == LIBRARY_FILTER_DEMOS,
          "next filter -1 wraps");
    CHECK(library_model_next_filter(LIBRARY_FILTER_INSTALLED, -1) == LIBRARY_FILTER_ALL,
          "next filter -1");

    /* 4-column grid movement matches the current UI clamping. */
    CHECK(library_model_move(0, LIBRARY_MOVE_LEFT, 12, 4) == 0,
          "left clamps at row start");
    CHECK(library_model_move(1, LIBRARY_MOVE_LEFT, 12, 4) == 0,
          "left moves within row");
    CHECK(library_model_move(3, LIBRARY_MOVE_RIGHT, 12, 4) == 4,
          "right wraps to next row");
    CHECK(library_model_move(11, LIBRARY_MOVE_RIGHT, 12, 4) == 11,
          "right clamps at end");
    CHECK(library_model_move(5, LIBRARY_MOVE_UP, 12, 4) == 1,
          "up moves one row");
    CHECK(library_model_move(2, LIBRARY_MOVE_UP, 12, 4) == 2,
          "up clamps on first row");
    CHECK(library_model_move(5, LIBRARY_MOVE_DOWN, 12, 4) == 9,
          "down moves one row");
    CHECK(library_model_move(9, LIBRARY_MOVE_DOWN, 12, 4) == 9,
          "down clamps on last row");
    CHECK(library_model_move(1, LIBRARY_MOVE_DOWN, 7, 4) == 5,
          "down on 7 entries");
    CHECK(library_model_move(5, LIBRARY_MOVE_DOWN, 7, 4) == 5,
          "down clamps on partial row");
    CHECK(library_model_move(-5, LIBRARY_MOVE_RIGHT, 7, 4) == 1,
          "invalid cursor clamps low then right");
    CHECK(library_model_move(99, LIBRARY_MOVE_LEFT, 7, 4) == 5,
          "invalid cursor clamps high then left");
    CHECK(library_model_move(0, LIBRARY_MOVE_RIGHT, 0, 4) == 0,
          "empty visible count");

    /* Placeholder provider keeps the Stitch counts and unique ids. */
    ph = library_placeholder_provider();
    CHECK(ph != NULL && ph->count && ph->get, "placeholder provider accessor");
    if (ph) {
        CHECK(library_model_count(ph, LIBRARY_FILTER_ALL) == 12, "placeholder all 12");
        CHECK(library_model_count(ph, LIBRARY_FILTER_INSTALLED) == 7,
              "placeholder installed 7");
        CHECK(library_model_count(ph, LIBRARY_FILTER_DEMOS) == 10,
              "placeholder demos 10");
        CHECK(ph->get(ph->ctx, -1) == NULL, "placeholder get negative");
        CHECK(ph->get(ph->ctx, 12) == NULL, "placeholder get out of range");
        for (int i = 0; i < 12; i++) {
            const struct library_entry *e = ph->get(ph->ctx, i);
            CHECK(e && e->id && e->title && e->source && e->size && e->cover,
                  "placeholder entry fields");
            if (!e)
                continue;
            CHECK(strcmp(e->id, e->cover) == 0, "placeholder id equals cover slug");
            for (int j = i + 1; j < 12; j++) {
                const struct library_entry *f = ph->get(ph->ctx, j);
                CHECK(!f || strcmp(e->id, f->id) != 0,
                      "placeholder ids unique");
            }
        }
    }

    if (failures == 0)
        printf("test_library_model: all checks passed\n");
    return failures ? 1 : 0;
}

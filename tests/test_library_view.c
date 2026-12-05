/**
 * test_library_view.c — host tests for the pure Games view (Sprint 35)
 *
 * SPDX-License-Identifier: MIT
 */

#include "library_view.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static const char *ids[]   = { "hades", "celeste", "audio", "fog" };
static const char *names[] = { "Hades", "Celeste", "Audio", "Fog" };
static long last[]         = { 100, 200, 0, 50 };
static const char *favs[]  = { "hades" };

static void
build(struct library_view *v, const char *filter)
{
    struct library_view_input in;

    memset(v, 0, sizeof(*v));
    if (filter)
        snprintf(v->filter, sizeof(v->filter), "%s", filter);

    memset(&in, 0, sizeof(in));
    in.count = 4;
    in.ids = ids;
    in.names = names;
    in.last_epochs = last;
    in.favorite_count = 1;
    in.favorite_ids = favs;

    library_view_build(v, &in);
}

int
main(void)
{
    struct library_view v;

    /* Groups, headers and order. */
    build(&v, NULL);
    CHECK(v.count == 10, "headers + favorite + two recent + four all rows");
    CHECK(v.rows[0].game == -1 && v.rows[0].group == LIB_GROUP_FAVORITES,
          "favorites header first");
    CHECK(v.rows[1].game == 0, "favorite game follows header");
    CHECK(v.rows[2].game == -1 && v.rows[2].group == LIB_GROUP_RECENT,
          "recent header");
    CHECK(v.rows[3].game == 1, "newest recent first (celeste)");
    CHECK(v.rows[4].game == 3, "older recent second (fog)");
    CHECK(v.rows[5].game == -1 && v.rows[5].group == LIB_GROUP_ALL,
          "all header");
    CHECK(v.rows[6].game == 2 && v.rows[7].game == 1 &&
          v.rows[8].game == 3 && v.rows[9].game == 0,
          "all games case-insensitive alphabetical");

    /* Filter: only Audio matches. */
    build(&v, "aud");
    CHECK(v.count == 2, "filter keeps all-header + one game");
    CHECK(v.rows[0].group == LIB_GROUP_ALL && v.rows[1].game == 2,
          "filtered row maps to audio");
    build(&v, "zzz");
    CHECK(v.count == 0, "no match yields zero rows");

    /* Focus helpers. */
    build(&v, NULL);
    CHECK(library_view_row_for_game(&v, 1) == 3, "row lookup");
    CHECK(library_view_first_game_row(&v) == 1, "first game row");
    CHECK(library_view_step_game_row(&v, 1, 1) == 3, "step skips recent header");
    CHECK(library_view_step_game_row(&v, 1, -1) == 1, "step clamps at top");

    /* Validation helpers. */
    CHECK(library_id_valid("com.playos.sample-audio"), "dot/dash ids valid");
    CHECK(!library_id_valid("../etc"), "path traversal rejected");
    CHECK(library_id_in_favorites("hades", favs, 1), "favorite lookup");

    if (failures == 0)
        printf("test_library_view: all checks passed\n");
    return failures ? 1 : 0;
}

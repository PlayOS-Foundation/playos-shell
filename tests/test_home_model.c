/**
 * test_home_model.c — Sprint 69 host tests for the pure Home recent/tile model
 *
 * SPDX-License-Identifier: MIT
 */

#include "home_model.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    int order[16];
    long epochs[16];
    int out[16];
    struct home_recent_input in;

    memset(epochs, 0, sizeof(epochs));
    for (int i = 0; i < 16; i++)
        order[i] = i;

    /* Empty inputs. */
    in = (struct home_recent_input){ order, 0, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 0, "empty order");
    in = (struct home_recent_input){ NULL, 5, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 0, "null order");
    CHECK(home_model_recent(&in, NULL, 16) == 0, "null output");
    in = (struct home_recent_input){ order, 3, epochs, 0 };
    CHECK(home_model_recent(&in, out, 0) == 0, "zero max");

    /* Fewer than ten: played first (desc), remaining fill input order. */
    epochs[0] = 50; epochs[1] = 10; epochs[2] = 0;
    order[0] = 2; order[1] = 0; order[2] = 1;
    in = (struct home_recent_input){ order, 3, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 3, "3 entries count");
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2,
          "3 entries recent desc then fill");

    /* Never-played entries are filled after played ones. */
    epochs[0] = 0; epochs[1] = 20; epochs[2] = 10;
    order[0] = 0; order[1] = 1; order[2] = 2;
    in = (struct home_recent_input){ order, 3, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 3, "played skip zero count");
    CHECK(out[0] == 1 && out[1] == 2 && out[2] == 0,
          "played desc then never-played fill");

    /* Equal epochs keep input order. */
    epochs[0] = 100; epochs[1] = 100; epochs[2] = 0;
    order[0] = 0; order[1] = 1; order[2] = 2;
    in = (struct home_recent_input){ order, 3, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 3, "equal epochs count");
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2,
          "equal epochs keep input order");

    /* More than ten: cap to 10, top epochs with ties in order, fill rest. */
    for (int i = 0; i < 16; i++) {
        order[i] = i;
        epochs[i] = 0;
    }
    epochs[1] = 10; epochs[4] = 40; epochs[6] = 40; epochs[2] = 30;
    in = (struct home_recent_input){ order, 16, epochs, 0 };
    CHECK(home_model_recent(&in, out, 16) == 10, "more than ten capped");
    CHECK(out[0] == 4 && out[1] == 6 && out[2] == 2 && out[3] == 1
          && out[4] == 0 && out[5] == 3 && out[6] == 5 && out[7] == 7
          && out[8] == 8 && out[9] == 9,
          "recent desc, ties by input order, fill from start");

    /* Max smaller than ten still caps. */
    CHECK(home_model_recent(&in, out, 3) == 3, "max 3 caps");
    CHECK(out[0] == 4 && out[1] == 6 && out[2] == 2, "max 3 top recent");

    /* Filter active preserves filtered order up to the recent limit. */
    for (int i = 0; i < 8; i++)
        order[i] = 7 - i;
    in = (struct home_recent_input){ order, 8, epochs, 1 };
    CHECK(home_model_recent(&in, out, 16) == 8, "filter active preserves 8");
    CHECK(out[0] == 7 && out[1] == 6 && out[7] == 0, "filter active order");
    CHECK(home_model_recent(&in, out, 4) == 4, "filter active max");
    CHECK(out[0] == 7 && out[3] == 4, "filter active max order");
    for (int i = 0; i < 16; i++)
        order[i] = 15 - i;
    in = (struct home_recent_input){ order, 16, epochs, 1 };
    CHECK(home_model_recent(&in, out, 16) == 10, "filter active capped to 10");
    CHECK(out[0] == 15 && out[9] == 6, "filter active top ten order");

    /* Tile row: Store, games, Library. */
    CHECK(home_model_tile_count(0) == 2, "tile count 0 games");
    CHECK(home_model_tile_count(3) == 5, "tile count 3 games");
    CHECK(home_model_tile_count(-2) == 2, "tile count negative safe");
    CHECK(home_model_tile_kind(3, 0) == 0, "tile 0 store");
    CHECK(home_model_tile_kind(3, 1) == 1, "tile 1 game");
    CHECK(home_model_tile_kind(3, 3) == 1, "tile 3 game");
    CHECK(home_model_tile_kind(3, 4) == 2, "tile 4 library");
    CHECK(home_model_tile_kind(0, 1) == 2, "tile library with no games");
    CHECK(home_model_tile_kind(3, -1) == 0, "negative tile store");
    {
        int list[3] = { 9, 4, 6 };
        CHECK(home_model_tile_game(list, 3, 1) == 9, "tile game 1");
        CHECK(home_model_tile_game(list, 3, 3) == 6, "tile game 3");
        CHECK(home_model_tile_game(list, 3, 0) == -1, "store no game");
        CHECK(home_model_tile_game(list, 3, 4) == -1, "library no game");
        CHECK(home_model_tile_game(NULL, 3, 1) == -1, "null list");
    }

    if (failures == 0)
        printf("test_home_model: all checks passed\n");
    return failures ? 1 : 0;
}

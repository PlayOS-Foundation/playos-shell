/* SPDX-License-Identifier: MIT */
/*
 * test_settings_hub.c — host tests for the Settings hub grid/scroll model (Sprint 115)
 */
#include "settings_hub_model.h"

#include <assert.h>
#include <stdio.h>

static void
test_grid(void)
{
    assert(settings_hub_rows(9) == 3);
    assert(settings_hub_rows(8) == 2);
    assert(settings_hub_rows(0) == 0);
    assert(settings_hub_card_row(0) == 0 && settings_hub_card_col(0) == 0);
    assert(settings_hub_card_row(3) == 0 && settings_hub_card_col(3) == 3);
    assert(settings_hub_card_row(4) == 1 && settings_hub_card_col(4) == 0);
    assert(settings_hub_card_row(8) == 2 && settings_hub_card_col(8) == 0);
}

static void
test_navigation(void)
{
    /* Horizontal wraps across all cards. */
    assert(settings_hub_move_h(0, -1, 9) == 8);
    assert(settings_hub_move_h(8, 1, 9) == 0);
    assert(settings_hub_move_h(3, 1, 9) == 4);

    /* Vertical moves by one row and clamps (no wrap). */
    assert(settings_hub_move_v(0, 1, 9) == 4);
    assert(settings_hub_move_v(4, 1, 9) == 8);
    assert(settings_hub_move_v(8, 1, 9) == 8);
    assert(settings_hub_move_v(8, -1, 9) == 4);
    assert(settings_hub_move_v(4, -1, 9) == 0);
    assert(settings_hub_move_v(0, -1, 9) == 0);
    assert(settings_hub_move_v(3, 1, 9) == 7);
    /* Partial last row (only card 8 in column 0): Down from any column of
     * row 1 lands on the row's last card so the grid scrolls from anywhere. */
    assert(settings_hub_move_v(4, 1, 9) == 8);
    assert(settings_hub_move_v(5, 1, 9) == 8);
    assert(settings_hub_move_v(6, 1, 9) == 8);
    assert(settings_hub_move_v(7, 1, 9) == 8);
    assert(settings_hub_move_v(8, -1, 9) == 4);
    assert(settings_hub_move_v(5, -1, 9) == 1);
    assert(settings_hub_move_v(3, 1, 8) == 7);
    assert(settings_hub_move_v(7, 1, 8) == 7);
    assert(settings_hub_move_v(5, 1, 8) == 5);
}

static void
test_scroll(void)
{
    /* Layout reality: viewport_h = 2*card_h + gap (two full rows visible).
     * viewport 456, card 220, gap 16, 9 cards (3 rows): content 692, max 236. */
    float ch = 220.0f, gap = 16.0f, vh = 2.0f * ch + gap;

    assert(settings_hub_rows(9) == 3);
    assert(settings_hub_max_scroll(vh, ch, gap, 9) == 236.0f);
    assert(settings_hub_scroll_ensure(0, 0.0f, vh, ch, gap, 9) == 0.0f);
    /* Focusing row 2 snaps down exactly one row (rows 1+2 fully visible). */
    assert(settings_hub_scroll_ensure(8, 0.0f, vh, ch, gap, 9) == 236.0f);
    /* Row 1 keeps the current snapped position (top or bottom pair). */
    assert(settings_hub_scroll_ensure(4, 0.0f, vh, ch, gap, 9) == 0.0f);
    assert(settings_hub_scroll_ensure(4, 236.0f, vh, ch, gap, 9) == 236.0f);
    /* Going back to row 0 snaps to the top again. */
    assert(settings_hub_scroll_ensure(0, 236.0f, vh, ch, gap, 9) == 0.0f);
    /* Two rows fit fully: no scrolling for 8 cards. */
    assert(settings_hub_max_scroll(vh, ch, gap, 8) == 0.0f);
    assert(settings_hub_scroll_ensure(7, 50.0f, vh, ch, gap, 8) == 0.0f);
}

int
main(void)
{
    test_grid();
    test_navigation();
    test_scroll();
    printf("PASS: Settings hub grid, navigation and scroll model\n");
    return 0;
}

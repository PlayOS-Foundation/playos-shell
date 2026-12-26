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
    assert(settings_hub_move_v(3, 1, 8) == 7);
    assert(settings_hub_move_v(7, 1, 8) == 7);
}

static void
test_scroll(void)
{
    /* viewport 500, card 220, gap 16, margin 6, 9 cards (3 rows): content 692 */
    assert(settings_hub_rows(9) == 3);
    assert(settings_hub_max_scroll(500.0f, 220.0f, 16.0f, 6.0f, 9)
           == 198.0f);
    /* Row 0 with scroll 0 stays at the top. */
    assert(settings_hub_scroll_ensure(0, 0.0f, 500.0f, 220.0f, 16.0f, 6.0f,
                                      9) == 0.0f);
    /* Focus row 2 scrolls just enough to show the card plus margin, clamped. */
    {
        float sc = settings_hub_scroll_ensure(8, 0.0f, 500.0f, 220.0f, 16.0f,
                                              6.0f, 9);
        assert(sc == 198.0f); /* 472 + 220 + 6 - 500 = 198 */
    }
    /* Returning to row 0 scrolls back to the top. */
    assert(settings_hub_scroll_ensure(0, 198.0f, 500.0f, 220.0f, 16.0f,
                                      6.0f, 9) == 0.0f);
    /* Row 1 (card 4) fits inside a scrolled viewport without a jump. */
    assert(settings_hub_scroll_ensure(4, 100.0f, 500.0f, 220.0f, 16.0f,
                                      6.0f, 9) == 100.0f);
    /* Two rows fit fully: no scrolling for 8 cards. */
    assert(settings_hub_max_scroll(500.0f, 220.0f, 16.0f, 6.0f, 8) == 0.0f);
    assert(settings_hub_scroll_ensure(7, 50.0f, 500.0f, 220.0f, 16.0f,
                                      6.0f, 8) == 0.0f);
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

/* SPDX-License-Identifier: MIT */
/**
 * settings_hub_model.c — pure Settings hub grid/navigation/scroll model (Sprint 115)
 */
#include "settings_hub_model.h"

int
settings_hub_rows(int count)
{
    if (count <= 0)
        return 0;
    return (count + SETTINGS_HUB_COLS - 1) / SETTINGS_HUB_COLS;
}

int
settings_hub_card_row(int idx)
{
    if (idx < 0)
        return 0;
    return idx / SETTINGS_HUB_COLS;
}

int
settings_hub_card_col(int idx)
{
    if (idx < 0)
        return 0;
    return idx % SETTINGS_HUB_COLS;
}

int
settings_hub_move_h(int cursor, int dir, int count)
{
    if (count <= 0)
        return 0;
    if (cursor < 0 || cursor >= count)
        cursor = 0;
    if (dir < 0)
        cursor = (cursor + count - 1) % count;
    else if (dir > 0)
        cursor = (cursor + 1) % count;
    return cursor;
}

int
settings_hub_move_v(int cursor, int dir, int count)
{
    int rows, row, next_row, col, row_cards, next;

    if (count <= 0)
        return 0;
    if (cursor < 0 || cursor >= count)
        cursor = 0;
    if (dir == 0)
        return cursor;
    rows = settings_hub_rows(count);
    row = cursor / SETTINGS_HUB_COLS;
    next_row = row + (dir < 0 ? -1 : 1);
    if (next_row < 0 || next_row >= rows)
        return cursor;
    /* Preserve the column when the target row has it; a partial last row
     * clamps to its last card so Down/Up still moves to that row. */
    col = cursor % SETTINGS_HUB_COLS;
    row_cards = count - next_row * SETTINGS_HUB_COLS;
    if (row_cards > SETTINGS_HUB_COLS)
        row_cards = SETTINGS_HUB_COLS;
    if (col >= row_cards)
        col = row_cards - 1;
    next = next_row * SETTINGS_HUB_COLS + col;
    return next < 0 ? cursor : next;
}

float
settings_hub_max_scroll(float viewport_h, float card_h, float gap, int count)
{
    int rows = settings_hub_rows(count);
    float content_h;
    float max;

    if (rows <= 0 || viewport_h <= 0.0f)
        return 0.0f;
    content_h = (float)rows * card_h + (float)(rows - 1) * gap;
    max = content_h - viewport_h;
    if (max < 0.0f)
        max = 0.0f;
    return max;
}

float
settings_hub_scroll_ensure(int cursor, float scroll, float viewport_h,
                           float card_h, float gap, int count)
{
    int rows = settings_hub_rows(count);
    int row, visible = 1, max_top, top_row;
    float pitch = card_h + gap;
    float max;

    if (rows <= 0 || viewport_h <= 0.0f)
        return 0.0f;
    if (cursor < 0)
        cursor = 0;
    if (cursor >= count)
        cursor = count - 1;
    row = settings_hub_card_row(cursor);
    if (pitch > 0.0f) {
        int v = (int)((viewport_h + gap) / pitch);

        if (v > 1)
            visible = v;
    }
    if (visible > rows)
        visible = rows;
    max_top = rows - visible;
    if (max_top < 0)
        max_top = 0;
    top_row = 0;
    if (pitch > 0.0f) {
        float r = scroll / pitch;

        top_row = (int)(r + 0.5f);
        if (top_row < 0)
            top_row = 0;
        if (top_row > max_top)
            top_row = max_top;
    }
    if (row < top_row)
        top_row = row;
    if (row >= top_row + visible)
        top_row = row - visible + 1;
    if (top_row < 0)
        top_row = 0;
    if (top_row > max_top)
        top_row = max_top;
    scroll = (float)top_row * pitch;
    max = settings_hub_max_scroll(viewport_h, card_h, gap, count);
    if (scroll > max)
        scroll = max;
    return scroll < 0.0f ? 0.0f : scroll;
}

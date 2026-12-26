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
    if (count <= 0)
        return 0;
    if (cursor < 0 || cursor >= count)
        cursor = 0;
    if (dir < 0) {
        int next = cursor - SETTINGS_HUB_COLS;
        return next < 0 ? cursor : next;
    }
    if (dir > 0) {
        int next = cursor + SETTINGS_HUB_COLS;
        return next >= count ? cursor : next;
    }
    return cursor;
}

float
settings_hub_max_scroll(float viewport_h, float card_h, float gap,
                        float margin, int count)
{
    int rows = settings_hub_rows(count);
    float content_h;
    float max;

    if (rows <= 0 || viewport_h <= 0.0f)
        return 0.0f;
    content_h = (float)rows * card_h + (float)(rows - 1) * gap;
    max = content_h - viewport_h + margin;
    if (max < 0.0f)
        max = 0.0f;
    return max;
}

float
settings_hub_scroll_ensure(int cursor, float scroll, float viewport_h,
                           float card_h, float gap, float margin, int count)
{
    int row;
    float top, bottom, max;

    if (count <= 0 || viewport_h <= 0.0f)
        return 0.0f;
    if (cursor < 0)
        cursor = 0;
    if (cursor >= count)
        cursor = count - 1;
    row = settings_hub_card_row(cursor);
    top = (float)row * (card_h + gap);
    bottom = top + card_h;
    if (top - margin < scroll)
        scroll = top - margin;
    if (bottom + margin > scroll + viewport_h)
        scroll = bottom + margin - viewport_h;
    if (scroll < 0.0f)
        scroll = 0.0f;
    max = settings_hub_max_scroll(viewport_h, card_h, gap, margin, count);
    if (scroll > max)
        scroll = max;
    return scroll;
}

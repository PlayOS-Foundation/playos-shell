/**
 * settings_hub_model.h — pure Settings hub grid/navigation/scroll model (Sprint 115)
 *
 * No raylib, no shell state: the 4-column card grid geometry and the cursor
 * movement/scroll rules used by screen_settings.c.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SETTINGS_HUB_MODEL_H
#define PLAYOS_SETTINGS_HUB_MODEL_H

#define SETTINGS_HUB_COLS         4
#define SETTINGS_HUB_VISIBLE_ROWS 2

int   settings_hub_rows(int count);
int   settings_hub_card_row(int idx);
int   settings_hub_card_col(int idx);

/* Horizontal navigation wraps across all cards; vertical navigation moves by
 * one row (4 cards) and clamps to [0, count-1]. */
int   settings_hub_move_h(int cursor, int dir, int count);
int   settings_hub_move_v(int cursor, int dir, int count);

float settings_hub_max_scroll(float viewport_h, float card_h, float gap,
                              int count);
/* Scroll is snapped to whole rows so the visible rows are never cut: the
 * cursor is kept inside the two-row viewport and the top row index is
 * clamped to [0, rows - visible_rows]. */
float settings_hub_scroll_ensure(int cursor, float scroll, float viewport_h,
                                 float card_h, float gap, int count);

#endif /* PLAYOS_SETTINGS_HUB_MODEL_H */

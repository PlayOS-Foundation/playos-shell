/**
 * ui_metrics.h — pure typography metrics (Sprint 36)
 *
 * Kept separate from render_util.c so the size quantizer can be unit-tested
 * without Raylib or the shell state.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UI_METRICS_H
#define PLAYOS_UI_METRICS_H

int   render_font_size(float scale);
float render_font_spacing(int size);

#endif /* PLAYOS_UI_METRICS_H */

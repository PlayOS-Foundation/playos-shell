/**
 * store_ui.h — shared OpenXMB draw helpers for the Sprint 119 Store screens.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_STORE_UI_H
#define PLAYOS_STORE_UI_H

struct playos_shell;

void store_ui_draw_icon(struct playos_shell *s, const char *store_id,
                        const char *app_id, const char *version,
                        float x, float y, float size, float alpha);

void store_ui_hints(struct playos_shell *s, float u, float y, const char *text);
void store_ui_panel(float x, float y, float w, float h, float radius, float u,
                    int focused);
void store_ui_progress(float x, float y, float w, float h, int percent,
                       float u);
void store_ui_badge(float x, float y, const char *text, float u,
                    float r, float g, float b, float a);
float store_ui_draw_wrapped(const char *text, float x, float y, float max_w,
                            float line_h, float scale, int max_lines,
                            float r, float g, float b, float a);
void store_ui_scrim(float w, float h);

#endif /* PLAYOS_STORE_UI_H */

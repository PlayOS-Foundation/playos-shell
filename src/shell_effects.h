/**
 * shell_effects.h — shared ambient effects component (waves + stars)
 *
 * One visibility switch (s->waves_stars, persisted per profile) gates all
 * animated wave ribbons and star particles across XMB, classic and splash
 * backgrounds. The base gradients and static glows stay.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_SHELL_EFFECTS_H
#define PLAYOS_SHELL_EFFECTS_H

#include "xmb_ui.h"

struct playos_shell;

int  shell_effects_enabled(const struct playos_shell *s);
void shell_effects_draw_xmb_waves(struct playos_shell *s, float u,
                                  const struct xmb_backdrop_cfg *cfg);
void shell_effects_draw_classic_waves(struct playos_shell *s);
void shell_effects_draw_splash(struct playos_shell *s, float u, float alpha);

#endif /* PLAYOS_SHELL_EFFECTS_H */

/**
 * library_live.h — real installed-game Library provider (Sprint 119)
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_LIBRARY_LIVE_H
#define PLAYOS_LIBRARY_LIVE_H

#include "library_model.h"

struct playos_shell;

void library_live_rebuild(struct playos_shell *s);
void library_live_provider_init(struct library_provider *p,
                                struct playos_shell *s);

#endif /* PLAYOS_LIBRARY_LIVE_H */

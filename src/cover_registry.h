/**
 * cover_registry.h — Game Library cover texture cache (Sprint 69)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_COVER_REGISTRY_H
#define PLAYOS_COVER_REGISTRY_H

#include "raylib.h"

Texture2D cover_registry_get(const char *name);
void cover_registry_reset(void);

#endif /* PLAYOS_COVER_REGISTRY_H */

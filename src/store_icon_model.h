/**
 * store_icon_model.h — pure Store icon cache keys and fallback rules (S121).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_STORE_ICON_MODEL_H
#define PLAYOS_STORE_ICON_MODEL_H

#include <stddef.h>

#define STORE_ICON_KEY_MAX 256

enum store_icon_source {
    STORE_ICON_NONE = 0,
    STORE_ICON_CACHED,
    STORE_ICON_INSTALLED,
    STORE_ICON_LUCIDE
};

int store_icon_model_key(char *out, size_t out_sz,
                         const char *store_id, const char *app_id,
                         const char *version);
int store_icon_model_choose(int cached_ok, int installed_ok);

#endif /* PLAYOS_STORE_ICON_MODEL_H */

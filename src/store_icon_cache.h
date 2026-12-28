/**
 * store_icon_cache.h — bounded texture cache for worker-cached Store icons.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_STORE_ICON_CACHE_H
#define PLAYOS_STORE_ICON_CACHE_H

struct playos_shell;

void store_icon_cache_clear(void);
int store_icon_cache_draw(struct playos_shell *s, const char *store_id,
                          const char *app_id, const char *version,
                          float x, float y, float size, float alpha);

#endif /* PLAYOS_STORE_ICON_CACHE_H */

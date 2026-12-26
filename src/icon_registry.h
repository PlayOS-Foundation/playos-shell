/**
 * icon_registry.h — S60 pure icon registry (no raylib)
 *
 * Single source of truth for the 16 original PlayOS action/category icons.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_ICON_REGISTRY_H
#define PLAYOS_ICON_REGISTRY_H

#include <stddef.h>

enum shell_icon_id {
    SHELL_ICON_GAMES = 0,
    SHELL_ICON_SETTINGS,
    SHELL_ICON_NETWORK,
    SHELL_ICON_SYSTEM,
    SHELL_ICON_POWER,
    SHELL_ICON_PROFILE,
    SHELL_ICON_GUEST,
    SHELL_ICON_ADD_USER,
    SHELL_ICON_SLEEP,
    SHELL_ICON_RESTART,
    SHELL_ICON_SHUTDOWN,
    SHELL_ICON_SEARCH,
    SHELL_ICON_SORT,
    SHELL_ICON_LAUNCH,
    SHELL_ICON_FAVORITE,
    SHELL_ICON_SCREENSHOT,
    SHELL_ICON_COUNT
};

enum shell_icon_pack {
    SHELL_ICON_PACK_PLAYOS = 0,
    SHELL_ICON_PACK_LUCIDE = 1
};

struct shell_icon_desc {
    int         id;
    const char *name;
    int         category;   /* 0..4 media-bar category, -1 if action icon */
    int         fallback;   /* procedural fallback kind (always valid) */
};

int icon_registry_count(void);
const struct shell_icon_desc *icon_registry_get(int id);
int icon_registry_find(const char *name);
const char *icon_registry_name(int id);
int icon_registry_category(int id);
int icon_registry_fallback(int id);
int icon_registry_valid(void);
int icon_registry_category_for_icon(int slot);
void icon_registry_paths(int id, char *installed, size_t icap,
                         char *repo, size_t rcap);
void icon_registry_svg_paths(int id, char *installed, size_t icap,
                             char *repo, size_t rcap);

/* S116: icon pack selection (pure global state, no raylib) and the Lucide
 * subset mappings: the 16 shell icons and the 9 Settings area categories. */
void icon_registry_set_pack(int pack);
int  icon_registry_pack(void);
const char *icon_registry_lucide_icon_name(int id);
const char *icon_registry_lucide_setting_name(int area);
void icon_registry_lucide_svg_paths(const char *name, char *installed,
                                    size_t icap, char *repo, size_t rcap);

#endif /* PLAYOS_ICON_REGISTRY_H */

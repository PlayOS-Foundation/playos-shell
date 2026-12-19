/**
 * icon_registry.c — S60 pure icon registry (no raylib)
 *
 * SPDX-License-Identifier: MIT
 */

#include "icon_registry.h"

#include <stdio.h>
#include <string.h>

static const struct shell_icon_desc k_icons[SHELL_ICON_COUNT] = {
    { SHELL_ICON_GAMES,      "games",      0, 0 },
    { SHELL_ICON_SETTINGS,   "settings",   1, 1 },
    { SHELL_ICON_NETWORK,    "network",    2, 2 },
    { SHELL_ICON_SYSTEM,     "system",     3, 3 },
    { SHELL_ICON_POWER,      "power",      4, 4 },
    { SHELL_ICON_PROFILE,    "profile",   -1, 5 },
    { SHELL_ICON_GUEST,      "guest",     -1, 6 },
    { SHELL_ICON_ADD_USER,   "add-user",  -1, 7 },
    { SHELL_ICON_SLEEP,      "sleep",     -1, 8 },
    { SHELL_ICON_RESTART,    "restart",   -1, 9 },
    { SHELL_ICON_SHUTDOWN,   "shutdown",  -1, 10 },
    { SHELL_ICON_SEARCH,     "search",    -1, 11 },
    { SHELL_ICON_SORT,       "sort",      -1, 12 },
    { SHELL_ICON_LAUNCH,     "launch",    -1, 13 },
    { SHELL_ICON_FAVORITE,   "favorite",  -1, 14 },
    { SHELL_ICON_SCREENSHOT, "screenshot",-1, 15 },
};

int
icon_registry_count(void)
{
    return SHELL_ICON_COUNT;
}

const struct shell_icon_desc *
icon_registry_get(int id)
{
    if (id < 0 || id >= SHELL_ICON_COUNT)
        return NULL;
    return &k_icons[id];
}

int
icon_registry_find(const char *name)
{
    if (!name)
        return -1;
    for (int i = 0; i < SHELL_ICON_COUNT; i++)
        if (strcmp(k_icons[i].name, name) == 0)
            return i;
    return -1;
}

const char *
icon_registry_name(int id)
{
    const struct shell_icon_desc *d = icon_registry_get(id);
    return d ? d->name : "";
}

int
icon_registry_category(int id)
{
    const struct shell_icon_desc *d = icon_registry_get(id);
    return d ? d->category : -1;
}

int
icon_registry_fallback(int id)
{
    const struct shell_icon_desc *d = icon_registry_get(id);
    return d ? d->fallback : -1;
}

int
icon_registry_category_for_icon(int slot)
{
    if (slot < 0 || slot > 4)
        return -1;
    for (int i = 0; i < SHELL_ICON_COUNT; i++)
        if (k_icons[i].category == slot)
            return k_icons[i].id;
    return -1;
}

int
icon_registry_valid(void)
{
    for (int i = 0; i < SHELL_ICON_COUNT; i++) {
        const struct shell_icon_desc *d = &k_icons[i];
        if (d->id != i || !d->name || !d->name[0] || d->fallback < 0)
            return 0;
        for (int j = i + 1; j < SHELL_ICON_COUNT; j++)
            if (strcmp(d->name, k_icons[j].name) == 0)
                return 0;
    }
    return 1;
}

static void
icon_registry_paths_ext(int id, const char *ext, char *installed,
                        size_t icap, char *repo, size_t rcap)
{
    const struct shell_icon_desc *d = icon_registry_get(id);
    if (installed && icap)
        installed[0] = '\0';
    if (repo && rcap)
        repo[0] = '\0';
    if (!d)
        return;
    if (installed && icap)
        snprintf(installed, icap,
                 "/usr/share/playos-shell/assets/xmb/icons/%s.%s",
                 d->name, ext);
    if (repo && rcap)
        snprintf(repo, rcap, "assets/xmb/icons/%s.%s", d->name, ext);
}

void
icon_registry_paths(int id, char *installed, size_t icap,
                    char *repo, size_t rcap)
{
    icon_registry_paths_ext(id, "png", installed, icap, repo, rcap);
}

void
icon_registry_svg_paths(int id, char *installed, size_t icap,
                        char *repo, size_t rcap)
{
    icon_registry_paths_ext(id, "svg", installed, icap, repo, rcap);
}

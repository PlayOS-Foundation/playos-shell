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

/* S116: Lucide subset (pinned commit in assets/xmb/icons/lucide/LICENSE). */
static const char *const k_lucide_icons[SHELL_ICON_COUNT] = {
    "gamepad-2",   /* GAMES */
    "settings",    /* SETTINGS */
    "wifi",        /* NETWORK */
    "layout-grid", /* SYSTEM */
    "zap",         /* POWER */
    "user",        /* PROFILE */
    "user-round",  /* GUEST */
    "user-plus",   /* ADD_USER */
    "moon",        /* SLEEP */
    "rotate-cw",   /* RESTART */
    "power",       /* SHUTDOWN */
    "search",      /* SEARCH */
    "arrow-down-up", /* SORT */
    "play",        /* LAUNCH */
    "heart",       /* FAVORITE */
    "camera",      /* SCREENSHOT */
};

static const char *const k_lucide_settings[9] = {
    "monitor",    /* Display & Video */
    "palette",    /* Appearance & Theme */
    "volume-2",   /* Audio & Voice */
    "gamepad-2",  /* Controller & Input */
    "bluetooth",  /* Bluetooth */
    "zap",        /* Performance & Power */
    "wifi",       /* Network */
    "hard-drive", /* Storage & Saves */
    "settings",   /* System & Updates */
};

static int g_icon_pack = SHELL_ICON_PACK_LUCIDE;

void
icon_registry_set_pack(int pack)
{
    g_icon_pack = (pack == SHELL_ICON_PACK_PLAYOS)
                ? SHELL_ICON_PACK_PLAYOS : SHELL_ICON_PACK_LUCIDE;
}

int
icon_registry_pack(void)
{
    return g_icon_pack;
}

const char *
icon_registry_lucide_icon_name(int id)
{
    if (id < 0 || id >= SHELL_ICON_COUNT)
        return NULL;
    return k_lucide_icons[id];
}

const char *
icon_registry_lucide_setting_name(int area)
{
    if (area < 0 || area >= (int)(sizeof(k_lucide_settings) /
                                  sizeof(k_lucide_settings[0])))
        return NULL;
    return k_lucide_settings[area];
}

static int
lucide_name_valid(const char *name)
{
    if (!name || !name[0] || strlen(name) >= 40)
        return 0;
    for (const char *p = name; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
              *p == '-'))
            return 0;
    }
    return 1;
}

void
icon_registry_lucide_svg_paths(const char *name, char *installed,
                               size_t icap, char *repo, size_t rcap)
{
    if (installed && icap)
        installed[0] = '\0';
    if (repo && rcap)
        repo[0] = '\0';
    if (!lucide_name_valid(name))
        return;
    if (installed && icap)
        snprintf(installed, icap,
                 "/usr/share/playos-shell/assets/xmb/icons/lucide/%s.svg",
                 name);
    if (repo && rcap)
        snprintf(repo, rcap,
                 "assets/xmb/icons/lucide/%s.svg", name);
}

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

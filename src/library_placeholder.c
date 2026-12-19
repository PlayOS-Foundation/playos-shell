/**
 * library_placeholder.c — placeholder Game Library provider (Sprint 69)
 *
 * The 12 entries, 7 installed and 10 demos are intentionally fictional
 * placeholders from the Stitch Game Library design until a real
 * library/store backend replaces this provider.
 *
 * SPDX-License-Identifier: MIT
 */

#include "library_placeholder.h"

#include <stddef.h>

static const struct library_entry k_placeholder_entries[] = {
    { "armored-core", "Armored Core VI", "Steam", "62.4 GB", 1, 1, "armored-core" },
    { "elden-ring", "Elden Ring", "Steam", "68.1 GB", 1, 1, "elden-ring" },
    { "demons-souls", "Demon's Souls", "RPCS3", "8.4 GB", 1, 0, "demons-souls" },
    { "cyberpunk", "Cyberpunk 2077", "Steam", "74.0 GB", 1, 1, "cyberpunk" },
    { "hades", "Hades II", "Steam", "7.2 GB", 1, 1, "hades" },
    { "god-of-war", "God of War Ragnarok", "Steam", "Not Installed", 0, 1, "god-of-war" },
    { "hollow-knight", "Hollow Knight", "EmuDeck", "Not Installed", 0, 0, "hollow-knight" },
    { "returnal", "Returnal", "Steam", "Not Installed", 0, 1, "returnal" },
    { "sekiro", "Sekiro", "Steam", "25.4 GB", 1, 1, "sekiro" },
    { "balatro", "Balatro", "Steam", "0.8 GB", 1, 1, "balatro" },
    { "dead-cells", "Dead Cells", "Steam", "Not Installed", 0, 1, "dead-cells" },
    { "ghost-of-tsushima", "Ghost of Tsushima", "Steam", "Not Installed", 0, 1, "ghost-of-tsushima" },
};

#define PLACEHOLDER_COUNT \
    ((int)(sizeof(k_placeholder_entries) / sizeof(k_placeholder_entries[0])))

static int
placeholder_count(void *ctx)
{
    (void)ctx;
    return PLACEHOLDER_COUNT;
}

static const struct library_entry *
placeholder_get(void *ctx, int index)
{
    (void)ctx;
    if (index < 0 || index >= PLACEHOLDER_COUNT)
        return NULL;
    return &k_placeholder_entries[index];
}

static const struct library_provider k_provider = {
    .ctx = NULL,
    .count = placeholder_count,
    .get = placeholder_get,
};

const struct library_provider *
library_placeholder_provider(void)
{
    return &k_provider;
}

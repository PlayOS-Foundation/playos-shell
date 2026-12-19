/**
 * cover_registry.c — Game Library cover texture cache (Sprint 69)
 *
 * Fixed-capacity name-keyed cache: each cover is loaded at most once from
 * /usr/share/playos-shell/assets/xmb/library/<name>.png, then repo path.
 * Missing/invalid names return a zero Texture2D and are not retried.
 *
 * SPDX-License-Identifier: MIT
 */

#include "cover_registry.h"

#include <stdio.h>
#include <string.h>

#define COVER_REGISTRY_MAX 64
#define COVER_NAME_MAX     64

struct cover_slot {
    char      name[COVER_NAME_MAX];
    Texture2D tex;
    int       tried;
};

static struct cover_slot s_slots[COVER_REGISTRY_MAX];
static int s_count;

static int
cover_name_valid(const char *name)
{
    size_t n;
    if (!name || !name[0])
        return 0;
    n = strlen(name);
    if (n >= COVER_NAME_MAX)
        return 0;
    for (const char *p = name; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

Texture2D
cover_registry_get(const char *name)
{
    struct cover_slot *slot = NULL;
    char path[512];

    if (!cover_name_valid(name))
        return (Texture2D){ 0 };

    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_slots[i].name, name) == 0) {
            slot = &s_slots[i];
            break;
        }
    }
    if (!slot) {
        if (s_count >= COVER_REGISTRY_MAX)
            return (Texture2D){ 0 };
        slot = &s_slots[s_count++];
        memset(slot, 0, sizeof(*slot));
        snprintf(slot->name, sizeof(slot->name), "%s", name);
    }
    if (!slot->tried) {
        slot->tried = 1;
        snprintf(path, sizeof(path),
                 "/usr/share/playos-shell/assets/xmb/library/%s.png", name);
        slot->tex = LoadTexture(path);
        if (slot->tex.id == 0) {
            snprintf(path, sizeof(path),
                     "assets/xmb/library/%s.png", name);
            slot->tex = LoadTexture(path);
        }
    }
    return slot->tex;
}

void
cover_registry_reset(void)
{
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].tex.id != 0)
            UnloadTexture(s_slots[i].tex);
    }
    memset(s_slots, 0, sizeof(s_slots));
    s_count = 0;
}

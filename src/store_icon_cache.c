/**
 * store_icon_cache.c — bounded texture cache for worker-cached Store icons (S121).
 *
 * Uses the libplayos icon-path API only; never constructs /data/stores paths
 * or performs network I/O. Loading and failures are cached per key until the
 * cache is cleared (catalog refresh/version change/init).
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_icon_cache.h"
#include "store_icon_model.h"
#include "shell.h"

#include "playos/playos_store.h"

#include "raylib.h"

#include <stdio.h>
#include <string.h>

#define STORE_ICON_CACHE_MAX 128

struct store_icon_slot {
    char      key[STORE_ICON_KEY_MAX];
    Texture2D tex;
    int       tried;
};

static struct store_icon_slot s_slots[STORE_ICON_CACHE_MAX];
static int s_count;

void
store_icon_cache_clear(void)
{
    int i;

    for (i = 0; i < s_count; i++) {
        if (s_slots[i].tex.id != 0)
            UnloadTexture(s_slots[i].tex);
    }
    memset(s_slots, 0, sizeof(s_slots));
    s_count = 0;
}

static struct store_icon_slot *
slot_for(const char *key)
{
    int i;

    for (i = 0; i < s_count; i++) {
        if (strcmp(s_slots[i].key, key) == 0)
            return &s_slots[i];
    }
    if (s_count >= STORE_ICON_CACHE_MAX)
        return NULL;
    memset(&s_slots[s_count], 0, sizeof(s_slots[s_count]));
    snprintf(s_slots[s_count].key, sizeof(s_slots[s_count].key), "%s", key);
    return &s_slots[s_count++];
}

int
store_icon_cache_draw(struct playos_shell *s, const char *store_id,
                      const char *app_id, const char *version,
                      float x, float y, float size, float alpha)
{
    char key[STORE_ICON_KEY_MAX];
    char path[PLAYOS_STORE_ICON_PATH_MAX];
    struct store_icon_slot *slot;
    Rectangle src, dst;
    Color tint;

    (void)s;
    if (store_icon_model_key(key, sizeof(key), store_id, app_id, version) != 0)
        return 0;
    slot = slot_for(key);
    if (!slot)
        return 0;
    if (!slot->tried) {
        slot->tried = 1;
        if (playos_store_icon_path(store_id, app_id, version,
                                   path, sizeof(path)) == 0)
            slot->tex = LoadTexture(path);
    }
    if (slot->tex.id == 0 || slot->tex.width <= 0 || slot->tex.height <= 0)
        return 0;
    if (alpha < 0.0f)
        alpha = 0.0f;
    if (alpha > 1.0f)
        alpha = 1.0f;
    src = (Rectangle){ 0.0f, 0.0f, (float)slot->tex.width,
                       (float)slot->tex.height };
    dst = (Rectangle){ x, y, size, size };
    tint = (Color){ 255, 255, 255, (unsigned char)(alpha * 255.0f) };
    DrawTexturePro(slot->tex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    return 1;
}

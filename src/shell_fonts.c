/**
 * shell_fonts.c — selectable UI font families (Appearance setting)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_fonts.h"
#include "shell_strings.h"

#include <string.h>

static const char *const k_font_ids[] = {
    "default", "inter", "ubuntu", "plex"
};
static const enum shell_str_id k_font_labels[] = {
    SHELL_STR_FONT_DEFAULT, SHELL_STR_FONT_INTER,
    SHELL_STR_FONT_UBUNTU, SHELL_STR_FONT_PLEX
};
#define FONT_COUNT ((int)(sizeof(k_font_ids) / sizeof(k_font_ids[0])))

static int g_font_idx = 0;
static struct shell_font_desc s_desc;

int
shell_font_count(void)
{
    return FONT_COUNT;
}

const struct shell_font_desc *
shell_font_at(int index)
{
    if (index < 0 || index >= FONT_COUNT)
        return NULL;
    s_desc.id = k_font_ids[index];
    s_desc.label = shell_str(k_font_labels[index]);
    return &s_desc;
}

const char *
shell_font_id(void)
{
    return k_font_ids[g_font_idx];
}

int
shell_font_index(void)
{
    return g_font_idx;
}

int
shell_font_valid(const char *id)
{
    if (!id || !id[0])
        return 0;
    for (int i = 0; i < FONT_COUNT; i++)
        if (strcmp(k_font_ids[i], id) == 0)
            return 1;
    return 0;
}

int
shell_font_apply(const char *id)
{
    if (!id)
        return -1;
    for (int i = 0; i < FONT_COUNT; i++) {
        if (strcmp(k_font_ids[i], id) == 0) {
            g_font_idx = i;
            return 0;
        }
    }
    return -1;
}

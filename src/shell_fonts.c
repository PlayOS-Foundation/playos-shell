/**
 * shell_fonts.c — selectable UI font families (Appearance setting)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_fonts.h"

#include <string.h>

static const struct shell_font_desc k_fonts[] = {
    { "default", "PlayOS Default" },
    { "inter",   "Inter" },
    { "ubuntu",  "Ubuntu derivative PlayOS" },
    { "plex",    "PlayOS Sans" },
};

static int g_font_idx = 0;

int
shell_font_count(void)
{
    return (int)(sizeof(k_fonts) / sizeof(k_fonts[0]));
}

const struct shell_font_desc *
shell_font_at(int index)
{
    if (index < 0 || index >= shell_font_count())
        return NULL;
    return &k_fonts[index];
}

const char *
shell_font_id(void)
{
    return k_fonts[g_font_idx].id;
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
    for (int i = 0; i < shell_font_count(); i++)
        if (strcmp(k_fonts[i].id, id) == 0)
            return 1;
    return 0;
}

int
shell_font_apply(const char *id)
{
    if (!id)
        return -1;
    for (int i = 0; i < shell_font_count(); i++) {
        if (strcmp(k_fonts[i].id, id) == 0) {
            g_font_idx = i;
            return 0;
        }
    }
    return -1;
}

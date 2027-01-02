/**
 * shell_screens.c — single screen registry and lookup dispatch (P2-S4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_screens.h"

#include <stddef.h>
#include <string.h>

struct shell_screen_alias {
    const char *name;
    enum playos_screen id;
};

#define SHELL_SCREEN(sid, sname, topbar, enter, update, draw, hud, busy) \
    { sid, sname, topbar, enter, update, draw, hud, busy },
#define SHELL_SCREEN_ALIAS(alias, sid)

static const struct shell_screen_desc k_shell_screens[] = {
#include "shell_screens.def"
};

#undef SHELL_SCREEN
#undef SHELL_SCREEN_ALIAS

#define SHELL_SCREEN(sid, sname, topbar, enter, update, draw, hud, busy)
#define SHELL_SCREEN_ALIAS(alias, sid) { alias, sid },

static const struct shell_screen_alias k_shell_screen_aliases[] = {
#include "shell_screens.def"
};

#undef SHELL_SCREEN
#undef SHELL_SCREEN_ALIAS

const struct shell_screen_desc *
shell_screen_desc(enum playos_screen id)
{
    size_t i;

    if ((int)id < 0 || (int)id >= (int)SCREEN_COUNT)
        return NULL;
    for (i = 0; i < sizeof(k_shell_screens) / sizeof(k_shell_screens[0]); i++) {
        if (k_shell_screens[i].id == id)
            return &k_shell_screens[i];
    }
    return NULL;
}

const struct shell_screen_desc *
shell_screen_lookup_debug(const char *name)
{
    size_t i;

    if (!name || !name[0])
        return NULL;
    for (i = 0; i < sizeof(k_shell_screens) / sizeof(k_shell_screens[0]); i++) {
        if (strcmp(k_shell_screens[i].name, name) == 0)
            return &k_shell_screens[i];
    }
    for (i = 0;
         i < sizeof(k_shell_screen_aliases) / sizeof(k_shell_screen_aliases[0]);
         i++) {
        if (strcmp(k_shell_screen_aliases[i].name, name) == 0)
            return shell_screen_desc(k_shell_screen_aliases[i].id);
    }
    return NULL;
}

const char *
shell_screen_scene(enum playos_screen id)
{
    const struct shell_screen_desc *d = shell_screen_desc(id);

    return d ? d->name : NULL;
}

int
shell_screen_topbar_section(enum playos_screen id)
{
    const struct shell_screen_desc *d = shell_screen_desc(id);

    return d ? d->topbar_section : 0;
}

void
shell_screen_enter(struct playos_shell *s)
{
    const struct shell_screen_desc *d;

    if (!s)
        return;
    d = shell_screen_desc(s->current_screen);
    if (d && d->enter)
        d->enter(s);
}

void
shell_screen_update(struct playos_shell *s)
{
    const struct shell_screen_desc *d;

    if (!s)
        return;
    d = shell_screen_desc(s->current_screen);
    if (d && d->update)
        d->update(s);
}

void
shell_screen_draw(struct playos_shell *s)
{
    const struct shell_screen_desc *d;

    if (!s)
        return;
    d = shell_screen_desc(s->current_screen);
    if (d && d->draw)
        d->draw(s);
}

bool
shell_screen_hud_owns(const struct playos_shell *s)
{
    const struct shell_screen_desc *d;

    if (!s)
        return false;
    d = shell_screen_desc(s->current_screen);
    return d && d->hud_owns ? d->hud_owns(s) : false;
}

bool
shell_screen_busy(const struct playos_shell *s)
{
    const struct shell_screen_desc *d;

    if (!s)
        return false;
    d = shell_screen_desc(s->current_screen);
    return d && d->busy ? d->busy(s) : false;
}

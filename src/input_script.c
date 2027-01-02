/**
 * input_script.c — dev-only scripted controller input (P4-S4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "input_script.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct script_token {
    const char *name;
    playos_button_mask_t mask;
};

static const struct script_token k_tokens[] = {
    { "SOUTH",       PLAYOS_BUTTON_SOUTH },
    { "EAST",        PLAYOS_BUTTON_EAST },
    { "WEST",        PLAYOS_BUTTON_WEST },
    { "NORTH",       PLAYOS_BUTTON_NORTH },
    { "DPAD_UP",     PLAYOS_BUTTON_DPAD_UP },
    { "DPAD_DOWN",   PLAYOS_BUTTON_DPAD_DOWN },
    { "DPAD_LEFT",   PLAYOS_BUTTON_DPAD_LEFT },
    { "DPAD_RIGHT",  PLAYOS_BUTTON_DPAD_RIGHT },
    { "L1",          PLAYOS_BUTTON_L1 },
    { "R1",          PLAYOS_BUTTON_R1 },
    { "L3",          PLAYOS_BUTTON_L3 },
    { "R3",          PLAYOS_BUTTON_R3 },
    { "START",       PLAYOS_BUTTON_START },
    { "SELECT",      PLAYOS_BUTTON_SELECT },
    { "SYSTEM",      PLAYOS_BUTTON_SYSTEM },
    { "QUICK_MENU",  PLAYOS_BUTTON_QUICK_MENU },
};

void
shell_input_script_reset(struct shell_input_script *sc)
{
    if (sc)
        memset(sc, 0, sizeof(*sc));
}

int
shell_input_script_parse_button(const char *token, playos_button_mask_t *mask,
                                const char **name)
{
    size_t i;

    if (!token || !token[0])
        return -1;
    if (strcmp(token, "POWER") == 0)
        return -1;
    for (i = 0; i < sizeof(k_tokens) / sizeof(k_tokens[0]); i++) {
        if (strcmp(token, k_tokens[i].name) == 0) {
            if (mask)
                *mask = k_tokens[i].mask;
            if (name)
                *name = k_tokens[i].name;
            return 0;
        }
    }
    return -1;
}

static void
script_sort_events(struct shell_input_script *sc)
{
    int i;

    /* Stable insertion sort by timestamp so scripts may list events in any
     * order while simultaneous events keep their file order. */
    for (i = 1; i < sc->count; i++) {
        struct shell_input_script_event key = sc->events[i];
        int j = i - 1;

        while (j >= 0 && sc->events[j].at_ms > key.at_ms) {
            sc->events[j + 1] = sc->events[j];
            j--;
        }
        sc->events[j + 1] = key;
    }
}

static void
script_set_error(char *err, size_t errsz, const char *source, int lineno,
                 const char *msg)
{
    if (err && errsz > 0 && err[0] == '\0')
        snprintf(err, errsz, "%s:%d: %s", source ? source : "<script>",
                 lineno, msg);
}

static int
script_parse_line(struct shell_input_script *sc, const char *line, int lineno,
                  const char *source, char *err, size_t errsz)
{
    const char *p = line;
    char action[16];
    char button[32];
    char *end = NULL;
    size_t len = 0;
    long at_ms;
    playos_button_mask_t mask = 0;
    const char *canonical = NULL;
    bool press;

    while (*p && isspace((unsigned char)*p))
        p++;
    if (*p == '\0' || *p == '#')
        return 0;

    at_ms = strtol(p, &end, 10);
    if (end == p || at_ms < 0 || at_ms > 3600000L ||
        (*end != '\0' && !isspace((unsigned char)*end))) {
        script_set_error(err, errsz, source, lineno,
                         "expected '<t_ms> press|release <BUTTON>'");
        return -1;
    }
    p = end;
    while (*p && isspace((unsigned char)*p))
        p++;

    while (*p && !isspace((unsigned char)*p) && *p != '#' &&
           len + 1 < sizeof(action))
        action[len++] = *p++;
    action[len] = '\0';
    if (strcmp(action, "press") == 0)
        press = true;
    else if (strcmp(action, "release") == 0)
        press = false;
    else {
        script_set_error(err, errsz, source, lineno,
                         "action must be 'press' or 'release'");
        return -1;
    }

    while (*p && isspace((unsigned char)*p))
        p++;
    len = 0;
    while (*p && !isspace((unsigned char)*p) && *p != '#' &&
           len + 1 < sizeof(button))
        button[len++] = *p++;
    button[len] = '\0';
    while (*p && isspace((unsigned char)*p))
        p++;
    if (*p != '\0' && *p != '#') {
        script_set_error(err, errsz, source, lineno,
                         "unexpected trailing text");
        return -1;
    }
    if (shell_input_script_parse_button(button, &mask, &canonical) != 0) {
        script_set_error(err, errsz, source, lineno,
                         strcmp(button, "POWER") == 0
                             ? "POWER is excluded from input scripts"
                             : "unknown button token");
        return -1;
    }
    if (sc->count >= SHELL_INPUT_SCRIPT_MAX) {
        sc->dropped++;
        return 0;
    }
    sc->events[sc->count].at_ms = (int32_t)at_ms;
    sc->events[sc->count].press = press;
    sc->events[sc->count].button = mask;
    sc->events[sc->count].name = canonical;
    sc->count++;
    return 0;
}

int
shell_input_script_parse_text(struct shell_input_script *sc, const char *text,
                              const char *source, char *err, size_t errsz)
{
    const char *p;
    int lineno = 0;

    if (!sc)
        return -1;
    shell_input_script_reset(sc);
    if (err && errsz > 0)
        err[0] = '\0';
    if (!text)
        return 0;

    p = text;
    while (*p) {
        char line[128];
        size_t len = 0;

        lineno++;
        while (*p && *p != '\n') {
            if (len + 1 < sizeof(line))
                line[len++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' ||
                           line[len - 1] == '\t'))
            len--;
        line[len] = '\0';
        if (script_parse_line(sc, line, lineno, source, err, errsz) != 0)
            sc->dropped++;
    }

    script_sort_events(sc);
    sc->loaded = true;
    return sc->count;
}

int
shell_input_script_parse(struct shell_input_script *sc, const char *path,
                         char *err, size_t errsz)
{
    FILE *f;
    char line[256];
    char text[4096];
    size_t used = 0;
    int lineno = 0;
    int rc;

    if (!sc || !path || !path[0])
        return -1;
    shell_input_script_reset(sc);
    if (err && errsz > 0)
        err[0] = '\0';
    f = fopen(path, "r");
    if (!f) {
        if (err && errsz > 0)
            snprintf(err, errsz, "cannot open %s", path);
        return -1;
    }

    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);

        lineno++;
        if (used + len + 1 >= sizeof(text)) {
            script_set_error(err, errsz, path, lineno, "script too long");
            sc->dropped++;
            continue;
        }
        memcpy(text + used, line, len);
        used += len;
    }
    fclose(f);
    text[used] = '\0';

    rc = shell_input_script_parse_text(sc, text, path, err, errsz);
    if (rc < 0)
        return rc;
    return sc->count;
}

int
shell_input_script_due(struct shell_input_script *sc, int64_t now_ms,
                       struct shell_input_script_event *out, int max)
{
    int n = 0;

    if (!sc || !sc->loaded || !out || max <= 0)
        return 0;
    if (!sc->started) {
        sc->started = true;
        sc->origin_ms = now_ms;
    }
    while (sc->next < sc->count && n < max &&
           now_ms - sc->origin_ms >= (int64_t)sc->events[sc->next].at_ms) {
        out[n++] = sc->events[sc->next];
        sc->next++;
    }
    return n;
}

int
shell_input_script_wait_ms(const struct shell_input_script *sc, int64_t now_ms)
{
    int64_t delta;

    if (!sc || !sc->loaded || sc->next >= sc->count)
        return -1;
    if (!sc->started)
        return 0;
    delta = sc->origin_ms + (int64_t)sc->events[sc->next].at_ms - now_ms;
    if (delta <= 0)
        return 0;
    if (delta > INT_MAX)
        return INT_MAX;
    return (int)delta;
}

bool
shell_input_script_complete(const struct shell_input_script *sc)
{
    return sc && sc->loaded && sc->next >= sc->count;
}

bool
shell_input_script_screenshot_ready(const struct shell_input_script *sc,
                                    int64_t now_ms)
{
    int64_t end_ms;

    if (!sc || !sc->loaded)
        return true;
    if (!sc->started || sc->next < sc->count)
        return false;
    end_ms = (sc->count > 0 ? (int64_t)sc->events[sc->count - 1].at_ms : 0) +
             SHELL_INPUT_SCRIPT_SETTLE_MS;
    return now_ms - sc->origin_ms >= end_ms;
}

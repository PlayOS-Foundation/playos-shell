/**
 * input_script.h — dev-only scripted controller input (P4-S4)
 *
 * Pure parser/scheduler for PLAYOS_DEBUG_INPUT_SCRIPT: a text file of timed
 * press/release events, absolute milliseconds from the first shell poll.
 * No allocation; the caller owns one fixed-size struct.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_INPUT_SCRIPT_H
#define PLAYOS_SHELL_INPUT_SCRIPT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "playos/playos_input.h"

#define SHELL_INPUT_SCRIPT_MAX        256
#define SHELL_INPUT_SCRIPT_SETTLE_MS  300

struct shell_input_script_event {
    int32_t at_ms;
    bool press;
    playos_button_mask_t button;
    const char *name;   /* canonical button token (static storage) */
};

struct shell_input_script {
    struct shell_input_script_event events[SHELL_INPUT_SCRIPT_MAX];
    int count;
    int next;           /* index of the next event to emit */
    bool loaded;        /* a script was parsed (even with 0 events) */
    bool started;       /* origin_ms captured on the first poll */
    int64_t origin_ms;
    int dropped;        /* invalid lines and overflow events */
};

void shell_input_script_reset(struct shell_input_script *sc);

/* Parse text lines into sc (resets sc first). Returns the event count (>= 0),
 * or -1 on a fatal error. Bad lines are skipped and counted in sc->dropped. */
int shell_input_script_parse_text(struct shell_input_script *sc,
                                  const char *text, const char *source,
                                  char *err, size_t errsz);

/* Load a script file. Returns the event count (>= 0), or -1 on open error. */
int shell_input_script_parse(struct shell_input_script *sc, const char *path,
                             char *err, size_t errsz);

/* Map a script button token to a button mask. Returns 0 on success and fills
 * *mask / *name (canonical token), or -1 when the token is unknown/excluded. */
int shell_input_script_parse_button(const char *token,
                                    playos_button_mask_t *mask,
                                    const char **name);

/* Collect events due at now_ms (starts the origin on the first call). */
int shell_input_script_due(struct shell_input_script *sc, int64_t now_ms,
                           struct shell_input_script_event *out, int max);

/* Milliseconds until the next scheduled event, 0 when due/needs start, or
 * -1 when no event remains (or no script is loaded). */
int shell_input_script_wait_ms(const struct shell_input_script *sc,
                               int64_t now_ms);

/* True when a script was loaded and all events have been emitted. */
bool shell_input_script_complete(const struct shell_input_script *sc);

/* True when a dev SIGUSR1 screenshot should be served now: immediately for
 * normal runs, after the final scripted event plus the settle window when a
 * script is active. */
bool shell_input_script_screenshot_ready(const struct shell_input_script *sc,
                                         int64_t now_ms);

#endif /* PLAYOS_SHELL_INPUT_SCRIPT_H */

/**
 * test_input_script.c — P4-S4 host tests for the scripted-input parser
 *
 * SPDX-License-Identifier: MIT
 */

#include "input_script.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static void
test_tokens(void)
{
    playos_button_mask_t mask = 0;
    const char *name = NULL;

    CHECK(shell_input_script_parse_button("SOUTH", &mask, &name) == 0 &&
          mask == PLAYOS_BUTTON_SOUTH && strcmp(name, "SOUTH") == 0,
          "SOUTH maps to PLAYOS_BUTTON_SOUTH");
    CHECK(shell_input_script_parse_button("DPAD_RIGHT", &mask, &name) == 0 &&
          mask == PLAYOS_BUTTON_DPAD_RIGHT, "DPAD_RIGHT maps correctly");
    CHECK(shell_input_script_parse_button("QUICK_MENU", &mask, &name) == 0 &&
          mask == PLAYOS_BUTTON_QUICK_MENU, "QUICK_MENU maps correctly");
    CHECK(shell_input_script_parse_button("POWER", &mask, &name) != 0,
          "POWER is excluded");
    CHECK(shell_input_script_parse_button("NOPE", &mask, &name) != 0,
          "unknown token rejected");
    CHECK(shell_input_script_parse_button("", &mask, &name) != 0,
          "empty token rejected");
}

static void
test_parse_text(void)
{
    struct shell_input_script sc;
    char err[128];
    const char *script =
        "# navigation\n"
        "\n"
        " 900 release SOUTH\n"
        "600 press SOUTH\n"
        "  # indented comment\n"
        "bogus line here\n"
        "700 press POWER\n"
        "800 press NOPE\n"
        "750 press DPAD_RIGHT # trailing comment\n"
        "950 press EAST\r\n";

    CHECK(shell_input_script_parse_text(&sc, script, "test.txt",
                                        err, sizeof(err)) == 4,
          "parses four valid events");
    CHECK(sc.loaded, "parser marks script loaded");
    CHECK(sc.count == 4, "count matches parsed events");
    CHECK(sc.dropped == 3, "three bad lines counted as dropped");
    CHECK(strstr(err, "test.txt:6") != NULL, "first error reports source:line");
    CHECK(sc.events[0].at_ms == 600 && sc.events[0].press &&
          sc.events[0].button == PLAYOS_BUTTON_SOUTH,
          "first event sorted to 600 press SOUTH");
    CHECK(sc.events[1].at_ms == 750 && sc.events[1].button == PLAYOS_BUTTON_DPAD_RIGHT,
          "second event is 750 DPAD_RIGHT");
    CHECK(sc.events[2].at_ms == 900 && !sc.events[2].press,
          "third event is 900 release");
    CHECK(sc.events[3].at_ms == 950 && sc.events[3].button == PLAYOS_BUTTON_EAST,
          "fourth event is 950 EAST");

    shell_input_script_reset(&sc);
    CHECK(!sc.loaded && sc.count == 0 && sc.next == 0, "reset clears state");
}

static void
test_parse_file(void)
{
    struct shell_input_script sc;
    char err[128];
    const char *path = "/tmp/playos-test-input-script.txt";
    FILE *f = fopen(path, "w");

    CHECK(f != NULL, "create temp script");
    if (f) {
        fputs("100 press SOUTH\n\n200 release SOUTH\n", f);
        fclose(f);
    }
    CHECK(shell_input_script_parse(&sc, path, err, sizeof(err)) == 2,
          "parses file events");
    CHECK(shell_input_script_parse(&sc, "/nonexistent/script.txt",
                                   err, sizeof(err)) < 0,
          "missing file fails");
    CHECK(!sc.loaded, "failed parse does not mark loaded");
    remove(path);
}

static void
test_due_and_timing(void)
{
    struct shell_input_script sc;
    struct shell_input_script_event evs[4];
    char err[64];
    int n;

    shell_input_script_parse_text(&sc,
        "100 press SOUTH\n"
        "100 release SOUTH\n"
        "400 press DPAD_RIGHT\n"
        "400 release DPAD_RIGHT\n",
        "t", err, sizeof(err));
    CHECK(sc.count == 4, "four timed events");

    CHECK(shell_input_script_wait_ms(&sc, 0) == 0,
          "wait_ms asks to start when not started");
    n = shell_input_script_due(&sc, 1000, evs, 4);
    CHECK(n == 0, "nothing due at origin");
    CHECK(sc.started && sc.origin_ms == 1000, "origin captured on first poll");
    CHECK(shell_input_script_wait_ms(&sc, 1050) == 50, "wait_ms to 1100");
    CHECK(shell_input_script_wait_ms(&sc, 1099) == 1, "wait_ms counts down");
    CHECK(shell_input_script_wait_ms(&sc, 1100) == 0, "wait_ms zero when due");

    n = shell_input_script_due(&sc, 1099, evs, 4);
    CHECK(n == 0, "not due one ms early");
    n = shell_input_script_due(&sc, 1100, evs, 4);
    CHECK(n == 2, "both events at 100ms fire together");
    CHECK(evs[0].press && !evs[1].press,
          "simultaneous press/release keep file order");
    CHECK(shell_input_script_wait_ms(&sc, 1100) == 300,
          "wait_ms to the 400ms pair");

    n = shell_input_script_due(&sc, 1400, evs, 1);
    CHECK(n == 1 && evs[0].button == PLAYOS_BUTTON_DPAD_RIGHT,
          "bounded due emits one event");
    CHECK(!shell_input_script_complete(&sc), "one event still pending");
    n = shell_input_script_due(&sc, 1400, evs, 4);
    CHECK(n == 1 && !evs[0].press, "remaining event fires");
    CHECK(shell_input_script_complete(&sc), "script complete");
    CHECK(shell_input_script_wait_ms(&sc, 2000) == -1,
          "no wait after final event");
    CHECK(shell_input_script_due(&sc, 9999, evs, 4) == 0,
          "nothing fires after completion");

    /* Screenshot gating: last event at 400ms + settle 300ms. */
    CHECK(!shell_input_script_screenshot_ready(&sc, 1699),
          "screenshot waits for settle window");
    CHECK(shell_input_script_screenshot_ready(&sc, 1700),
          "screenshot ready at last event + settle");
}

static void
test_screenshot_gating(void)
{
    struct shell_input_script sc;
    char err[32];

    shell_input_script_reset(&sc);
    CHECK(shell_input_script_screenshot_ready(&sc, 0),
          "no script -> screenshot immediate");
    CHECK(!shell_input_script_complete(&sc), "empty state not complete");

    shell_input_script_parse_text(&sc, "100 press SOUTH\n", "t", err, sizeof(err));
    CHECK(!shell_input_script_screenshot_ready(&sc, 100),
          "active pristine script is not screenshot-ready before start");
    {
        struct shell_input_script_event ev = {0};

        (void)shell_input_script_due(&sc, 0, &ev, 1);
        CHECK(!shell_input_script_screenshot_ready(&sc, 50),
              "script in progress blocks screenshot");
        CHECK(shell_input_script_due(&sc, 100, &ev, 1) == 1, "event fires at 100");
    }
    CHECK(!shell_input_script_screenshot_ready(&sc, 399),
          "settle window still pending");
    CHECK(shell_input_script_screenshot_ready(&sc, 400),
          "screenshot ready after events + settle");

    shell_input_script_reset(&sc);
    shell_input_script_parse_text(&sc, "# no events\n", "t", err, sizeof(err));
    CHECK(sc.loaded && sc.count == 0, "comment-only script still loads");
    CHECK(!shell_input_script_screenshot_ready(&sc, 0),
          "empty loaded script waits for origin");
    (void)shell_input_script_due(&sc, 10, (struct shell_input_script_event[1]){0}, 1);
    CHECK(shell_input_script_screenshot_ready(&sc, 310),
          "empty loaded script ready after settle");
}

static void
test_overflow(void)
{
    struct shell_input_script sc;
    char text[8192];
    size_t used = 0;
    char err[64];
    int i;

    for (i = 0; i < SHELL_INPUT_SCRIPT_MAX + 5; i++) {
        int n = snprintf(text + used, sizeof(text) - used,
                         "%d press SOUTH\n", i);
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    CHECK(shell_input_script_parse_text(&sc, text, "big", err, sizeof(err)) ==
          SHELL_INPUT_SCRIPT_MAX, "event array capped at max");
    CHECK(sc.dropped == 5, "overflow events counted as dropped");
}

int
main(void)
{
    test_tokens();
    test_parse_text();
    test_parse_file();
    test_due_and_timing();
    test_screenshot_gating();
    test_overflow();

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("input_script: all checks passed\n");
    return 0;
}

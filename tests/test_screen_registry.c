/**
 * test_screen_registry.c — P2-S4 host tests for the pure screen registry metadata
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

struct test_meta {
    enum playos_screen id;
    const char *name;
    int topbar_section;
    const char *enter;
    const char *update;
    const char *draw;
    const char *hud_owns;
    const char *busy;
};

struct test_alias {
    const char *name;
    enum playos_screen id;
};

#define SHELL_SCREEN(id, name, topbar, enter, update, draw, hud, busy) \
    { id, name, topbar, #enter, #update, #draw, #hud, #busy },
#define SHELL_SCREEN_ALIAS(alias, id)

static const struct test_meta k_meta[] = {
#include "shell_screens.def"
};

#undef SHELL_SCREEN
#undef SHELL_SCREEN_ALIAS

#define SHELL_SCREEN(id, name, topbar, enter, update, draw, hud, busy)
#define SHELL_SCREEN_ALIAS(alias, id) { alias, id },

static const struct test_alias k_aliases[] = {
#include "shell_screens.def"
};

#undef SHELL_SCREEN
#undef SHELL_SCREEN_ALIAS

static const struct test_meta *
meta_for(enum playos_screen id)
{
    size_t i;

    for (i = 0; i < sizeof(k_meta) / sizeof(k_meta[0]); i++) {
        if (k_meta[i].id == id)
            return &k_meta[i];
    }
    return NULL;
}

int
main(void)
{
    size_t n = sizeof(k_meta) / sizeof(k_meta[0]);
    size_t na = sizeof(k_aliases) / sizeof(k_aliases[0]);
    size_t i, j;

    CHECK(n == (size_t)SCREEN_COUNT, "one SHELL_SCREEN row per enum screen");
    for (i = 0; i < n; i++) {
        CHECK((int)k_meta[i].id == (int)i, "rows follow enum order");
        CHECK(k_meta[i].name && k_meta[i].name[0], "row has a name");
        CHECK(k_meta[i].topbar_section >= -1 &&
              k_meta[i].topbar_section <= 4, "topbar section in range");
        CHECK(strcmp(k_meta[i].enter, "NULL") != 0, "row has enter handler");
        CHECK(strcmp(k_meta[i].update, "NULL") != 0, "row has update handler");
        CHECK(strcmp(k_meta[i].draw, "NULL") != 0, "row has draw handler");
    }

    /* Names must be unique; aliases must be unique and not shadow names. */
    for (i = 0; i < n; i++) {
        for (j = i + 1; j < n; j++) {
            CHECK(strcmp(k_meta[i].name, k_meta[j].name) != 0,
                  "screen names are unique");
        }
    }
    for (i = 0; i < na; i++) {
        CHECK(k_aliases[i].name && k_aliases[i].name[0],
              "alias has a name");
        CHECK((int)k_aliases[i].id >= 0 &&
              (int)k_aliases[i].id < (int)SCREEN_COUNT,
              "alias targets a valid screen");
        for (j = i + 1; j < na; j++) {
            CHECK(strcmp(k_aliases[i].name, k_aliases[j].name) != 0,
                  "aliases are unique");
        }
        for (j = 0; j < n; j++) {
            CHECK(strcmp(k_aliases[i].name, k_meta[j].name) != 0,
                  "alias does not shadow a canonical name");
        }
    }

    /* Topbar section values match the previous topbar_section_for_screen(). */
    CHECK(meta_for(SCREEN_MEDIA)->topbar_section == 1, "media topbar 1");
    CHECK(meta_for(SCREEN_NETWORK)->topbar_section == 2, "network topbar 2");
    CHECK(meta_for(SCREEN_PROFILE)->topbar_section == 3, "profile topbar 3");
    CHECK(meta_for(SCREEN_SETTINGS)->topbar_section == 4, "settings topbar 4");
    CHECK(meta_for(SCREEN_SYSTEM)->topbar_section == -1, "system topbar -1");
    CHECK(meta_for(SCREEN_HOME)->topbar_section == 0, "home topbar 0");

    /* HUD ownership: exactly the 16 screens with a hook; the rest are NULL. */
    {
        static const enum playos_screen k_hud[] = {
            SCREEN_HOME, SCREEN_LIBRARY, SCREEN_NETWORK, SCREEN_SYSTEM,
            SCREEN_SETTINGS, SCREEN_STORE, SCREEN_STORE_DETAIL,
            SCREEN_STORE_SOURCES, SCREEN_STORE_DOWNLOADS, SCREEN_PROFILE,
            SCREEN_MEDIA, SCREEN_ACCOUNT, SCREEN_ACCOUNT_REGISTER,
            SCREEN_TROPHIES, SCREEN_LEADERBOARD, SCREEN_DEVELOPER
        };
        int hud_count = 0;

        for (i = 0; i < n; i++) {
            int expect_hud = 0;
            for (j = 0; j < sizeof(k_hud) / sizeof(k_hud[0]); j++) {
                if (k_meta[i].id == k_hud[j])
                    expect_hud = 1;
            }
            if (expect_hud) {
                CHECK(strcmp(k_meta[i].hud_owns, "NULL") != 0,
                      "expected hud_owns handler");
                hud_count++;
            } else {
                CHECK(strcmp(k_meta[i].hud_owns, "NULL") == 0,
                      "unexpected hud_owns handler");
            }
        }
        CHECK(hud_count == 16, "sixteen hud_owns rows");
    }

    /* Busy / full-rate predicates: Home/Media/Users/Trophies/Leaderboard/
     * Settings; every other screen is NULL (store busy stays global). */
    {
        static const enum playos_screen k_busy[] = {
            SCREEN_HOME, SCREEN_MEDIA, SCREEN_USERS, SCREEN_TROPHIES,
            SCREEN_LEADERBOARD, SCREEN_SETTINGS
        };
        int busy_count = 0;

        for (i = 0; i < n; i++) {
            int expect_busy = 0;
            for (j = 0; j < sizeof(k_busy) / sizeof(k_busy[0]); j++) {
                if (k_meta[i].id == k_busy[j])
                    expect_busy = 1;
            }
            if (expect_busy) {
                CHECK(strcmp(k_meta[i].busy, "NULL") != 0,
                      "expected busy handler");
                busy_count++;
            } else {
                CHECK(strcmp(k_meta[i].busy, "NULL") == 0,
                      "unexpected busy handler");
            }
        }
        CHECK(busy_count == 6, "six busy rows");
    }

    if (failures) {
        fprintf(stderr, "test_screen_registry: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_screen_registry: all checks passed\n");
    return 0;
}

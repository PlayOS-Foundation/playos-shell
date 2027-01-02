/* SPDX-License-Identifier: MIT */
/* test_store_icons.c — S121 Store icon key/fallback model tests */
#include "store_icon_model.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    char key[STORE_ICON_KEY_MAX];

    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one", "1.2.3") == 0,
          "valid key");
    CHECK(strcmp(key, "official/com.example.one/1.2.3") == 0, "key layout");
    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one", "1.2.3+b1") == 0,
          "build metadata version key");
    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one", "1.2.3") == 0,
          "valid key repeat");
    CHECK(store_icon_model_key(key, 8, "official", "com.example.one",
                               "1.2.3") == -1, "short key buffer");
    CHECK(store_icon_model_key(key, sizeof(key), "../bad",
                               "com.example.one", "1.2.3") == -1,
          "unsafe store id");
    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one", "../bad") == -1,
          "unsafe version");
    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one",
                               "12345678901234567890123456789012") == -1,
          "too-long version");
    CHECK(store_icon_model_key(key, sizeof(key), "official",
                               "com.example.one", "1..2") == -1,
          "dotdot version");

    CHECK(store_icon_model_choose(1, 1) == STORE_ICON_CACHED,
          "cached icon wins");
    CHECK(store_icon_model_choose(0, 1) == STORE_ICON_INSTALLED,
          "installed fallback");
    CHECK(store_icon_model_choose(0, 0) == STORE_ICON_LUCIDE,
          "lucide fallback");

    if (failures) {
        fprintf(stderr, "test_store_icons: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_store_icons: OK\n");
    return 0;
}

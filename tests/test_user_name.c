/**
 * test_user_name.c — P3-S1 host tests for pure profile name helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "user_name.h"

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
    char out[65];
    char max_name[34];

    user_name_trim("  Alice \t\r\n", out, sizeof(out));
    CHECK(strcmp(out, "Alice") == 0, "trims leading/trailing whitespace");
    user_name_trim("a b", out, sizeof(out));
    CHECK(strcmp(out, "a b") == 0, "keeps internal spaces");
    user_name_trim("abcdef", out, 4);
    CHECK(strcmp(out, "abc") == 0, "truncates to buffer");
    user_name_trim(NULL, out, sizeof(out));
    CHECK(out[0] == '\0', "NULL input -> empty");
    user_name_trim("x", NULL, 0);

    CHECK(user_name_valid("Alice"), "valid simple name");
    CHECK(user_name_valid("a b"), "internal space allowed");
    CHECK(user_name_valid("\xc3\x89t\xc3\xa9"), "UTF-8 bytes allowed");
    memset(max_name, 'a', 32);
    max_name[32] = '\0';
    CHECK(user_name_valid(max_name), "32 bytes valid");
    memset(max_name, 'a', 33);
    max_name[33] = '\0';
    CHECK(!user_name_valid(max_name), "33 bytes rejected");
    CHECK(!user_name_valid(""), "empty rejected");
    CHECK(!user_name_valid(NULL), "NULL rejected");
    CHECK(!user_name_valid("bad\x01name"), "control char rejected");
    CHECK(!user_name_valid("bad\x7fname"), "DEL char rejected");

    if (failures) {
        fprintf(stderr, "test_user_name: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_user_name: all checks passed\n");
    return 0;
}

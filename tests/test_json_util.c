/**
 * test_json_util.c — Sprint 70 host tests for the tolerant JSON readers
 *
 * SPDX-License-Identifier: MIT
 */

#include "json_util.h"

#include <limits.h>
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
    const char *obj =
        "{\n"
        "  \"id\" : \"alpha\",\n"
        "  \"space\" : \" spaced \" ,\n"
        "  \"esc\" : \"a\\\"b\\\\c\\nd\\te\\rf\",\n"
        "  \"num\" : -42,\n"
        "  \"big\" : 1234567890123,\n"
        "  \"yes\" : true,\n"
        "  \"no\" : false,\n"
        "  \"nested\" : {\"id\":\"inside\",\"v\":1},\n"
        "  \"list\" : [ {\"id\":\"one\"}, {\"id\":\"two\",\"x\":[1,2]}, 3 ],\n"
        "  \"strs\" : [\"first\", \"sec\\\"ond\", \"third\"]\n"
        "}";
    char buf[64];
    int i = 0;
    long long ll = 0;

    CHECK(json_util_get_string(obj, "id", buf, sizeof(buf)) == 1 &&
          strcmp(buf, "alpha") == 0, "plain string with spaces around colon");
    CHECK(json_util_get_string(obj, "space", buf, sizeof(buf)) == 1 &&
          strcmp(buf, " spaced ") == 0, "string preserves inner spaces");
    CHECK(json_util_get_string(obj, "esc", buf, sizeof(buf)) == 1 &&
          strcmp(buf, "a\"b\\c\nd\te\rf") == 0, "escapes decoded");
    CHECK(json_util_get_string(obj, "nested", buf, sizeof(buf)) == 0,
          "object is not a string");
    CHECK(json_util_get_string(obj, "missing", buf, sizeof(buf)) == 0 &&
          buf[0] == '\0', "missing key yields empty");
    CHECK(json_util_get_int(obj, "num", &i) == 1 && i == -42, "negative int");
    CHECK(json_util_get_int(obj, "big", &i) == 0, "int overflow rejected");
    CHECK(json_util_get_ll(obj, "big", &ll) == 1 && ll == 1234567890123LL,
          "long long");
    CHECK(json_util_get_bool(obj, "yes", &i) == 1 && i == 1, "bool true");
    CHECK(json_util_get_bool(obj, "no", &i) == 1 && i == 0, "bool false");
    CHECK(json_util_get_bool(obj, "id", &i) == 0, "string is not bool");
    CHECK(json_util_get_bool(obj, "num", &i) == 0, "number is not bool");

    CHECK(json_util_get_string(obj, "id", buf, 4) == 1 &&
          strcmp(buf, "alp") == 0, "string truncates with NUL");
    CHECK(json_util_get_string(obj, "id", NULL, 0) == 0, "null output");
    CHECK(json_util_get_string(obj, "id", buf, 0) == 0, "zero size");
    CHECK(json_util_get_string(NULL, "id", buf, sizeof(buf)) == 0,
          "null json");
    CHECK(json_util_get_int(obj, "id", &i) == 0, "string is not int");
    CHECK(json_util_get_int(obj, "missing", &i) == 0, "missing int");
    CHECK(json_util_get_int(obj, "num", NULL) == 0, "null int out");

    /* Nested objects and quoted delimiters do not confuse top-level lookup. */
    {
        const char *s = "{\"text\":\"{\\\"id\\\":\\\"fake\\\"}\",\"id\":\"real\"}";
        CHECK(json_util_get_string(s, "id", buf, sizeof(buf)) == 1 &&
              strcmp(buf, "real") == 0,
              "key inside string/nested ignored for top-level lookup");
    }
    {
        const char *s = "{\"id\":\"first\",\"id\":\"second\"}";
        CHECK(json_util_get_string(s, "id", buf, sizeof(buf)) == 1 &&
              strcmp(buf, "first") == 0, "first occurrence wins");
    }

    /* Object extraction (nested braces + quoted braces). */
    CHECK(json_util_get_object(obj, "nested", buf, sizeof(buf)) == 1 &&
          strcmp(buf, "{\"id\":\"inside\",\"v\":1}") == 0, "nested object text");
    {
        const char *s = "{\"o\":{\"a\":\"}\",\"b\":{\"c\":2}}}";
        CHECK(json_util_get_object(s, "o", buf, sizeof(buf)) == 1 &&
              strcmp(buf, "{\"a\":\"}\",\"b\":{\"c\":2}}") == 0,
              "braces inside strings/nested");
    }
    CHECK(json_util_get_object(obj, "nested", buf, 4) == 0,
          "object too large for buffer");
    CHECK(json_util_get_object(obj, "id", buf, sizeof(buf)) == 0,
          "string is not object");

    /* Array objects and strings. */
    CHECK(json_util_get_array_object(obj, "list", 0, buf, sizeof(buf)) == 1 &&
          strcmp(buf, "{\"id\":\"one\"}") == 0, "array object 0");
    CHECK(json_util_get_array_object(obj, "list", 1, buf, sizeof(buf)) == 1 &&
          strcmp(buf, "{\"id\":\"two\",\"x\":[1,2]}") == 0,
          "array object 1 with nested array");
    CHECK(json_util_get_array_object(obj, "list", 2, buf, sizeof(buf)) == 0,
          "non-object element rejected");
    CHECK(json_util_get_array_object(obj, "list", 3, buf, sizeof(buf)) == 0,
          "past end returns 0");
    CHECK(json_util_get_array_string(obj, "strs", 0, buf, sizeof(buf)) == 1 &&
          strcmp(buf, "first") == 0, "array string 0");
    CHECK(json_util_get_array_string(obj, "strs", 1, buf, sizeof(buf)) == 1 &&
          strcmp(buf, "sec\"ond") == 0, "array string escapes");
    CHECK(json_util_get_array_string(obj, "strs", 3, buf, sizeof(buf)) == 0,
          "array string past end");
    CHECK(json_util_get_array_object(obj, "missing", 0, buf, sizeof(buf)) == 0,
          "missing array");
    CHECK(json_util_get_array_object(obj, "nested", 0, buf, sizeof(buf)) == 0,
          "object is not array");
    {
        const char *s = "{\"a\":[{\"k\":1}, ]}";
        CHECK(json_util_get_array_object(s, "a", 1, buf, sizeof(buf)) == 0,
              "trailing comma malformed stops");
    }

    /* Malformed/truncated input never crashes or matches. */
    {
        const char *bad1 = "{\"id\":\"unterminated}";
        const char *bad2 = "{\"id\" \"x\"}";
        const char *bad3 = "not json";
        CHECK(json_util_get_string(bad1, "id", buf, sizeof(buf)) == 0,
              "unterminated string");
        CHECK(json_util_get_string(bad2, "id", buf, sizeof(buf)) == 0,
              "missing colon");
        CHECK(json_util_get_string(bad3, "id", buf, sizeof(buf)) == 0,
              "not json");
    }
    {
        const char *s = "{\"a\":1,\"b\":true}";
        CHECK(json_util_get_int(s, "a", &i) == 1 && i == 1, "simple object");
        CHECK(json_util_get_bool(s, "b", &i) == 1 && i == 1, "trailing bool");
    }

    if (failures == 0)
        printf("test_json_util: all checks passed\n");
    return failures ? 1 : 0;
}

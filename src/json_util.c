/**
 * json_util.c — bounded tolerant JSON field/object/array readers (Sprint 70)
 *
 * SPDX-License-Identifier: MIT
 */

#include "json_util.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define JSON_MAX_DEPTH 32

static const char *
json_skip_ws(const char *p)
{
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static int
json_is_delim(char c)
{
    return c == '\0' || c == ',' || c == '}' || c == ']' ||
           c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Advance past a quoted string, ignoring escaped quotes. Returns pointer after
 * the closing quote, or NULL if unterminated/malformed. */
static const char *
json_skip_string(const char *p)
{
    if (!p || *p != '"')
        return NULL;
    p++;
    while (*p) {
        if (*p == '\\') {
            p++;
            if (!*p)
                return NULL;
            p++;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return NULL;
}

static const char *
json_skip_value(const char *p, int depth);

static const char *
json_skip_composite(const char *p, int depth)
{
    char open = *p;
    char close = (open == '{') ? '}' : ']';
    int d = 0;

    if (depth > JSON_MAX_DEPTH)
        return NULL;
    while (*p) {
        if (*p == '"') {
            p = json_skip_string(p);
            if (!p)
                return NULL;
            continue;
        }
        if (*p == open) {
            d++;
        } else if (*p == close) {
            d--;
            if (d == 0)
                return p + 1;
        } else if (*p == '{' || *p == '[') {
            p = json_skip_composite(p, depth + 1);
            if (!p)
                return NULL;
            continue;
        }
        p++;
    }
    return NULL;
}

static const char *
json_skip_value(const char *p, int depth)
{
    p = json_skip_ws(p);
    if (!p || !*p)
        return NULL;
    if (depth > JSON_MAX_DEPTH)
        return NULL;
    if (*p == '"')
        return json_skip_string(p);
    if (*p == '{' || *p == '[')
        return json_skip_composite(p, depth);
    {
        const char *start = p;
        while (*p && !json_is_delim(*p))
            p++;
        if (p == start)
            return NULL;
    }
    return p;
}

/* Decode a JSON string into out (truncating safely); returns pointer after
 * closing quote or NULL on malformed. out may be NULL with outsz 0 to skip. */
static const char *
json_copy_string(const char *p, char *out, size_t outsz, size_t *written)
{
    size_t o = 0;

    if (!p || *p != '"')
        return NULL;
    p++;
    while (*p) {
        char c;
        if (*p == '\\') {
            p++;
            if (!*p)
                return NULL;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            default: c = *p; break;
            }
            p++;
        } else if (*p == '"') {
            break;
        } else {
            c = *p++;
        }
        if (out && outsz > 0 && o + 1 < outsz)
            out[o++] = c;
        else
            o++; /* count decoded length for callers that need it */
    }
    if (*p != '"')
        return NULL;
    if (out && outsz > 0)
        out[o < outsz ? o : outsz - 1] = '\0';
    if (written)
        *written = o;
    return p + 1;
}

/* Compare a quoted key to key, advancing *pp past the closing quote. */
static int
json_match_key(const char **pp, const char *key)
{
    const char *p = *pp;
    const char *k = key;
    int match = 1;

    if (!p || *p != '"')
        return -1;
    p++;
    while (*p && *p != '"') {
        char c;
        if (*p == '\\') {
            p++;
            if (!*p)
                return -1;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            default: c = *p; break;
            }
            p++;
        } else {
            c = *p++;
        }
        if (match) {
            if (!k || *k == '\0' || c != *k)
                match = 0;
            else
                k++;
        }
    }
    if (*p != '"')
        return -1;
    if (match && (!k || *k != '\0'))
        match = 0;
    *pp = p + 1;
    return match;
}

/* Return pointer to the value of a top-level member key in json (which may be
 * an object text or an object body). NULL if absent/malformed. */
static const char *
json_find_value(const char *json, const char *key)
{
    const char *p;
    int body_mode = 0;

    if (!json || !key || !key[0])
        return NULL;
    p = json_skip_ws(json);
    if (!p)
        return NULL;
    if (*p == '{') {
        p++;
    } else {
        body_mode = 1;
    }

    for (;;) {
        int m;
        p = json_skip_ws(p);
        if (!p || !*p)
            return NULL;
        if (*p == '}') {
            if (body_mode)
                return NULL;
            return NULL;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"')
            return NULL;
        m = json_match_key(&p, key);
        if (m < 0)
            return NULL;
        p = json_skip_ws(p);
        if (!p || *p != ':')
            return NULL;
        p = json_skip_ws(p + 1);
        if (!p)
            return NULL;
        if (m == 1)
            return p;
        p = json_skip_value(p, 0);
        if (!p)
            return NULL;
        p = json_skip_ws(p);
        if (!p)
            return NULL;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == '}') {
            if (body_mode)
                return NULL;
            return NULL;
        }
        if (!*p)
            return NULL;
        /* Tolerate trailing junk by stopping. */
        return NULL;
    }
}

int
json_util_get_string(const char *json, const char *key,
                     char *out, size_t outsz)
{
    const char *p;

    if (!out || outsz == 0)
        return 0;
    out[0] = '\0';
    p = json_find_value(json, key);
    if (!p)
        return 0;
    return json_copy_string(p, out, outsz, NULL) != NULL ? 1 : 0;
}

int
json_util_get_int(const char *json, const char *key, int *out)
{
    const char *p;
    char *end = NULL;
    long v;

    if (!out)
        return 0;
    p = json_find_value(json, key);
    if (!p)
        return 0;
    p = json_skip_ws(p);
    if (!p || !(*p == '-' || (*p >= '0' && *p <= '9')))
        return 0;
    errno = 0;
    v = strtol(p, &end, 10);
    if (errno == ERANGE || end == p)
        return 0;
    if (v < INT_MIN || v > INT_MAX)
        return 0;
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
        end++;
    if (end && !json_is_delim(*end))
        return 0;
    *out = (int)v;
    return 1;
}

int
json_util_get_ll(const char *json, const char *key, long long *out)
{
    const char *p;
    char *end = NULL;
    long long v;

    if (!out)
        return 0;
    p = json_find_value(json, key);
    if (!p)
        return 0;
    p = json_skip_ws(p);
    if (!p || !(*p == '-' || (*p >= '0' && *p <= '9')))
        return 0;
    errno = 0;
    v = strtoll(p, &end, 10);
    if (errno == ERANGE || end == p)
        return 0;
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
        end++;
    if (end && !json_is_delim(*end))
        return 0;
    *out = v;
    return 1;
}

int
json_util_get_bool(const char *json, const char *key, int *out)
{
    const char *p;

    if (!out)
        return 0;
    p = json_find_value(json, key);
    if (!p)
        return 0;
    p = json_skip_ws(p);
    if (!p)
        return 0;
    if (strncmp(p, "true", 4) == 0 && json_is_delim(p[4])) {
        *out = 1;
        return 1;
    }
    if (strncmp(p, "false", 5) == 0 && json_is_delim(p[5])) {
        *out = 0;
        return 1;
    }
    return 0;
}

int
json_util_get_object(const char *json, const char *key,
                     char *out, size_t outsz)
{
    const char *p;
    const char *end;

    if (!out || outsz == 0)
        return 0;
    out[0] = '\0';
    p = json_find_value(json, key);
    if (!p)
        return 0;
    p = json_skip_ws(p);
    if (!p || *p != '{')
        return 0;
    end = json_skip_composite(p, 0);
    if (!end)
        return 0;
    if ((size_t)(end - p) >= outsz)
        return 0;
    memcpy(out, p, (size_t)(end - p));
    out[end - p] = '\0';
    return 1;
}

/* Locate the array value for key and return pointer after '['. */
static const char *
json_array_start(const char *json, const char *key)
{
    const char *p = json_find_value(json, key);
    if (!p)
        return NULL;
    p = json_skip_ws(p);
    if (!p || *p != '[')
        return NULL;
    return p + 1;
}

static const char *
json_array_skip_to(const char *p, int index, int *is_end)
{
    int i = 0;

    *is_end = 0;
    for (;;) {
        p = json_skip_ws(p);
        if (!p || !*p)
            return NULL;
        if (*p == ']') {
            *is_end = 1;
            return NULL;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        if (i == index)
            return p;
        p = json_skip_value(p, 0);
        if (!p)
            return NULL;
        i++;
        p = json_skip_ws(p);
        if (*p == ',')
            p++;
        else if (*p == ']')
            return NULL;
        else if (*p != '\0')
            return NULL;
    }
}

int
json_util_get_array_object(const char *json, const char *key, int index,
                           char *out, size_t outsz)
{
    const char *p;
    const char *end;
    int at_end = 0;

    if (!out || outsz == 0 || index < 0)
        return 0;
    out[0] = '\0';
    p = json_array_start(json, key);
    if (!p)
        return 0;
    p = json_array_skip_to(p, index, &at_end);
    if (!p || at_end || *p != '{')
        return 0;
    end = json_skip_composite(p, 0);
    if (!end)
        return 0;
    if ((size_t)(end - p) >= outsz)
        return 0;
    memcpy(out, p, (size_t)(end - p));
    out[end - p] = '\0';
    return 1;
}

int
json_util_get_array_string(const char *json, const char *key, int index,
                           char *out, size_t outsz)
{
    const char *p;
    int at_end = 0;

    if (!out || outsz == 0 || index < 0)
        return 0;
    out[0] = '\0';
    p = json_array_start(json, key);
    if (!p)
        return 0;
    p = json_array_skip_to(p, index, &at_end);
    if (!p || at_end || *p != '"')
        return 0;
    return json_copy_string(p, out, outsz, NULL) != NULL ? 1 : 0;
}

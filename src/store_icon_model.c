/**
 * store_icon_model.c — pure Store icon cache keys and fallback rules (S121).
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_icon_model.h"

#include <stdio.h>
#include <string.h>

static int
id_ok(const char *s, size_t max_chars)
{
    size_t i, n;

    if (!s)
        return 0;
    n = strlen(s);
    if (n == 0 || n > max_chars || strstr(s, ".."))
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') ||
                 (i > 0 && (c == '.' || c == '_' || c == '-'));
        if (!ok)
            return 0;
    }
    return 1;
}

static int
version_ok(const char *v)
{
    size_t i, n;

    if (!v)
        return 0;
    n = strlen(v);
    if (n == 0 || n > 31 || strstr(v, ".."))
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)v[i];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') ||
                 (i > 0 && (c == '.' || c == '_' || c == '+' || c == '-'));
        if (!ok)
            return 0;
    }
    return 1;
}

int
store_icon_model_key(char *out, size_t out_sz, const char *store_id,
                     const char *app_id, const char *version)
{
    int n;

    if (!out || out_sz == 0)
        return -1;
    out[0] = '\0';
    if (!id_ok(store_id, 63) || !id_ok(app_id, 127) ||
        !version_ok(version))
        return -1;
    n = snprintf(out, out_sz, "%s/%s/%s", store_id, app_id, version);
    if (n < 0 || (size_t)n >= out_sz)
        return -1;
    return 0;
}

int
store_icon_model_choose(int cached_ok, int installed_ok)
{
    if (cached_ok)
        return STORE_ICON_CACHED;
    if (installed_ok)
        return STORE_ICON_INSTALLED;
    return STORE_ICON_LUCIDE;
}

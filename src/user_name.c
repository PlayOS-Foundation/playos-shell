/**
 * user_name.c — pure profile display-name validation and trimming (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "user_name.h"

#include <string.h>

void
user_name_trim(const char *in, char *out, size_t out_sz)
{
    const char *s = in ? in : "";
    const char *e;
    size_t n;

    if (!out || out_sz == 0)
        return;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' ||
                     e[-1] == '\r' || e[-1] == '\n'))
        e--;
    n = (size_t)(e - s);
    if (n >= out_sz)
        n = out_sz - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

bool
user_name_valid(const char *name)
{
    size_t len;
    size_t i;

    if (!name)
        return false;
    len = strlen(name);
    if (len == 0 || len > 32)
        return false;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7f)
            return false;
    }
    return true;
}

/**
 * json_util.h — bounded tolerant JSON field/object/array readers (Sprint 70)
 *
 * No DOM, no allocation. All return 1 on success and 0 when the key/element is
 * absent, malformed, out of range, or output does not fit.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_JSON_UTIL_H
#define PLAYOS_JSON_UTIL_H

#include <stddef.h>

int json_util_get_string(const char *json, const char *key,
                         char *out, size_t outsz);
int json_util_get_int(const char *json, const char *key, int *out);
int json_util_get_ll(const char *json, const char *key, long long *out);
int json_util_get_bool(const char *json, const char *key, int *out);
int json_util_get_object(const char *json, const char *key,
                         char *out, size_t outsz);
int json_util_get_array_object(const char *json, const char *key, int index,
                               char *out, size_t outsz);
int json_util_get_array_string(const char *json, const char *key, int index,
                               char *out, size_t outsz);

#endif /* PLAYOS_JSON_UTIL_H */

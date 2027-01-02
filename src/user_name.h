/**
 * user_name.h — pure profile display-name validation and trimming (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_USER_NAME_H
#define PLAYOS_USER_NAME_H

#include <stdbool.h>
#include <stddef.h>

void user_name_trim(const char *in, char *out, size_t out_sz);
bool user_name_valid(const char *name);

#endif /* PLAYOS_USER_NAME_H */

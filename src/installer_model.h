/**
 * installer_model.h — pure installer disk selection and label rules (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_INSTALLER_MODEL_H
#define PLAYOS_INSTALLER_MODEL_H

#include <stddef.h>

int installer_model_is_virtual(const char *name);
void installer_model_base_name(const char *dev, char *out, size_t out_sz);
int installer_model_boot_disk(const char *mounts_text, char *out, size_t out_sz);
int installer_model_disk_eligible(const char *name, const char *boot_disk,
                                  const char *removable_text);
void installer_model_label(const char *model, unsigned long long sectors,
                           char *out, size_t out_sz);

#endif /* PLAYOS_INSTALLER_MODEL_H */

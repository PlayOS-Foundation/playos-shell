/**
 * system_model.h — pure System/Power item labels and values (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SYSTEM_MODEL_H
#define PLAYOS_SYSTEM_MODEL_H

#include <stdbool.h>
#include <stddef.h>

#include "update_flow.h"

struct system_item_inputs {
    bool developer_available;
    bool session_mode;
    enum shell_update_phase update_phase;
    const char *update_version;
    int update_percent;
    const char *update_error;
    bool update_applied;
    bool update_bundle_scanning;
    bool update_bundle_found;
    bool install_payload_checking;
    bool install_payload_present;
    bool screenshot_enabled;
    bool account_linked;
    bool account_reauth;
    const char *account_name;
    bool profile_signed_in;
    const char *profile_name;
    int battery_percent;
};

int system_item_count(bool developer_available);
const char *system_item_label(int item, bool developer_available);
void system_item_value(const struct system_item_inputs *in, int item,
                       char *out, size_t outsz);
int system_power_item_count(void);
const char *system_power_item_label(int item);
void system_power_item_value(int battery_percent, int item, char *out,
                             size_t outsz);

#endif /* PLAYOS_SYSTEM_MODEL_H */

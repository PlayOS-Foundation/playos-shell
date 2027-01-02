/**
 * system_model.c — pure System/Power item labels and values (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "system_model.h"

#include <stdio.h>

static const char *const k_system_labels[11] = {
    "Check for Update", "Apply Update", "Restart to Apply",
    "Install PlayOS", "Screenshot", "About",
    "Date & Time", "Trophies", "Account", "Switch User", "Log Out"
};

static const char *const k_power_labels[3] = {
    "Sleep", "Restart", "Power Off"
};

int
system_item_count(bool developer_available)
{
    return 11 + (developer_available ? 1 : 0);
}

const char *
system_item_label(int item, bool developer_available)
{
    if (item < 0 || item >= system_item_count(developer_available))
        return "";
    if (item == 11)
        return "Developer";
    return k_system_labels[item];
}

void
system_item_value(const struct system_item_inputs *in, int item,
                  char *out, size_t outsz)
{
    const char *version;
    const char *error;
    const char *account_name;
    const char *profile_name;

    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (!in || item < 0 || item >= system_item_count(in->developer_available))
        return;
    version = in->update_version ? in->update_version : "";
    error = in->update_error ? in->update_error : "";
    account_name = in->account_name ? in->account_name : "";
    profile_name = in->profile_name ? in->profile_name : "";

    if (in->session_mode && item >= 0 && item <= 3) {
        snprintf(out, outsz, "%s", "unavailable");
        return;
    }
    if (item == 11) {
        snprintf(out, outsz, "%s", "Open");
    } else if (item == 0) {
        switch (in->update_phase) {
        case SHELL_UPDATE_CHECKING:
            snprintf(out, outsz, "checking");
            break;
        case SHELL_UPDATE_AVAILABLE:
            snprintf(out, outsz, "%s", version);
            break;
        case SHELL_UPDATE_DOWNLOADING:
            snprintf(out, outsz, "%d%%", in->update_percent);
            break;
        case SHELL_UPDATE_STAGED:
            snprintf(out, outsz, "%s", version[0] ? version : "ready");
            break;
        case SHELL_UPDATE_APPLYING:
            snprintf(out, outsz, "applying");
            break;
        case SHELL_UPDATE_APPLIED:
            snprintf(out, outsz, "applied");
            break;
        case SHELL_UPDATE_ERROR:
            snprintf(out, outsz, "%s", error);
            break;
        case SHELL_UPDATE_IDLE:
        default:
            snprintf(out, outsz, "%s",
                     in->update_bundle_scanning ? "scanning"
                         : (in->update_bundle_found ? "found" : "--"));
            break;
        }
    } else if (item == 1) {
        if (in->update_phase == SHELL_UPDATE_APPLYING)
            snprintf(out, outsz, "applying");
        else if (in->update_phase == SHELL_UPDATE_APPLIED)
            snprintf(out, outsz, "ready");
        else if (in->update_phase == SHELL_UPDATE_STAGED)
            snprintf(out, outsz, "ready");
        else if (in->update_phase == SHELL_UPDATE_ERROR)
            snprintf(out, outsz, "%s", error);
        else
            snprintf(out, outsz, "%s",
                     in->update_bundle_scanning ? "scanning"
                         : (in->update_bundle_found ? "ready" : "--"));
    } else if (item == 2) {
        snprintf(out, outsz, "%s", in->update_applied ? "ready" : "--");
    } else if (item == 3) {
        snprintf(out, outsz, "%s",
                 in->install_payload_checking ? "checking"
                     : (in->install_payload_present ? "USB" : "--"));
    } else if (item == 4) {
        snprintf(out, outsz, "%s", in->screenshot_enabled ? "On" : "Off");
    } else if (item == 8) {
        if (in->account_linked || in->account_reauth) {
            snprintf(out, outsz, "%s",
                     account_name[0]
                         ? account_name
                         : (in->account_reauth ? "Sign in again" : "Linked"));
        } else {
            snprintf(out, outsz, "Not linked");
        }
    } else if (item == 9 || item == 10) {
        snprintf(out, outsz, "%s",
                 in->profile_signed_in && profile_name[0]
                     ? profile_name : "Sign in");
    }
}

int
system_power_item_count(void)
{
    return 3;
}

const char *
system_power_item_label(int item)
{
    if (item < 0 || item >= 3)
        return "";
    return k_power_labels[item];
}

void
system_power_item_value(int battery_percent, int item, char *out, size_t outsz)
{
    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (item < 0 || item > 2)
        return;
    if (item == 0 && battery_percent >= 0)
        snprintf(out, outsz, "%d%%", battery_percent);
}

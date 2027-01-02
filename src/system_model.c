/**
 * system_model.c — pure System/Power item labels and values (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "system_model.h"
#include "shell_strings.h"

#include <stdio.h>

static const enum shell_str_id k_system_labels[11] = {
    SHELL_STR_SYS_CHECK_UPDATE, SHELL_STR_SYS_APPLY_UPDATE,
    SHELL_STR_SYS_RESTART_APPLY, SHELL_STR_SYS_INSTALL,
    SHELL_STR_SYS_SCREENSHOT, SHELL_STR_SYS_ABOUT,
    SHELL_STR_SYS_DATE_TIME, SHELL_STR_SYS_TROPHIES,
    SHELL_STR_SYS_ACCOUNT, SHELL_STR_SYS_SWITCH_USER,
    SHELL_STR_SYS_LOG_OUT
};

static const enum shell_str_id k_power_labels[3] = {
    SHELL_STR_PWR_SLEEP, SHELL_STR_PWR_RESTART, SHELL_STR_PWR_POWER_OFF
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
        return shell_str(SHELL_STR_SYS_DEVELOPER);
    return shell_str(k_system_labels[item]);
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
        snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_UNAVAILABLE));
        return;
    }
    if (item == 11) {
        snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_OPEN));
    } else if (item == 0) {
        switch (in->update_phase) {
        case SHELL_UPDATE_CHECKING:
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_CHECKING));
            break;
        case SHELL_UPDATE_AVAILABLE:
            snprintf(out, outsz, "%s", version);
            break;
        case SHELL_UPDATE_DOWNLOADING:
            snprintf(out, outsz, "%d%%", in->update_percent);
            break;
        case SHELL_UPDATE_STAGED:
            snprintf(out, outsz, "%s", version[0] ? version : shell_str(SHELL_STR_VAL_READY));
            break;
        case SHELL_UPDATE_APPLYING:
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_APPLYING));
            break;
        case SHELL_UPDATE_APPLIED:
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_APPLIED));
            break;
        case SHELL_UPDATE_ERROR:
            snprintf(out, outsz, "%s", error);
            break;
        case SHELL_UPDATE_IDLE:
        default:
            snprintf(out, outsz, "%s",
                     in->update_bundle_scanning
                         ? shell_str(SHELL_STR_VAL_SCANNING)
                         : (in->update_bundle_found
                                ? shell_str(SHELL_STR_VAL_FOUND)
                                : shell_str(SHELL_STR_DASH)));
            break;
        }
    } else if (item == 1) {
        if (in->update_phase == SHELL_UPDATE_APPLYING)
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_APPLYING));
        else if (in->update_phase == SHELL_UPDATE_APPLIED ||
                 in->update_phase == SHELL_UPDATE_STAGED)
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_READY));
        else if (in->update_phase == SHELL_UPDATE_ERROR)
            snprintf(out, outsz, "%s", error);
        else
            snprintf(out, outsz, "%s",
                     in->update_bundle_scanning
                         ? shell_str(SHELL_STR_VAL_SCANNING)
                         : (in->update_bundle_found
                                ? shell_str(SHELL_STR_VAL_READY)
                                : shell_str(SHELL_STR_DASH)));
    } else if (item == 2) {
        snprintf(out, outsz, "%s", in->update_applied ? shell_str(SHELL_STR_VAL_READY)
                                                    : shell_str(SHELL_STR_DASH));
    } else if (item == 3) {
        snprintf(out, outsz, "%s",
                 in->install_payload_checking
                     ? shell_str(SHELL_STR_VAL_CHECKING)
                     : (in->install_payload_present
                            ? shell_str(SHELL_STR_VAL_USB)
                            : shell_str(SHELL_STR_DASH)));
    } else if (item == 4) {
        snprintf(out, outsz, "%s", in->screenshot_enabled
                                         ? shell_str(SHELL_STR_ON)
                                         : shell_str(SHELL_STR_OFF));
    } else if (item == 8) {
        if (in->account_linked || in->account_reauth) {
            snprintf(out, outsz, "%s",
                     account_name[0]
                         ? account_name
                         : (in->account_reauth
                                ? shell_str(SHELL_STR_VAL_SIGN_IN_AGAIN)
                                : shell_str(SHELL_STR_VAL_LINKED)));
        } else {
            snprintf(out, outsz, "%s", shell_str(SHELL_STR_VAL_NOT_LINKED));
        }
    } else if (item == 9 || item == 10) {
        snprintf(out, outsz, "%s",
                 in->profile_signed_in && profile_name[0]
                     ? profile_name : shell_str(SHELL_STR_VAL_SIGN_IN));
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
    return shell_str(k_power_labels[item]);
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

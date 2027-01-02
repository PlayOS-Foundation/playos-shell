/**
 * test_system_model.c — P3-S1 host tests for pure System/Power item rules
 *
 * SPDX-License-Identifier: MIT
 */

#include "system_model.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static const char *
value_for(const struct system_item_inputs *in, int item, char *out,
          size_t out_sz)
{
    system_item_value(in, item, out, out_sz);
    return out;
}

int
main(void)
{
    struct system_item_inputs in;
    char out[128];

    /* Counts and static labels. */
    CHECK(system_item_count(false) == 11, "11 system items without dev");
    CHECK(system_item_count(true) == 12, "12 system items with developer");
    CHECK(strcmp(system_item_label(0, false), "Check for Update") == 0,
          "item 0 label");
    CHECK(strcmp(system_item_label(10, false), "Log Out") == 0,
          "item 10 label");
    CHECK(strcmp(system_item_label(11, false), "") == 0,
          "developer row absent without dev");
    CHECK(strcmp(system_item_label(11, true), "Developer") == 0,
          "developer row present");
    CHECK(strcmp(system_item_label(-1, true), "") == 0 &&
          strcmp(system_item_label(12, true), "") == 0,
          "label bounds checked");
    CHECK(system_power_item_count() == 3, "three power items");
    CHECK(strcmp(system_power_item_label(0), "Sleep") == 0 &&
          strcmp(system_power_item_label(2), "Power Off") == 0,
          "power labels");
    CHECK(strcmp(system_power_item_label(-1), "") == 0 &&
          strcmp(system_power_item_label(3), "") == 0,
          "power label bounds");

    memset(&in, 0, sizeof(in));
    in.update_version = "1.2.3";
    in.update_error = "internal";
    in.account_name = "alice";
    in.profile_name = "Alice";

    /* Update item 0 across phases. */
    in.update_phase = SHELL_UPDATE_IDLE;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "--") == 0,
          "idle with nothing");
    in.update_bundle_scanning = true;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "scanning") == 0,
          "idle scanning");
    in.update_bundle_scanning = false;
    in.update_bundle_found = true;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "found") == 0,
          "idle bundle found");
    in.update_bundle_found = false;
    in.update_phase = SHELL_UPDATE_CHECKING;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "checking") == 0,
          "checking");
    in.update_phase = SHELL_UPDATE_AVAILABLE;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "1.2.3") == 0,
          "available version");
    in.update_phase = SHELL_UPDATE_DOWNLOADING;
    in.update_percent = 42;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "42%") == 0,
          "downloading percent");
    in.update_phase = SHELL_UPDATE_STAGED;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "1.2.3") == 0,
          "staged version");
    in.update_version = "";
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "ready") == 0,
          "staged without version");
    in.update_phase = SHELL_UPDATE_APPLYING;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "applying") == 0,
          "applying");
    in.update_phase = SHELL_UPDATE_APPLIED;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "applied") == 0,
          "applied");
    in.update_phase = SHELL_UPDATE_ERROR;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "internal") == 0,
          "error text");

    /* Apply / restart / install / screenshot rows. */
    in.update_phase = SHELL_UPDATE_APPLYING;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "applying") == 0,
          "apply applying");
    in.update_phase = SHELL_UPDATE_APPLIED;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "ready") == 0,
          "apply applied");
    in.update_phase = SHELL_UPDATE_STAGED;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "ready") == 0,
          "apply staged");
    in.update_phase = SHELL_UPDATE_ERROR;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "internal") == 0,
          "apply error");
    in.update_phase = SHELL_UPDATE_IDLE;
    in.update_bundle_found = true;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "ready") == 0,
          "apply offline bundle");
    in.update_bundle_found = false;
    CHECK(strcmp(value_for(&in, 1, out, sizeof(out)), "--") == 0,
          "apply none");
    in.update_applied = true;
    CHECK(strcmp(value_for(&in, 2, out, sizeof(out)), "ready") == 0,
          "restart ready");
    in.update_applied = false;
    CHECK(strcmp(value_for(&in, 2, out, sizeof(out)), "--") == 0,
          "restart none");
    in.install_payload_checking = true;
    CHECK(strcmp(value_for(&in, 3, out, sizeof(out)), "checking") == 0,
          "install checking");
    in.install_payload_checking = false;
    in.install_payload_present = true;
    CHECK(strcmp(value_for(&in, 3, out, sizeof(out)), "USB") == 0,
          "install present");
    in.install_payload_present = false;
    CHECK(strcmp(value_for(&in, 3, out, sizeof(out)), "--") == 0,
          "install none");
    in.screenshot_enabled = true;
    CHECK(strcmp(value_for(&in, 4, out, sizeof(out)), "On") == 0,
          "screenshot on");
    in.screenshot_enabled = false;
    CHECK(strcmp(value_for(&in, 4, out, sizeof(out)), "Off") == 0,
          "screenshot off");

    /* Account / profile rows. */
    CHECK(strcmp(value_for(&in, 8, out, sizeof(out)), "Not linked") == 0,
          "account unlinked");
    in.account_linked = true;
    CHECK(strcmp(value_for(&in, 8, out, sizeof(out)), "alice") == 0,
          "account linked name");
    in.account_name = "";
    CHECK(strcmp(value_for(&in, 8, out, sizeof(out)), "Linked") == 0,
          "account linked fallback");
    in.account_linked = false;
    in.account_reauth = true;
    CHECK(strcmp(value_for(&in, 8, out, sizeof(out)), "Sign in again") == 0,
          "account reauth fallback");
    in.account_reauth = false;
    in.profile_signed_in = true;
    CHECK(strcmp(value_for(&in, 9, out, sizeof(out)), "Alice") == 0 &&
          strcmp(value_for(&in, 10, out, sizeof(out)), "Alice") == 0,
          "profile name rows");
    in.profile_signed_in = false;
    CHECK(strcmp(value_for(&in, 9, out, sizeof(out)), "Sign in") == 0,
          "guest profile row");

    /* Developer row and session-mode gating. */
    CHECK(strcmp(value_for(&in, 11, out, sizeof(out)), "") == 0,
          "developer row absent");
    in.developer_available = true;
    CHECK(strcmp(value_for(&in, 11, out, sizeof(out)), "Open") == 0,
          "developer row open");
    in.session_mode = true;
    in.update_phase = SHELL_UPDATE_AVAILABLE;
    CHECK(strcmp(value_for(&in, 0, out, sizeof(out)), "unavailable") == 0 &&
          strcmp(value_for(&in, 3, out, sizeof(out)), "unavailable") == 0,
          "session-mode update rows unavailable");
    CHECK(strcmp(value_for(&in, 4, out, sizeof(out)), "Off") == 0,
          "session-mode screenshot stays available");

    /* Power values. */
    system_power_item_value(55, 0, out, sizeof(out));
    CHECK(strcmp(out, "55%") == 0, "power battery percent");
    system_power_item_value(-1, 0, out, sizeof(out));
    CHECK(out[0] == '\0', "unknown battery -> empty");
    system_power_item_value(55, 1, out, sizeof(out));
    CHECK(out[0] == '\0', "non-battery power row empty");
    system_item_value(NULL, 0, out, sizeof(out));
    CHECK(out[0] == '\0', "NULL inputs safe");
    system_item_value(&in, 0, NULL, 0);

    if (failures) {
        fprintf(stderr, "test_system_model: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_system_model: all checks passed\n");
    return 0;
}

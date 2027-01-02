/* SPDX-License-Identifier: MIT */
/*
 * test_bt_model.c — host tests for the Bluetooth Settings UI model (Sprint 99)
 */
#include "bt_model.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *report =
    "{\"v\":1,\"type\":\"BtStatusReport\",\"supported\":true,"
    "\"present\":true,\"adapter\":\"hci0\",\"powered\":true,"
    "\"discovering\":true,\"rfkill_blocked\":false,"
    "\"pairing\":false,\"pair_address\":\"\",\"pair_result\":\"paired\","
    "\"pair_reason\":\"\",\"last_address\":\"\",\"last_result\":\"\","
    "\"last_reason\":\"\",\"devices\":["
    "{\"address\":\"AA:BB:CC:DD:EE:01\",\"name\":\"Xbox Wireless Controller\","
    "\"paired\":true,\"connected\":true,\"input\":true,\"rssi\":-40},"
    "{\"address\":\"AA:BB:CC:DD:EE:02\",\"name\":\"DUALSHOCK 4\","
    "\"paired\":false,\"connected\":false,\"input\":true,\"rssi\":-70}]}";

static void
test_parse(void)
{
    struct bt_status st;

    assert(bt_model_parse_status(report, &st) == 0);
    assert(st.supported == 1);
    assert(st.present == 1);
    assert(st.powered == 1);
    assert(st.discovering == 1);
    assert(st.rfkill_blocked == 0);
    assert(st.pairing == 0);
    assert(strcmp(st.adapter, "hci0") == 0);
    assert(strcmp(st.pair_result, "paired") == 0);
    assert(st.ndev == 2);
    assert(strcmp(st.dev[0].address, "AA:BB:CC:DD:EE:01") == 0);
    assert(strcmp(st.dev[0].name, "Xbox Wireless Controller") == 0);
    assert(st.dev[0].paired == 1 && st.dev[0].connected == 1);
    assert(st.dev[0].rssi == -40);
    assert(st.dev[1].paired == 0 && st.dev[1].connected == 0);

    /* Missing/garbage input is tolerated, not fatal. */
    assert(bt_model_parse_status("{}", &st) == 0);
    assert(st.supported == 0 && st.ndev == 0);
    assert(bt_model_parse_status(NULL, &st) != 0);
}

static void
test_rows(void)
{
    struct bt_status st;
    struct bt_input_rows rows;

    assert(bt_model_parse_status(report, &st) == 0);

    bt_model_input_rows(&st, 1, &rows);
    assert(rows.show == 1);
    assert(rows.show_pair == 1);
    assert(rows.ndev == 1);
    assert(rows.dev_idx[0] == 0);
    assert(bt_model_input_row_count(&rows) == 3);
    assert(bt_model_input_row_kind(&rows, 0) == BT_ROW_TOGGLE);
    assert(bt_model_input_row_kind(&rows, 1) == BT_ROW_PAIR);
    assert(bt_model_input_row_kind(&rows, 2) == BT_ROW_DEVICE);
    assert(bt_model_input_row_device(&rows, 2) == 0);
    assert(bt_model_input_row_device(&rows, 0) == -1);
    assert(bt_model_input_row_kind(&rows, 3) == -1);

    /* Pairing view lists only unpaired devices. */
    assert(bt_model_pair_row_count(&st) == 1);
    assert(bt_model_pair_row_device(&st, 0) == 1);
    assert(bt_model_pair_row_device(&st, 1) == -1);

    /* Hidden without capability, status support or an adapter. */
    bt_model_input_rows(&st, 0, &rows);
    assert(rows.show == 0 && bt_model_input_row_count(&rows) == 0);
    st.supported = 0;
    bt_model_input_rows(&st, 1, &rows);
    assert(rows.show == 0);
    st.supported = 1;
    st.present = 0;
    bt_model_input_rows(&st, 1, &rows);
    assert(rows.show == 0);

    /* Pair row collapses when powered off or rfkill-blocked. */
    st.present = 1;
    st.powered = 0;
    bt_model_input_rows(&st, 1, &rows);
    assert(rows.show == 1 && rows.show_pair == 0);
    assert(bt_model_input_row_count(&rows) == 2);
    assert(bt_model_input_row_kind(&rows, 1) == BT_ROW_DEVICE);
    assert(bt_model_input_row_device(&rows, 1) == 0);
    st.powered = 1;
    st.rfkill_blocked = 1;
    bt_model_input_rows(&st, 1, &rows);
    assert(rows.show_pair == 0);
}

static void
test_summary(void)
{
    struct bt_status st;
    char out[64];

    assert(bt_model_parse_status(report, &st) == 0);
    st.discovering = 0; /* report fixture is mid-discovery */

    bt_model_summary(&st, 1, 0, out, sizeof(out));
    assert(strcmp(out, "Not available") == 0);
    bt_model_summary(NULL, 0, 1, out, sizeof(out));
    assert(strcmp(out, "Bluetooth") == 0);
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "On • 1 paired") == 0);

    st.powered = 0;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Off • 1 paired") == 0);

    st.dev[0].paired = 0;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Off") == 0);

    st.rfkill_blocked = 1;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Blocked") == 0);
    st.rfkill_blocked = 0;

    st.discovering = 1;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Searching…") == 0);
    st.discovering = 0;
    st.pairing = 1;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Pairing…") == 0);
    st.pairing = 0;

    st.present = 0;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "No adapter") == 0);
    st.present = 1;
    st.supported = 0;
    bt_model_summary(&st, 1, 1, out, sizeof(out));
    assert(strcmp(out, "Unavailable") == 0);
}

int
main(void)
{
    test_parse();
    test_rows();
    test_summary();
    printf("PASS: Bluetooth Settings UI model (parse, rows, pair view, summary)\n");
    return 0;
}

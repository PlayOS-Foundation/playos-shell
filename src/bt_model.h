/**
 * bt_model.h — pure Bluetooth Settings UI model (Sprint 99)
 *
 * Tolerant parsing of BtStatusReport JSON and capability-gated row mapping.
 * No raylib, no file I/O.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_BT_MODEL_H
#define PLAYOS_BT_MODEL_H

#include <stddef.h>

#define BT_MODEL_MAX_DEVICES 8

struct bt_device_info {
    char address[18];
    char name[64];
    int  paired;
    int  connected;
    int  input;
    int  rssi;
};

struct bt_status {
    int  supported;
    int  present;
    int  powered;
    int  discovering;
    int  rfkill_blocked;
    int  pairing;
    char adapter[32];
    char pair_address[18];
    char pair_result[16];
    char pair_reason[32];
    char last_address[18];
    char last_result[16];
    char last_reason[32];
    int  ndev;
    struct bt_device_info dev[BT_MODEL_MAX_DEVICES];
};

enum bt_input_row_kind {
    BT_ROW_TOGGLE = 0,
    BT_ROW_PAIR,
    BT_ROW_DEVICE
};

struct bt_input_rows {
    int show;            /* Bluetooth rows visible (capability + present) */
    int show_pair;       /* Pair controller row visible (powered, not blocked) */
    int ndev;            /* paired device rows */
    int dev_idx[BT_MODEL_MAX_DEVICES];
};

int  bt_model_parse_status(const char *json, struct bt_status *out);
void bt_model_input_rows(const struct bt_status *st, int cap,
                         struct bt_input_rows *rows);
int  bt_model_input_row_count(const struct bt_input_rows *rows);
int  bt_model_input_row_kind(const struct bt_input_rows *rows, int row);
int  bt_model_input_row_device(const struct bt_input_rows *rows, int row);
int  bt_model_pair_row_count(const struct bt_status *st);
int  bt_model_pair_row_device(const struct bt_status *st, int row);
void bt_model_summary(const struct bt_status *st, int status_valid, int cap,
                      char *out, size_t out_sz);

#endif /* PLAYOS_BT_MODEL_H */

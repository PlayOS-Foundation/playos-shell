/* SPDX-License-Identifier: MIT */
/**
 * bt_model.c — pure Bluetooth Settings UI model (Sprint 99)
 */
#include "bt_model.h"
#include "json_util.h"

#include <stdio.h>
#include <string.h>

int
bt_model_parse_status(const char *json, struct bt_status *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (!json || !json[0])
        return -1;
    (void)json_util_get_bool(json, "supported", &out->supported);
    (void)json_util_get_bool(json, "present", &out->present);
    (void)json_util_get_bool(json, "powered", &out->powered);
    (void)json_util_get_bool(json, "discovering", &out->discovering);
    (void)json_util_get_bool(json, "rfkill_blocked", &out->rfkill_blocked);
    (void)json_util_get_bool(json, "pairing", &out->pairing);
    (void)json_util_get_string(json, "adapter", out->adapter,
                               sizeof(out->adapter));
    (void)json_util_get_string(json, "pair_address", out->pair_address,
                               sizeof(out->pair_address));
    (void)json_util_get_string(json, "pair_result", out->pair_result,
                               sizeof(out->pair_result));
    (void)json_util_get_string(json, "pair_reason", out->pair_reason,
                               sizeof(out->pair_reason));
    (void)json_util_get_string(json, "last_address", out->last_address,
                               sizeof(out->last_address));
    (void)json_util_get_string(json, "last_result", out->last_result,
                               sizeof(out->last_result));
    (void)json_util_get_string(json, "last_reason", out->last_reason,
                               sizeof(out->last_reason));

    for (int i = 0; i < BT_MODEL_MAX_DEVICES; i++) {
        char obj[1024];
        struct bt_device_info *d = &out->dev[out->ndev];

        if (!json_util_get_array_object(json, "devices", i, obj,
                                        sizeof(obj)))
            break;
        memset(d, 0, sizeof(*d));
        if (!json_util_get_string(obj, "address", d->address,
                                  sizeof(d->address)))
            continue;
        (void)json_util_get_string(obj, "name", d->name, sizeof(d->name));
        (void)json_util_get_bool(obj, "paired", &d->paired);
        (void)json_util_get_bool(obj, "connected", &d->connected);
        (void)json_util_get_bool(obj, "input", &d->input);
        (void)json_util_get_int(obj, "rssi", &d->rssi);
        out->ndev++;
    }
    return 0;
}

void
bt_model_input_rows(const struct bt_status *st, int cap,
                    struct bt_input_rows *rows)
{
    if (!rows)
        return;
    memset(rows, 0, sizeof(*rows));
    if (!st || !cap || !st->supported || !st->present)
        return;
    rows->show = 1;
    rows->show_pair = st->powered && !st->rfkill_blocked ? 1 : 0;
    for (int i = 0; i < st->ndev && i < BT_MODEL_MAX_DEVICES; i++) {
        if (!st->dev[i].paired)
            continue;
        rows->dev_idx[rows->ndev++] = i;
    }
}

int
bt_model_input_row_count(const struct bt_input_rows *rows)
{
    if (!rows || !rows->show)
        return 0;
    return 1 + rows->show_pair + rows->ndev;
}

int
bt_model_input_row_kind(const struct bt_input_rows *rows, int row)
{
    if (!rows || !rows->show || row < 0 ||
        row >= bt_model_input_row_count(rows))
        return -1;
    if (row == 0)
        return BT_ROW_TOGGLE;
    if (rows->show_pair && row == 1)
        return BT_ROW_PAIR;
    return BT_ROW_DEVICE;
}

int
bt_model_input_row_device(const struct bt_input_rows *rows, int row)
{
    int base;

    if (!rows || !rows->show)
        return -1;
    if (bt_model_input_row_kind(rows, row) != BT_ROW_DEVICE)
        return -1;
    base = 1 + rows->show_pair;
    if (row - base < 0 || row - base >= rows->ndev)
        return -1;
    return rows->dev_idx[row - base];
}

int
bt_model_pair_row_count(const struct bt_status *st)
{
    int n = 0;

    if (!st)
        return 0;
    for (int i = 0; i < st->ndev && i < BT_MODEL_MAX_DEVICES; i++)
        if (!st->dev[i].paired)
            n++;
    return n;
}

int
bt_model_pair_row_device(const struct bt_status *st, int row)
{
    int n = 0;

    if (!st || row < 0)
        return -1;
    for (int i = 0; i < st->ndev && i < BT_MODEL_MAX_DEVICES; i++) {
        if (st->dev[i].paired)
            continue;
        if (n == row)
            return i;
        n++;
    }
    return -1;
}

void
bt_model_summary(const struct bt_status *st, int status_valid, int cap,
                 char *out, size_t out_sz)
{
    int paired = 0;

    if (!out || out_sz == 0)
        return;
    out[0] = '\0';
    if (!cap) {
        snprintf(out, out_sz, "%s", "Not available");
        return;
    }
    if (!status_valid) {
        snprintf(out, out_sz, "%s", "Bluetooth");
        return;
    }
    if (!st || !st->supported) {
        snprintf(out, out_sz, "%s", "Unavailable");
        return;
    }
    if (!st->present) {
        snprintf(out, out_sz, "%s", "No adapter");
        return;
    }
    if (st->rfkill_blocked) {
        snprintf(out, out_sz, "%s", "Blocked");
        return;
    }
    if (st->pairing) {
        snprintf(out, out_sz, "%s", "Pairing…");
        return;
    }
    if (st->discovering) {
        snprintf(out, out_sz, "%s", "Searching…");
        return;
    }
    for (int i = 0; i < st->ndev && i < BT_MODEL_MAX_DEVICES; i++)
        if (st->dev[i].paired)
            paired++;
    if (paired > 0)
        snprintf(out, out_sz, "%s • %d paired",
                 st->powered ? "On" : "Off", paired);
    else
        snprintf(out, out_sz, "%s", st->powered ? "On" : "Off");
}

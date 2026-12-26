/**
 * dev_model.h — pure Developer Companion UI model (Sprint 114)
 *
 * Tolerant parsing of DevStatusReport JSON and capability-gated row mapping.
 * No raylib, no file I/O.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_DEV_MODEL_H
#define PLAYOS_DEV_MODEL_H

#include <stddef.h>

struct dev_status {
    int supported;
    int dev_image;
    int ssh_supported;
    int ssh_enabled;
    int ssh_running;
    int devd_supported;
    int devd_enabled;
    int devd_running;
};

enum dev_row_kind {
    DEV_ROW_SSH_TOGGLE = 0,
    DEV_ROW_SSH_RESTART,
    DEV_ROW_DEVD_TOGGLE,
    DEV_ROW_DEVD_RESTART,
    DEV_ROW_NETWORK_INFO,
    DEV_ROW_NETWORK_RESTART
};

int dev_model_parse_status(const char *json, struct dev_status *out);
int dev_model_row_count(int ssh_supported, int devd_supported);
int dev_model_row_kind(int row, int ssh_supported, int devd_supported);

#endif /* PLAYOS_DEV_MODEL_H */

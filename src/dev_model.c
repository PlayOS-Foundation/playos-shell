/**
 * dev_model.c — pure Developer Companion UI model (Sprint 114)
 */
#include "dev_model.h"

#include <stdio.h>
#include <string.h>

static int
dev_bool_field(const char *json, const char *key, int *out)
{
    char needle[64];
    const char *p;

    if (!json || !key || !out)
        return -1;
    if (snprintf(needle, sizeof(needle), "\"%s\"", key) >=
        (int)sizeof(needle))
        return -1;
    p = strstr(json, needle);
    if (!p)
        return -1;
    p = strchr(p + strlen(needle), ':');
    if (!p)
        return -1;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (strncmp(p, "true", 4) == 0) {
        *out = 1;
        return 0;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = 0;
        return 0;
    }
    return -1;
}

int
dev_model_parse_status(const char *json, struct dev_status *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (!json)
        return -1;
    (void)dev_bool_field(json, "supported", &out->supported);
    (void)dev_bool_field(json, "dev_image", &out->dev_image);
    (void)dev_bool_field(json, "ssh_supported", &out->ssh_supported);
    (void)dev_bool_field(json, "ssh_enabled", &out->ssh_enabled);
    (void)dev_bool_field(json, "ssh_running", &out->ssh_running);
    (void)dev_bool_field(json, "devd_supported", &out->devd_supported);
    (void)dev_bool_field(json, "devd_enabled", &out->devd_enabled);
    (void)dev_bool_field(json, "devd_running", &out->devd_running);
    return 0;
}

int
dev_model_row_count(int ssh_supported, int devd_supported)
{
    int n = 2;   /* network info + restart network */
    if (ssh_supported)
        n += 2;
    if (devd_supported)
        n += 2;
    return n;
}

int
dev_model_row_kind(int row, int ssh_supported, int devd_supported)
{
    int idx = 0;

    if (row < 0)
        return -1;
    if (ssh_supported) {
        if (row == idx)
            return DEV_ROW_SSH_TOGGLE;
        if (row == idx + 1)
            return DEV_ROW_SSH_RESTART;
        idx += 2;
    }
    if (devd_supported) {
        if (row == idx)
            return DEV_ROW_DEVD_TOGGLE;
        if (row == idx + 1)
            return DEV_ROW_DEVD_RESTART;
        idx += 2;
    }
    if (row == idx)
        return DEV_ROW_NETWORK_INFO;
    if (row == idx + 1)
        return DEV_ROW_NETWORK_RESTART;
    return -1;
}

/**
 * storage_model.c — pure Storage & Saves UI model (Sprint 140)
 *
 * SPDX-License-Identifier: MIT
 */

#include "storage_model.h"
#include "json_util.h"

#include <stdio.h>
#include <string.h>

void
storage_model_reset(struct shell_storage_card *card)
{
    if (!card)
        return;
    memset(card, 0, sizeof(*card));
    card->state = SHELL_STORAGE_CARD_UNAVAILABLE;
}

static int
parse_state(const char *state)
{
    if (!state || !state[0])
        return SHELL_STORAGE_CARD_UNAVAILABLE;
    if (strcmp(state, "empty") == 0)
        return SHELL_STORAGE_CARD_EMPTY;
    if (strcmp(state, "mounted") == 0)
        return SHELL_STORAGE_CARD_MOUNTED;
    if (strcmp(state, "ejected") == 0)
        return SHELL_STORAGE_CARD_EJECTED;
    if (strcmp(state, "unsupported") == 0)
        return SHELL_STORAGE_CARD_UNSUPPORTED;
    if (strcmp(state, "error") == 0)
        return SHELL_STORAGE_CARD_ERROR;
    return SHELL_STORAGE_CARD_UNAVAILABLE;
}

int
storage_model_parse_status(const char *status_json,
                           struct shell_storage_card *card)
{
    char obj[512];
    char state[24];
    struct shell_storage_card next;
    long long v = 0;

    if (!card)
        return -1;
    storage_model_reset(card);
    if (!status_json)
        return -1;
    if (!json_util_get_object(status_json, "removable", obj, sizeof(obj)))
        return -1; /* absent (session mode / older init) */

    memset(&next, 0, sizeof(next));
    if (!json_util_get_string(obj, "state", state, sizeof(state)))
        return -1;
    next.state = parse_state(state);

    if (next.state == SHELL_STORAGE_CARD_MOUNTED) {
        (void)json_util_get_string(obj, "device", next.device,
                                   sizeof(next.device));
        (void)json_util_get_string(obj, "fs", next.fs, sizeof(next.fs));
        (void)json_util_get_string(obj, "label", next.label,
                                   sizeof(next.label));
        (void)json_util_get_string(obj, "mount_path", next.mount_path,
                                   sizeof(next.mount_path));
        if (json_util_get_ll(obj, "total_bytes", &v) && v > 0)
            next.total_bytes = (unsigned long long)v;
        v = 0;
        if (json_util_get_ll(obj, "free_bytes", &v) && v > 0)
            next.free_bytes = (unsigned long long)v;
    }

    *card = next;
    return 0;
}

const char *
storage_model_state_label(int state)
{
    switch (state) {
    case SHELL_STORAGE_CARD_MOUNTED:     return "Mounted";
    case SHELL_STORAGE_CARD_EJECTED:     return "Ejected";
    case SHELL_STORAGE_CARD_UNSUPPORTED: return "Unsupported format";
    case SHELL_STORAGE_CARD_ERROR:       return "Mount failed";
    case SHELL_STORAGE_CARD_EMPTY:       return "No card";
    default:                             return "Unavailable";
    }
}

const char *
storage_model_state_detail(int state)
{
    switch (state) {
    case SHELL_STORAGE_CARD_MOUNTED:
        return "Read-only. Safe eject before removing the card.";
    case SHELL_STORAGE_CARD_EJECTED:
        return "Remove the card. Re-insert it to mount again.";
    case SHELL_STORAGE_CARD_UNSUPPORTED:
        return "Supported formats: FAT32, exFAT and ext4.";
    case SHELL_STORAGE_CARD_ERROR:
        return "The card could not be mounted.";
    case SHELL_STORAGE_CARD_EMPTY:
        return "Insert a microSD card into the slot.";
    default:
        return "Card status is unavailable.";
    }
}

int
storage_model_can_eject(const struct shell_storage_card *card)
{
    return card && card->state == SHELL_STORAGE_CARD_MOUNTED;
}

void
storage_model_format_bytes(unsigned long long bytes, char *out, size_t out_sz)
{
    if (!out || out_sz == 0)
        return;
    if (bytes >= 1000000000ULL)
        snprintf(out, out_sz, "%.1f GB", (double)bytes / 1000000000.0);
    else if (bytes >= 1000000ULL)
        snprintf(out, out_sz, "%.1f MB", (double)bytes / 1000000.0);
    else if (bytes >= 1000ULL)
        snprintf(out, out_sz, "%.1f KB", (double)bytes / 1000.0);
    else
        snprintf(out, out_sz, "%llu B", bytes);
}

void
storage_model_format_space(const struct shell_storage_card *card,
                           char *out, size_t out_sz)
{
    char free_s[24];
    char total_s[24];

    if (!out || out_sz == 0)
        return;
    if (!card || card->state != SHELL_STORAGE_CARD_MOUNTED) {
        snprintf(out, out_sz, "%s",
                 storage_model_state_detail(card ? card->state
                                                 : SHELL_STORAGE_CARD_UNAVAILABLE));
        return;
    }
    storage_model_format_bytes(card->free_bytes, free_s, sizeof(free_s));
    storage_model_format_bytes(card->total_bytes, total_s, sizeof(total_s));
    snprintf(out, out_sz, "%s free of %s", free_s, total_s);
}

/**
 * storage_model.h — pure Storage & Saves UI model (Sprint 140)
 *
 * Tolerant parsing of the QueryStatus.removable object (also carried by the
 * RemovableStorageChanged event) and the state/space strings the screen draws.
 * No raylib, no file I/O.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_STORAGE_MODEL_H
#define PLAYOS_STORAGE_MODEL_H

#include <stddef.h>

enum shell_storage_card_state {
    SHELL_STORAGE_CARD_EMPTY = 0,
    SHELL_STORAGE_CARD_MOUNTED,
    SHELL_STORAGE_CARD_EJECTED,
    SHELL_STORAGE_CARD_UNSUPPORTED,
    SHELL_STORAGE_CARD_ERROR,
    SHELL_STORAGE_CARD_UNAVAILABLE  /* no removable object (session/older init) */
};

struct shell_storage_card {
    int  state;
    char device[64];
    char fs[16];
    char label[64];
    char mount_path[128];
    unsigned long long total_bytes;
    unsigned long long free_bytes;
};

/* Reset to UNAVAILABLE (safe default before the first status reply). */
void storage_model_reset(struct shell_storage_card *card);

/*
 * Parse the "removable" object out of a StatusReport or a
 * RemovableStorageChanged event JSON. Returns 0 when a removable object was
 * found, -1 when it is absent/invalid (card becomes UNAVAILABLE).
 */
int storage_model_parse_status(const char *status_json,
                               struct shell_storage_card *card);

const char *storage_model_state_label(int state);
const char *storage_model_state_detail(int state);
int  storage_model_can_eject(const struct shell_storage_card *card);
void storage_model_format_bytes(unsigned long long bytes, char *out,
                                size_t out_sz);
void storage_model_format_space(const struct shell_storage_card *card,
                                char *out, size_t out_sz);

#endif /* PLAYOS_STORAGE_MODEL_H */

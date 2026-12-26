/**
 * cloud_seen.h — persistent last-seen trophy unlocks (Sprint 113)
 *
 * Shell-local state in the shared durable store; game cloud files stay
 * read-only to the shell.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_CLOUD_SEEN_H
#define PLAYOS_CLOUD_SEEN_H

#define CLOUD_SEEN_MAX 256
#define CLOUD_SEEN_ID_LEN 96

struct cloud_seen_state {
    int  count;
    char ids[CLOUD_SEEN_MAX][CLOUD_SEEN_ID_LEN];
};

int  cloud_seen_load(const char *profile_id, struct cloud_seen_state *out);
int  cloud_seen_save(const char *profile_id, const struct cloud_seen_state *st);
int  cloud_seen_contains(const struct cloud_seen_state *st, const char *id);
void cloud_seen_add(struct cloud_seen_state *st, const char *id);

#endif /* PLAYOS_CLOUD_SEEN_H */

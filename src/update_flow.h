/**
 * update_flow.h — pure state reducer for the System update flow (S23.4)
 *
 * No raylib, no IPC: main.c feeds parsed events in, the UI reads the fields.
 * Keeping the transitions here makes them unit-testable on the host.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_UPDATE_FLOW_H
#define PLAYOS_UPDATE_FLOW_H

#include <stdbool.h>

enum shell_update_phase {
    SHELL_UPDATE_IDLE = 0,
    SHELL_UPDATE_CHECKING,
    SHELL_UPDATE_AVAILABLE,
    SHELL_UPDATE_DOWNLOADING,
    SHELL_UPDATE_PAUSED,
    SHELL_UPDATE_STAGED,
    SHELL_UPDATE_APPLYING,
    SHELL_UPDATE_APPLIED,
    SHELL_UPDATE_ERROR
};

enum shell_update_action {
    SHELL_UPDATE_ACTION_CHECK = 0,
    SHELL_UPDATE_ACTION_DOWNLOAD,
    SHELL_UPDATE_ACTION_APPLY
};

struct shell_update_flow {
    enum shell_update_phase  phase;
    enum shell_update_action last_action;
    char      version[64];
    long long size;
    int       percent;
    char      step[32];
    char      error[128];
    bool      modal_open;
    bool      applied;
};

void shell_update_flow_init(struct shell_update_flow *f);

/* True when the modal should be drawn and own input. */
bool shell_update_modal_visible(const struct shell_update_flow *f);

/* True while a check/download/apply is in flight (full-rate redraw). */
bool shell_update_busy(const struct shell_update_flow *f);

/* User intents. begin_* do nothing while a conflicting phase is active. */
void shell_update_begin_check(struct shell_update_flow *f);
void shell_update_begin_download(struct shell_update_flow *f);
void shell_update_begin_apply(struct shell_update_flow *f);

/* Pause/resume a download from the Downloads screen. */
void shell_update_pause(struct shell_update_flow *f);
void shell_update_resume(struct shell_update_flow *f);

/* Stop/remove the active download and clear the offer. */
void shell_update_abort(struct shell_update_flow *f);

/* UpdateCheckResult: status is update_available|up_to_date|staged|error. */
void shell_update_check_result(struct shell_update_flow *f, const char *status,
                               const char *version, long long size,
                               const char *reason);

/* UpdateProgress: step is download|verify|apply; percent may be absent (-1). */
void shell_update_progress(struct shell_update_flow *f, const char *step,
                           int percent);

/* DownloadComplete: the bundle is staged; apply is not done yet. */
void shell_update_download_complete(struct shell_update_flow *f,
                                    const char *version, long long size);

/* UpdateComplete from ApplyUpdate: reboot required. */
void shell_update_apply_complete(struct shell_update_flow *f);

/* UpdateError or a failed local send. Preserves a known version when the
 * failure happened during download/apply; a failed check clears the offer. */
void shell_update_error(struct shell_update_flow *f, const char *reason);

/* B on the modal: hide in-flight work, cancel an offer, keep a staged bundle. */
void shell_update_dismiss(struct shell_update_flow *f);

/* Human sentence for a contract reason; unknown codes fall back to the code. */
const char *shell_update_reason_text(const char *reason);

#endif /* PLAYOS_UPDATE_FLOW_H */

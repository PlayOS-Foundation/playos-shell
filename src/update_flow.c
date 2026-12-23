/**
 * update_flow.c — System update state transitions (S23.4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "update_flow.h"

#include <stdio.h>
#include <string.h>

static void
copy_str(char *dst, size_t dst_sz, const char *src)
{
    if (dst == NULL || dst_sz == 0)
        return;
    if (src == NULL)
        src = "";
    snprintf(dst, dst_sz, "%s", src);
}

static void
clear_offer(struct shell_update_flow *f)
{
    f->version[0] = '\0';
    f->size = 0;
    f->percent = 0;
    f->step[0] = '\0';
}

static bool
in_flight(const struct shell_update_flow *f)
{
    return f->phase == SHELL_UPDATE_CHECKING ||
           f->phase == SHELL_UPDATE_DOWNLOADING ||
           f->phase == SHELL_UPDATE_APPLYING;
}

void
shell_update_flow_init(struct shell_update_flow *f)
{
    if (f == NULL)
        return;
    memset(f, 0, sizeof(*f));
    f->phase = SHELL_UPDATE_IDLE;
    f->last_action = SHELL_UPDATE_ACTION_CHECK;
}

bool
shell_update_modal_visible(const struct shell_update_flow *f)
{
    if (f == NULL || !f->modal_open)
        return false;
    return f->phase != SHELL_UPDATE_IDLE &&
           f->phase != SHELL_UPDATE_PAUSED &&
           f->phase != SHELL_UPDATE_APPLIED;
}

bool
shell_update_busy(const struct shell_update_flow *f)
{
    return f != NULL && f->phase != SHELL_UPDATE_IDLE &&
           f->phase != SHELL_UPDATE_PAUSED;
}

void
shell_update_begin_check(struct shell_update_flow *f)
{
    if (f == NULL || in_flight(f))
        return;
    f->phase = SHELL_UPDATE_CHECKING;
    f->last_action = SHELL_UPDATE_ACTION_CHECK;
    f->modal_open = true;
    f->applied = false;
    f->error[0] = '\0';
    clear_offer(f);
}

void
shell_update_begin_download(struct shell_update_flow *f)
{
    if (f == NULL || in_flight(f))
        return;
    f->phase = SHELL_UPDATE_DOWNLOADING;
    f->last_action = SHELL_UPDATE_ACTION_DOWNLOAD;
    f->modal_open = true;
    f->applied = false;
    f->percent = 0;
    copy_str(f->step, sizeof(f->step), "download");
    f->error[0] = '\0';
}

void
shell_update_begin_apply(struct shell_update_flow *f)
{
    if (f == NULL || in_flight(f))
        return;
    f->phase = SHELL_UPDATE_APPLYING;
    f->last_action = SHELL_UPDATE_ACTION_APPLY;
    f->modal_open = true;
    f->percent = 0;
    copy_str(f->step, sizeof(f->step), "apply");
    f->error[0] = '\0';
}

void
shell_update_pause(struct shell_update_flow *f)
{
    if (f == NULL || f->phase != SHELL_UPDATE_DOWNLOADING)
        return;
    f->phase = SHELL_UPDATE_PAUSED;
    f->modal_open = false;
    copy_str(f->step, sizeof(f->step), "paused");
}

void
shell_update_resume(struct shell_update_flow *f)
{
    if (f == NULL || f->phase != SHELL_UPDATE_PAUSED)
        return;
    f->phase = SHELL_UPDATE_DOWNLOADING;
    f->modal_open = false;
    copy_str(f->step, sizeof(f->step), "download");
}

void
shell_update_abort(struct shell_update_flow *f)
{
    if (f == NULL)
        return;
    if (f->phase != SHELL_UPDATE_DOWNLOADING &&
        f->phase != SHELL_UPDATE_PAUSED)
        return;
    f->phase = SHELL_UPDATE_IDLE;
    f->modal_open = false;
    f->error[0] = '\0';
    clear_offer(f);
}

void
shell_update_check_result(struct shell_update_flow *f, const char *status,
                          const char *version, long long size,
                          const char *reason)
{
    if (f == NULL)
        return;

    if (status != NULL && strcmp(status, "update_available") == 0) {
        f->phase = SHELL_UPDATE_AVAILABLE;
        f->last_action = SHELL_UPDATE_ACTION_DOWNLOAD;
        f->modal_open = true;
        f->applied = false;
        f->error[0] = '\0';
        f->percent = 0;
        copy_str(f->version, sizeof(f->version), version);
        f->size = size > 0 ? size : 0;
        copy_str(f->step, sizeof(f->step), "");
        return;
    }

    if (status != NULL && strcmp(status, "up_to_date") == 0) {
        f->phase = SHELL_UPDATE_IDLE;
        f->modal_open = false;
        f->applied = false;
        f->error[0] = '\0';
        clear_offer(f);
        return;
    }

    if (status != NULL && strcmp(status, "staged") == 0) {
        f->phase = SHELL_UPDATE_STAGED;
        f->last_action = SHELL_UPDATE_ACTION_APPLY;
        f->modal_open = true;
        f->applied = false;
        f->error[0] = '\0';
        f->percent = 100;
        copy_str(f->version, sizeof(f->version), version);
        if (size > 0)
            f->size = size;
        copy_str(f->step, sizeof(f->step), "ready");
        return;
    }

    shell_update_error(f, reason != NULL && reason[0] ? reason : "internal");
}

void
shell_update_progress(struct shell_update_flow *f, const char *step, int percent)
{
    if (f == NULL)
        return;
    if (f->phase != SHELL_UPDATE_DOWNLOADING &&
        f->phase != SHELL_UPDATE_APPLYING)
        return;

    if (step != NULL && step[0])
        copy_str(f->step, sizeof(f->step), step);
    if (percent >= 0) {
        if (percent > 100)
            percent = 100;
        f->percent = percent;
    }
}

void
shell_update_download_complete(struct shell_update_flow *f,
                               const char *version, long long size)
{
    if (f == NULL)
        return;
    f->phase = SHELL_UPDATE_STAGED;
    f->last_action = SHELL_UPDATE_ACTION_APPLY;
    f->modal_open = true;
    f->applied = false;
    f->percent = 100;
    f->error[0] = '\0';
    if (version != NULL && version[0])
        copy_str(f->version, sizeof(f->version), version);
    if (size > 0)
        f->size = size;
    copy_str(f->step, sizeof(f->step), "ready");
}

void
shell_update_apply_complete(struct shell_update_flow *f)
{
    if (f == NULL)
        return;
    f->phase = SHELL_UPDATE_APPLIED;
    f->applied = true;
    f->modal_open = false;
    f->percent = 100;
    f->error[0] = '\0';
    copy_str(f->step, sizeof(f->step), "ready");
}

void
shell_update_error(struct shell_update_flow *f, const char *reason)
{
    bool keep_version;

    if (f == NULL)
        return;
    /* A failed check invalidates the offer; a failed download/apply does not
     * forget which version the user is working with. */
    keep_version = f->phase == SHELL_UPDATE_DOWNLOADING ||
                   f->phase == SHELL_UPDATE_APPLYING ||
                   f->phase == SHELL_UPDATE_STAGED;

    f->phase = SHELL_UPDATE_ERROR;
    f->modal_open = true;
    f->applied = false;
    f->percent = 0;
    copy_str(f->step, sizeof(f->step), "error");
    copy_str(f->error, sizeof(f->error), shell_update_reason_text(reason));
    if (!keep_version)
        clear_offer(f);
}

void
shell_update_dismiss(struct shell_update_flow *f)
{
    if (f == NULL)
        return;

    switch (f->phase) {
    case SHELL_UPDATE_CHECKING:
    case SHELL_UPDATE_DOWNLOADING:
    case SHELL_UPDATE_APPLYING:
    case SHELL_UPDATE_PAUSED:
        /* The work continues; only the modal goes away. */
        f->modal_open = false;
        break;
    case SHELL_UPDATE_STAGED:
        /* Keep the staged phase so Apply remains one press away. */
        f->modal_open = false;
        break;
    case SHELL_UPDATE_AVAILABLE:
    case SHELL_UPDATE_ERROR:
        f->phase = SHELL_UPDATE_IDLE;
        f->modal_open = false;
        f->error[0] = '\0';
        clear_offer(f);
        break;
    case SHELL_UPDATE_APPLIED:
    case SHELL_UPDATE_IDLE:
    default:
        f->modal_open = false;
        break;
    }
}

const char *
shell_update_reason_text(const char *reason)
{
    static const struct {
        const char *code;
        const char *text;
    } table[] = {
        { "no_network",                "Not connected to the internet" },
        { "manifest_fetch_failed",     "Could not reach the update server" },
        { "manifest_signature_invalid","Update signature is invalid" },
        { "channel_mismatch",          "This update is for a different channel" },
        { "same_or_older_version",     "This version is already installed" },
        { "clock_invalid",             "Clock is not set" },
        { "tls_failed",                "Secure connection failed" },
        { "download_failed",           "Download failed" },
        { "checksum_mismatch",         "Update file is corrupted" },
        { "insufficient_space",        "Not enough storage" },
        { "bundle_staged",             "An update is already downloaded" },
        { "busy",                      "An update is already running" },
        { "invalid_bundle",            "Update file is invalid" },
        { "not_found",                 "Update file not found" },
        { "signature_invalid",         "Update signature is invalid" },
        { "update_in_progress",        "An update is already running" },
        { "boot_ab_requires_v2",       "This update needs a newer bundle format" },
        { "game_running",              "Close the running game first" },
        { "internal",                  "Internal error" },
        { "internal_error",            "Internal error" },
        { "unknown",                   "Update failed" },
    };

    if (reason == NULL || reason[0] == '\0')
        return "Update failed";
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (strcmp(reason, table[i].code) == 0)
            return table[i].text;
    }
    return reason;
}

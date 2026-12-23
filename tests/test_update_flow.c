/*
 * test_update_flow.c — System update state transitions (S23.4)
 *
 * SPDX-License-Identifier: MIT
 */

#include "update_flow.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define MB (1024LL * 1024LL)

static void
test_happy_path(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    assert(f.phase == SHELL_UPDATE_IDLE);
    assert(!shell_update_modal_visible(&f));
    assert(!shell_update_busy(&f));

    shell_update_begin_check(&f);
    assert(f.phase == SHELL_UPDATE_CHECKING);
    assert(f.modal_open);
    assert(shell_update_modal_visible(&f));
    assert(f.last_action == SHELL_UPDATE_ACTION_CHECK);

    shell_update_check_result(&f, "update_available", "0.3.1", 137 * MB, NULL);
    assert(f.phase == SHELL_UPDATE_AVAILABLE);
    assert(strcmp(f.version, "0.3.1") == 0);
    assert(f.size == 137 * MB);
    assert(f.last_action == SHELL_UPDATE_ACTION_DOWNLOAD);

    shell_update_begin_download(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING);
    assert(f.last_action == SHELL_UPDATE_ACTION_DOWNLOAD);

    shell_update_progress(&f, "download", 42);
    assert(f.percent == 42);
    assert(strcmp(f.step, "download") == 0);

    shell_update_progress(&f, "verify", 100);
    assert(f.percent == 100);

    shell_update_download_complete(&f, "0.3.1", 137 * MB);
    assert(f.phase == SHELL_UPDATE_STAGED);
    assert(!f.applied);
    assert(f.last_action == SHELL_UPDATE_ACTION_APPLY);

    /* B hides the modal but keeps the staged bundle one press away. */
    shell_update_dismiss(&f);
    assert(f.phase == SHELL_UPDATE_STAGED);
    assert(!f.modal_open);

    shell_update_begin_apply(&f);
    assert(f.phase == SHELL_UPDATE_APPLYING);

    shell_update_progress(&f, "verify", -1);
    assert(f.phase == SHELL_UPDATE_APPLYING);

    shell_update_apply_complete(&f);
    assert(f.phase == SHELL_UPDATE_APPLIED);
    assert(f.applied);
    assert(!f.modal_open);
}

static void
test_up_to_date_clears_offer(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_begin_check(&f);
    shell_update_check_result(&f, "update_available", "9.9.9", 10 * MB, NULL);
    assert(f.phase == SHELL_UPDATE_AVAILABLE);

    shell_update_begin_check(&f);
    assert(f.version[0] == '\0');
    assert(f.size == 0);

    shell_update_check_result(&f, "up_to_date", "0.3.1", 0, NULL);
    assert(f.phase == SHELL_UPDATE_IDLE);
    assert(!f.modal_open);
    assert(f.version[0] == '\0');
    assert(f.size == 0);
    assert(f.error[0] == '\0');
}

static void
test_check_error_clears_offer(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_begin_check(&f);
    shell_update_check_result(&f, "error", "", 0, "channel_mismatch");
    assert(f.phase == SHELL_UPDATE_ERROR);
    assert(f.modal_open);
    assert(f.version[0] == '\0');
    assert(strcmp(f.error, "This update is for a different channel") == 0);

    shell_update_dismiss(&f);
    assert(f.phase == SHELL_UPDATE_IDLE);
    assert(f.error[0] == '\0');
}

static void
test_download_error_keeps_version(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_begin_check(&f);
    shell_update_check_result(&f, "update_available", "0.3.1", 137 * MB, NULL);
    shell_update_begin_download(&f);
    shell_update_error(&f, "checksum_mismatch");

    assert(f.phase == SHELL_UPDATE_ERROR);
    assert(strcmp(f.version, "0.3.1") == 0);
    assert(strcmp(f.error, "Update file is corrupted") == 0);
    assert(f.last_action == SHELL_UPDATE_ACTION_DOWNLOAD);
}

static void
test_apply_error_keeps_version(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_check_result(&f, "staged", "0.3.1", 137 * MB, NULL);
    shell_update_begin_apply(&f);
    shell_update_error(&f, "game_running");

    assert(f.phase == SHELL_UPDATE_ERROR);
    assert(strcmp(f.version, "0.3.1") == 0);
    assert(strcmp(f.error, "Close the running game first") == 0);
    assert(f.last_action == SHELL_UPDATE_ACTION_APPLY);
}

static void
test_duplicate_and_idle_guards(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_progress(&f, "download", 50);
    assert(f.percent == 0); /* progress while idle is ignored */

    shell_update_begin_download(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING);
    shell_update_begin_check(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING); /* no second request */
    shell_update_begin_apply(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING);

    /* Hiding an in-flight modal does not cancel the work. */
    shell_update_dismiss(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING);
    assert(!f.modal_open);
}

static void
test_reason_fallback(void)
{
    assert(strcmp(shell_update_reason_text("no_network"),
                  "Not connected to the internet") == 0);
    assert(strcmp(shell_update_reason_text("game_running"),
                  "Close the running game first") == 0);
    assert(strcmp(shell_update_reason_text("not_found"),
                  "Update file not found") == 0);
    assert(strcmp(shell_update_reason_text("boot_ab_requires_v2"),
                  "This update needs a newer bundle format") == 0);
    assert(strcmp(shell_update_reason_text("weird_code"), "weird_code") == 0);
    assert(strcmp(shell_update_reason_text(NULL), "Update failed") == 0);
    assert(strcmp(shell_update_reason_text(""), "Update failed") == 0);
}

static void
test_pause_resume_abort(void)
{
    struct shell_update_flow f;

    shell_update_flow_init(&f);
    shell_update_begin_download(&f);
    shell_update_progress(&f, "download", 25);
    shell_update_pause(&f);
    assert(f.phase == SHELL_UPDATE_PAUSED);
    assert(!f.modal_open);
    assert(!shell_update_busy(&f));
    assert(strcmp(f.step, "paused") == 0);
    shell_update_progress(&f, "download", 80);
    assert(f.percent == 25); /* progress ignored while paused */
    shell_update_resume(&f);
    assert(f.phase == SHELL_UPDATE_DOWNLOADING);
    assert(strcmp(f.step, "download") == 0);
    shell_update_progress(&f, "download", 80);
    assert(f.percent == 80);
    shell_update_abort(&f);
    assert(f.phase == SHELL_UPDATE_IDLE);
    assert(!f.modal_open);
    assert(f.version[0] == '\0');
}

int
main(void)
{
    test_happy_path();
    test_up_to_date_clears_offer();
    test_check_error_clears_offer();
    test_download_error_keeps_version();
    test_apply_error_keeps_version();
    test_duplicate_and_idle_guards();
    test_reason_fallback();
    test_pause_resume_abort();

    printf("update_flow: ok\n");
    return 0;
}

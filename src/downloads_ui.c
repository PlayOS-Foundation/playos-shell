/**
 * downloads_ui.c — shared download-queue action list/apply helpers (S119)
 *
 * Game items follow the single-worker queue rules (QUEUED/ACTIVE have no
 * pause/stop); System update items keep Pause/Resume/Stop/Remove delegating
 * to the existing update flow contracts.
 *
 * SPDX-License-Identifier: MIT
 */
#include "downloads_ui.h"
#include "shell.h"
#include "shell_strings.h"
#include "update_flow.h"

#include <stdio.h>
#include <string.h>

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

int
shell_dl_action_list(const struct shell_download_item *it,
                     enum shell_dl_action *ids, const char **labels, int max)
{
    int n = 0;
    int is_update;

    if (!it || max <= 0)
        return 0;
    is_update = (strcmp(it->kind, "update") == 0 ||
                 strcmp(it->id, "update") == 0);
    if (is_update) {
        if (it->state == SHELL_DOWNLOAD_ACTIVE) {
            if (n < max) { ids[n] = SHELL_DL_ACT_PAUSE; labels[n++] = "Pause"; }
        } else if (it->state == SHELL_DOWNLOAD_PAUSED) {
            if (n < max) { ids[n] = SHELL_DL_ACT_RESUME; labels[n++] = "Resume"; }
        }
        if ((it->state == SHELL_DOWNLOAD_ACTIVE ||
             it->state == SHELL_DOWNLOAD_PAUSED) && n < max) {
            ids[n] = SHELL_DL_ACT_STOP; labels[n++] = "Stop";
        }
        if (n < max) { ids[n] = SHELL_DL_ACT_REMOVE; labels[n++] = "Remove"; }
        return n;
    }

    /* Store game items: one worker request, no cancel API. */
    switch (it->state) {
    case SHELL_DOWNLOAD_ACTIVE:
        break; /* progress only; no pause/stop/remove */
    case SHELL_DOWNLOAD_QUEUED:
        if (n < max) { ids[n] = SHELL_DL_ACT_REMOVE; labels[n++] = "Remove"; }
        break;
    case SHELL_DOWNLOAD_PAUSED:
    case SHELL_DOWNLOAD_FAILED:
    case SHELL_DOWNLOAD_STOPPED:
        if (n < max) { ids[n] = SHELL_DL_ACT_RETRY; labels[n++] = "Retry"; }
        if (n < max) { ids[n] = SHELL_DL_ACT_REMOVE; labels[n++] = "Remove"; }
        break;
    case SHELL_DOWNLOAD_COMPLETED:
        if (n < max) { ids[n] = SHELL_DL_ACT_REMOVE; labels[n++] = "Remove"; }
        break;
    default:
        break;
    }
    return n;
}

void
shell_dl_apply_action(struct playos_shell *s,
                      const struct shell_download_item *it,
                      enum shell_dl_action act)
{
    char id[64];
    int is_update;

    if (!s || !it)
        return;
    snprintf(id, sizeof(id), "%s", it->id);
    is_update = (strcmp(it->kind, "update") == 0 ||
                 strcmp(it->id, "update") == 0);

    switch (act) {
    case SHELL_DL_ACT_PAUSE: {
        bool ok = true;
#ifdef PLAYOS_TRUSTED_IPC
        if (is_update && playos_trusted_pause_download(-1) != 0)
            ok = false;
#endif
        if (ok && shell_downloads_pause(&s->downloads, id, s->elapsed_time)) {
            if (is_update)
                shell_update_pause(&s->update_flow);
            shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_PAUSED));
        } else {
            shell_set_toast(s, shell_str(SHELL_STR_COULD_NOT_PAUSE_DOWNLOAD));
        }
        break;
    }
    case SHELL_DL_ACT_RESUME: {
        bool ok = true;
#ifdef PLAYOS_TRUSTED_IPC
        if (is_update && playos_trusted_start_download(-1, NULL) != 0)
            ok = false;
#endif
        if (ok && shell_downloads_resume(&s->downloads, id, s->elapsed_time)) {
            if (is_update)
                shell_update_resume(&s->update_flow);
            shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_RESUMED));
        } else {
            shell_set_toast(s, shell_str(SHELL_STR_COULD_NOT_RESUME_DOWNLOAD));
        }
        break;
    }
    case SHELL_DL_ACT_STOP: {
#ifdef PLAYOS_TRUSTED_IPC
        if (is_update)
            (void)playos_trusted_stop_download(-1);
#endif
        if (shell_downloads_stop(&s->downloads, id, s->elapsed_time)) {
            if (is_update)
                shell_update_abort(&s->update_flow);
            shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_STOPPED));
        }
        break;
    }
    case SHELL_DL_ACT_RETRY: {
        if (!is_update) {
            if (shell_downloads_requeue(&s->downloads, id, s->elapsed_time)) {
                shell_store_kick_queue(s);
                shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_QUEUED));
            } else {
                shell_set_toast(s, shell_str(SHELL_STR_COULD_NOT_RETRY_DOWNLOAD));
            }
        }
        break;
    }
    case SHELL_DL_ACT_REMOVE: {
        bool was_live = (it->state == SHELL_DOWNLOAD_ACTIVE ||
                         it->state == SHELL_DOWNLOAD_PAUSED);
#ifdef PLAYOS_TRUSTED_IPC
        if (is_update && was_live)
            (void)playos_trusted_stop_download(-1);
#endif
        if (is_update && was_live)
            shell_update_abort(&s->update_flow);
        if (!is_update && it->state == SHELL_DOWNLOAD_ACTIVE) {
            shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_IS_ACTIVE));
            break;
        }
        shell_downloads_remove(&s->downloads, id);
        shell_set_toast(s, shell_str(SHELL_STR_DOWNLOAD_REMOVED));
        break;
    }
    default:
        break;
    }
}

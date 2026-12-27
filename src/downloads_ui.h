/**
 * downloads_ui.h — shared download-queue action list/apply helpers (S119)
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_DOWNLOADS_UI_H
#define PLAYOS_DOWNLOADS_UI_H

#include "downloads.h"

struct playos_shell;

enum shell_dl_action {
    SHELL_DL_ACT_PAUSE = 0,
    SHELL_DL_ACT_RESUME,
    SHELL_DL_ACT_STOP,
    SHELL_DL_ACT_REMOVE,
    SHELL_DL_ACT_RETRY
};

/* Fill action ids/labels for `it` (game vs update semantics). Returns count. */
int shell_dl_action_list(const struct shell_download_item *it,
                         enum shell_dl_action *ids, const char **labels,
                         int max);

/* Apply an action to `it`'s item id (game retry/remove or update actions). */
void shell_dl_apply_action(struct playos_shell *s,
                           const struct shell_download_item *it,
                           enum shell_dl_action act);

#endif /* PLAYOS_DOWNLOADS_UI_H */

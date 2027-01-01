/**
 * shell_screen_state.c — owned plain-C screen state reset hooks (Sprint 70)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_screen_state.h"

#include <stdlib.h>
#include <string.h>

void
shell_home_state_reset(struct shell_home_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_library_view_state_reset(struct shell_library_view_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_system_view_state_reset(struct shell_system_view_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_network_state_reset(struct shell_network_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    st->scan_pid = -1;
    st->scan_fd = -1;
}

void
shell_splash_state_reset(struct shell_splash_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_users_state_reset(struct shell_users_state *st)
{
    if (!st)
        return;
    free(st->users);
    memset(st, 0, sizeof(*st));
}

void
shell_gallery_state_reset(struct shell_gallery_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_about_state_reset(struct shell_about_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_storage_state_reset(struct shell_storage_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    storage_model_reset(&st->card);
}

void
shell_account_state_reset(struct shell_account_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    st->osk_purpose = 0;
}

void
shell_account_register_state_reset(struct shell_account_register_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_time_state_reset(struct shell_time_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_media_state_reset(struct shell_media_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_profile_state_reset(struct shell_profile_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_input_state_reset(struct shell_input_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_trophy_state_reset(struct shell_trophy_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    st->scope_game = -1;
}

void
shell_leaderboard_state_reset(struct shell_leaderboard_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
}

void
shell_store_state_reset(struct shell_store_state *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    st->active_source = -1;
}

void
shell_store_detail_state_reset(struct shell_store_detail_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_store_sources_state_reset(struct shell_store_sources_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

void
shell_store_downloads_state_reset(struct shell_store_downloads_state *st)
{
    if (st)
        memset(st, 0, sizeof(*st));
}

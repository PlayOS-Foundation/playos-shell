/**
 * shell_screen_state.h — plain-C screen controller state owned by playos_shell
 * (Sprint 70)
 *
 * No raylib.h / shell.h types: GPU handles and process resource caches stay in
 * their owning render/asset modules. Reset hooks are implemented in
 * src/shell_screen_state.c.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_SCREEN_STATE_H
#define PLAYOS_SHELL_SCREEN_STATE_H

#include <stdbool.h>
#include <sys/types.h>
#include <time.h>

#include "gallery_scan.h"
#include "gamepad_db.h"
#include "playos/playos_input.h"
#include "cloud_models.h"

#define SHELL_GALLERY_MAX         512
#define SHELL_GALLERY_PER_PAGE    6
#define SHELL_GALLERY_MAX_ALBUMS  64

struct user_entry {
    char      id[33];
    char      name[65];
    char      color[16];
    long long created_at;
    long long last_active_at;
};

struct shell_home_state {
    int    list[64];
    int    count;
    int    tile;
    float  tile_pos;
    float  scroll;
    float  scroll_target;
    int    focus;
    int    sub;
    int    nav;
    long   play_seconds;
    long   last_epoch;
    int    meta_game;
    float  title_alpha;
    bool   initialized;
};

struct shell_library_view_state {
    int filter;
    int cursor;
    int pending_filter;
    int sidebar_open;
};

struct shell_system_view_state {
    int cursor;
    float scroll;   /* S114: vertical scroll offset for the System/Power grid */
};

struct shell_net_ap {
    char ssid[64];
    char security[16];
    int  dbm;
    int  saved;
};

struct shell_network_state {
    struct shell_net_ap ap[32];
    int    count;
    int    cursor;              /* AP cursor kept for OSK/attempt context */
    int    visible;

    int    scanning;
    int    have_scanned;
    double next_scan;

    /* link state, polled from NetworkStatus */
    char   state[24];
    char   ssid[64];
    char   ip[64];
    char   lan_ip[64];
    double next_status;

    /* passphrase entry (system OSK owns the keyboard) */
    int    kb_open;
    int    osk_req;
    char   pass[64];
    int    pass_len;
    struct shell_net_ap pass_ap; /* AP the passphrase belongs to */

    char   message[96];
    char   last_message[96];
    double message_at;
    int    message_error;

    int    attempt_active;
    int    attempt_failed;
    int    attempt_got_connecting;
    double attempt_started;
    double attempt_deadline;
    char   attempt_ssid[64];

    pid_t  scan_pid;
    int    scan_fd;
    char   scan_buf[16384];
    size_t scan_len;

    char   forget_pending[64];
    double forget_deadline;
    double link_next;

    int    view_cursor;
    int    view_top;
    int    view_tab;           /* S78 Network tabs: 0 Overview, 1 Wi-Fi,
                                  2 Downloads, 3 Cloud & Remote */
    int    view_card;          /* focused Overview service card (0..3) */

    int    dl_cursor;          /* selected Downloads queue row */
    int    dl_top;             /* first visible Downloads queue row */
    int    dl_actions;         /* Right opened the selected row's actions */
    int    dl_action;          /* highlighted action index */
};

struct shell_splash_state {
    bool   active;
    bool   fading;
    double started_at;
    double fade_started_at;
};

struct shell_users_state {
    struct user_entry *users;
    int    count;
    int    cap;
    char   active[33];
    int    cursor;
    float  pos;
    int    mode;
    int    manage_cursor;
    int    delete_cursor;
    int    power_cursor;
    int    power_confirm;
    int    color_cursor;
    int    pending_create;
    char   pending_name[65];
    char   target_id[33];
    char   target_name[65];
    char   target_color[16];
    int    osk_open;
    int    osk_purpose;
    char   osk_text[PLAYOS_TEXT_MAX];
    char   message[160];
    double message_until;
};

struct shell_gallery_state {
    char   dir[360];
    struct gallery_entry entries[SHELL_GALLERY_MAX];
    int    count;
    int    cursor;
    int    truncated;
    int    viewing;
    char   scope[GALLERY_ALBUM_NAME_MAX];
    char   albums[SHELL_GALLERY_MAX_ALBUMS][GALLERY_ALBUM_NAME_MAX];
    int    album_count;
    int    modal;
    int    album_cursor;
    int    move_cursor;
    char   album_target[GALLERY_ALBUM_NAME_MAX];
    int    confirm_kind;
    int    osk_open;
    int    osk_purpose;
    int    osk_then_move;
    char   osk_text[PLAYOS_TEXT_MAX];
    char   message[160];
    double message_until;
};

#define SHELL_ACCOUNT_PHASE_CHECKING   0
#define SHELL_ACCOUNT_PHASE_UNLINKED   1
#define SHELL_ACCOUNT_PHASE_CODE       2
#define SHELL_ACCOUNT_PHASE_LINKED     3
#define SHELL_ACCOUNT_PHASE_REAUTH     4
#define SHELL_ACCOUNT_PHASE_ERROR      5

struct shell_account_state {
    int    phase;
    int    error_code;
    char   code[16];
    char   url[256];
    char   account_name[96];
    char   email[128];
    char   password[128];
    int    osk_open;
    int    osk_purpose;      /* 1 email, 2 password */
    int    confirm_unlink;
    int    focus;            /* focused action row in the OpenXMB list */
    double next_poll;
    double deadline;
    double next_state;
    double message_until;
    char   message[160];
    int    message_error;
};

#define SHELL_REG_STEP_EMAIL       0
#define SHELL_REG_STEP_USERNAME    1
#define SHELL_REG_STEP_PASSWORD    2
#define SHELL_REG_STEP_CONFIRM     3
#define SHELL_REG_STEP_REVIEW      4
#define SHELL_REG_STEP_SUBMITTING  5

struct shell_account_register_state {
    int    step;
    int    osk_open;
    int    osk_field;        /* 0 email, 1 username, 2 password, 3 confirm */
    char   email[128];
    char   username[65];
    char   password[128];
    char   confirm[128];
    int    terms;
    int    review_focus;     /* 0 email, 1 username, 2 password, 3 terms, 4 create */
    char   error[160];
    int    submit_pending;
};

struct shell_about_state {
    char version[64];
    char spec[32];
    char shell[32];
    char model[96];
    char os[96];
    char kernel[96];
    unsigned long long free_mb;
    unsigned long long total_mb;
};

struct shell_time_state {
    int    sel;
    int    synced;
    char   source[16];
    char   status[96];
    char   zone[40];
    int    busy;
    double poll_next;
    int    polls;
    int    editing;
    int    field;
    struct tm edit;
    int    picking;
    int    pick_sel;
    int    pick_top;
};

struct shell_media_state {
    int    tile;                /* selected media tile 0..6 */
    float  tile_pos;            /* eased tile selection */
    int    focus;               /* 0 = tiles, 1 = quick subcards */
    int    sub;                 /* selected subcard 0..2 */
    bool   initialized;
};

struct shell_profile_state {
    char   handle[48];
    char   member_since[32];
    long   total_seconds;
    bool   toggles[3];
    int    focus;               /* 0 edit, 1 switch, 2..4 privacy toggles */
    bool   initialized;
};

struct shell_trophy_state {
    int    scope_game;          /* -1 = all installed games, else game index */
    int    cursor;
    int    scroll;
    int    count;
    struct cloud_ach_item items[CLOUD_MAX_ACHIEVEMENTS];
    int    unlocked_count;
    int    points_total;
    int    points_earned;
    int    linked;
    int    offline;
    int    refreshing;
    int    error;
    int    generation;
    char   status[96];
    char   message[128];
    /* global overview (scope_game == -1) */
    int    summary_count;
    char   summary_names[64][128];
    struct cloud_game_summary summaries[64];
    /* unlock markers (S113) */
    int    new_count;
    char   new_ids[64][65];
};

struct shell_leaderboard_state {
    int    game_index;
    int    board_index;
    int    cursor;
    int    scroll;
    int    nboards;
    struct cloud_board_def boards[CLOUD_MAX_BOARDS];
    int    nlocal;
    struct cloud_local_board local[CLOUD_MAX_BOARDS];
    int    linked;
    int    offline;
    int    refreshing;
    int    error;
    int    generation;
    int    have_view;
    struct cloud_leader_view view;
    char   status[96];
    char   message[128];
};

struct shell_input_state {
    struct playos_db_remap db_remap;
    int db_from;
};

void shell_home_state_reset(struct shell_home_state *st);
void shell_library_view_state_reset(struct shell_library_view_state *st);
void shell_system_view_state_reset(struct shell_system_view_state *st);
void shell_network_state_reset(struct shell_network_state *st);
void shell_splash_state_reset(struct shell_splash_state *st);
void shell_users_state_reset(struct shell_users_state *st);
void shell_gallery_state_reset(struct shell_gallery_state *st);
void shell_about_state_reset(struct shell_about_state *st);
void shell_account_state_reset(struct shell_account_state *st);
void shell_account_register_state_reset(struct shell_account_register_state *st);
void shell_time_state_reset(struct shell_time_state *st);
void shell_media_state_reset(struct shell_media_state *st);
void shell_profile_state_reset(struct shell_profile_state *st);
void shell_input_state_reset(struct shell_input_state *st);
void shell_trophy_state_reset(struct shell_trophy_state *st);
void shell_leaderboard_state_reset(struct shell_leaderboard_state *st);

#endif /* PLAYOS_SHELL_SCREEN_STATE_H */

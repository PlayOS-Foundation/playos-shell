/**
 * shell.h — PlayOS Shell central state and screen definitions
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_H
#define PLAYOS_SHELL_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "playos/playos_input.h"
#include "library_view.h"
#include "settings.h"
#include "update_flow.h"
#include "downloads.h"
#include "shell_screen_state.h"
#include "bt_model.h"
#include "io_util.h"
#include "shell_probe.h"
#include "fd_table.h"
#include "input_script.h"

/* S14 P4 tunables */
#define PLAYOS_INPUT_ACTIVE_S          0.6   /* keep full rate this long after input */
#define PLAYOS_SCREEN_CHANGE_FULL_RATE_S 0.7 /* ... and after a screen change */
/* Idle ceiling: 1 fps. The main loop blocks in poll() on input/event fds in
 * between, so a button press wakes the shell immediately; the slow tick only
 * keeps the clock/battery HUD fresh without waking the GPU at 8 fps. */
#define PLAYOS_IDLE_FRAME_INTERVAL     1.0
#include "playos/playos_power.h"
#include "playos/playos_display.h"

struct cloud_worker;
struct shell_ui_audio;
struct shell_capture;
/* Forward declaration: bound by the Raylib PlayOS backend (rcore_playos.c)
 * and consumed by main.c for the trusted-shell registration handshake. */
struct playos_manager_v1;

/* ── Screen enum ─────────────────────────────────────────────────────── */

enum playos_screen {
    SCREEN_HOME,
    SCREEN_GAME_DETAIL,
    SCREEN_SETTINGS,
    SCREEN_ABOUT,         /* S33: build/device information */
    SCREEN_TIME,          /* S47: date & time (clock status, sync, offset) */
    SCREEN_GALLERY,       /* S38: screenshot gallery */
    SCREEN_RECOVERY,
    SCREEN_INSTALLER,     /* S14-T10: app-style install front-end */
    SCREEN_USERS,         /* S21: local user picker ("Who's using this console?") */
    SCREEN_LIBRARY,       /* S69: OpenXMB Game Library */
    SCREEN_NETWORK,       /* S71: OpenXMB Network */
    SCREEN_SYSTEM,        /* S71: OpenXMB System & Power */
    SCREEN_STORE,         /* S119: OpenXMB PlayOS Store catalog */
    SCREEN_STORE_DETAIL,  /* S119: Store item detail/actions */
    SCREEN_STORE_SOURCES, /* S119: Store sources management */
    SCREEN_STORE_DOWNLOADS, /* S119: Store download queue */
    SCREEN_PROFILE,       /* OpenXMB User Profile (Stitch) */
    SCREEN_MEDIA,         /* OpenXMB Media launcher (Stitch Media) */
    SCREEN_ACCOUNT,       /* S25/S101: PlayOSUniverse account (OpenXMB screen) */
    SCREEN_ACCOUNT_REGISTER, /* S101: on-device PlayOSUniverse registration wizard */
    SCREEN_TROPHIES,      /* S113: PlayOSUniverse trophies/achievements */
    SCREEN_LEADERBOARD,   /* S113: per-game leaderboards */
    SCREEN_DEVELOPER,     /* S114: dev-image Developer Companion */
    SCREEN_STORAGE,       /* S140: Storage & Saves — internal storage + microSD */
    SCREEN_COUNT          /* count sentinel; not a screen */
};

/* S33: persisted status-bar styles. */
enum shell_status_bar_mode {
    SHELL_STATUS_BAR_FULL = 0,
    SHELL_STATUS_BAR_COMPACT,
    SHELL_STATUS_BAR_OFF,
    SHELL_STATUS_BAR_COUNT
};

/* Settings tab order, shared with Home's Settings entry point. */
enum playos_settings_tab {
    SHELL_TAB_DISPLAY = 0,
    SHELL_TAB_AUDIO,
    SHELL_TAB_POWER,
    SHELL_TAB_INPUT,
    SHELL_TAB_BLUETOOTH,
    SHELL_TAB_APPEARANCE,
    SHELL_TAB_COUNT
};

/* ── Reserved-button evdev nodes ────────────────────────────────────────
 * The ROG Ally splits reserved keys (Home, Command Center, Armoury Crate,
 * volume) across several "Asus Keyboard" event nodes. Open each node exactly
 * once (dedup by device path via fd_table.h) and drain them independently,
 * instead of a single fd per role that can double-open the same node and miss
 * the real volume node. */

/* ── Central shell state ─────────────────────────────────────────────── */

struct playos_shell {
    /* ── Screens ── */
    enum playos_screen current_screen;
    enum playos_screen previous_screen;
    /* S70: owned plain-C screen/input state (see shell_screen_state.h) */
    struct shell_home_state         home;
    struct shell_library_view_state library_view;
    struct shell_users_state        users;
    struct shell_gallery_state      gallery;
    struct shell_about_state        about;
    struct shell_storage_state      storage;
    struct shell_time_state         time;
    struct shell_input_state        input;
    struct shell_network_state      network;
    struct shell_system_view_state  system_view;
    struct shell_splash_state       splash;
    struct shell_profile_state      profile_ui;
    struct shell_media_state        media;
    struct shell_account_state      account_ui;
    struct shell_account_register_state account_reg_ui;
    struct shell_trophy_state       trophies;
    struct shell_leaderboard_state  leaderboard;
    struct shell_store_state        store;
    struct shell_store_detail_state store_detail;
    struct shell_store_sources_state store_sources;
    struct shell_store_downloads_state store_downloads;
    struct cloud_worker            *cloud_worker;
    /* P2-S5: raylib-aware runtime blocks (defined in main.c; shell.h stays
     * raylib-free) and the owned settings-store context. */
    struct shell_ui_audio          *ui_audio;
    struct shell_capture           *capture;
    struct shell_settings_ctx       settings_ctx;
    int    cloud_generation;      /* monotonic request generation (S113) */
    int    gd_cloud_cursor;       /* Game Detail focus: 0 launch, 1 trophies, 2 boards */
    int    gd_cloud_has_trophies;
    int    gd_cloud_has_boards;
    struct cloud_game_summary gd_cloud_summary;
    int    trophies_scope_request;
    int    trophies_scope_valid;
    bool               running;
    bool               configured;

    /* ── Desktop-hosted session (Sprint 135) ── */
    bool   session_mode;    /* StatusReport session:true or PLAYOS_SESSION=1 */
    bool   session_overlay; /* overlay process available (OSK)         */

    /* ── Local user profile (Sprint 21) ── */
    char   profile_id[33];        /* active signed-in profile id ("default", "uN", "guest") */
    char   profile_name[65];      /* display name for the status bar / UI */
    char   profile_color[16];     /* palette id */
    bool   profile_signed_in;     /* false while on the boot/switch picker */
    int    users_from_switch;     /* picker opened from System → Switch User */

    /* ── Input (evdev — trusted, keeps SYSTEM/QUICK_MENU) ── */
    int  evdev_fd;             /* Main gamepad node (face buttons, sticks) */
    int  gamepad_face_swap;    /* ROG Ally quirk: swap WEST<->NORTH on the
                                  internal controller (X/Y wired rotated) */
    int  input_inotify_fd;     /* inotify watch on /dev/input (hotplug) */
    int  input_inotify_wd;     /* watch descriptor for /dev/input */
    int  touch_fd;             /* touchscreen evdev wake fd (-1 if absent) */
    char touch_path[SHELL_FD_PATH_MAX]; /* P1-S2: path for reopen after udev churn */
    double input_reserved_retry_at; /* P1-S2: 2 s cadence for dead reserved fds */
    double input_touch_retry_at;    /* P1-S2: 2 s cadence for a dead touch fd */
    bool touch_event;          /* raw touch event drained this loop */
    bool touch_down;           /* raylib touch state edge tracking */
    float touch_down_x, touch_down_y;
    double touch_down_at;
    bool  touch_tap_pending;    /* S119 one-frame tap latch for screens */
    float touch_tap_x, touch_tap_y;
    float topbar_user_x, topbar_user_y, topbar_user_w, topbar_user_h;
    bool topbar_user_valid;
    float library_search_x, library_search_y, library_search_w, library_search_h;
    bool library_search_valid;
    bool topbar_focus;          /* top bar owns D-pad input (non-Home screens) */
    int  topbar_nav;            /* 0 Games, 1 Media, 2 Network, 3 User, 4 Settings */
    struct shell_fd_entry reserved_fds[SHELL_FD_TABLE_MAX];
    int  reserved_fd_count;    /* Number of valid entries in reserved_fds[] */
    PlayOSControllerState controller;
    PlayOSControllerState controller_prev;  /* For edge detection */
    playos_button_mask_t   buttons_pressed; /* Event-level press edges this poll.
                                               Catches press+release within one
                                               frame (fast taps) that the net
                                               state diff would otherwise drop. */
    bool   volume_up_held;       /* vendor KEY_VOLUMEUP currently held */
    bool   volume_down_held;     /* vendor KEY_VOLUMEDOWN currently held */
    bool   rear_macro_held;      /* ROG Ally rear macro M1/M2 (KEY_CUT, shared) */
    bool   rear_macro_pressed;   /* Event-level press edge this poll (fast tap) */

    /* ── Analog trigger calibration (evdev ABS_Z / ABS_RZ) ── */
    int    trigger_lt_min, trigger_lt_max;   /* Left trigger raw range */
    int    trigger_rt_min, trigger_rt_max;   /* Right trigger raw range */
    bool   trigger_lt_calibrated;
    bool   trigger_rt_calibrated;

    /* ── Analog stick calibration (evdev ABS_X/Y/RX/RY) ──
     * Indexed directly by PLAYOS_AXIS_LEFT_X..PLAYOS_AXIS_RIGHT_Y (0..3). */
    struct {
        int  min;
        int  max;
        int  flat;         /* evdev deadzone, in raw units */
        bool calibrated;
    } stick_cal[4];

    /* ── Raw evdev diagnostic (Live Input Test) ── */
    uint16_t raw_evdev_type;      /* Latest non-SYN event type */
    uint16_t raw_evdev_code;      /* Latest non-SYN event code */
    int32_t  raw_evdev_value;     /* Latest non-SYN event value */
    char     raw_evdev_dev[16];   /* Which monitored node delivered it */
    bool     raw_evdev_valid;

    /* P4-S4: dev-only scripted input (PLAYOS_DEBUG_INPUT_SCRIPT). */
    struct shell_input_script input_script;

    /* ── Output ── */
    int    output_width;
    int    output_height;
    float  dpi_scale;

    /* ── S60 visual state ── */
    double bg_anim_time;        /* driven only while busy; frozen idle */
    double bg_anim_last;        /* previous elapsed_time sample */
    bool   display_info_valid;  /* display refresh cache valid */
    int    display_refresh_hz;  /* cached refresh rate, 0 = unknown */

    /* ── Timing ── */
    struct timespec start_time;
    /* ── S14 P4: damage-driven rendering ────────────────────────────────
     * The shell used to redraw continuously (~55 fps) even when nothing
     * changed, which is wasted GPU work, heat and battery on a handheld.
     * It now redraws when something can have changed and otherwise settles
     * at PLAYOS_IDLE_FPS. Input is still polled every iteration, so latency
     * is unaffected; only the drawing is skipped. */
    double          last_input_activity;   /* elapsed_time of the last real input event */
    double          last_draw_time;        /* elapsed_time of the last completed frame */
    double          screen_change_until;   /* full-rate window after a screen change */

    double          frame_time;
    double          elapsed_time;

    /* ── Game library ── */
    int    game_count;
    char   game_ids[64][128];         /* Up to 64 games, 128-char IDs */
    char   game_names[64][128];       /* Display names from manifest.json */
    char   game_versions[64][64];     /* Versions from manifest.json */
    char   game_descriptions[64][256];/* Descriptions from manifest.json */
    bool   game_has_icon[64];         /* assets/icon.png exists and loaded */
    int    selected_game_index;
    bool   library_scanned;            /* manifest scan already performed */

    /* S33: playtime session and detail size cache. */
    char   session_game_id[128];       /* id accepted by the launch ack */
    char   game_started_id[128];       /* id whose timer is running */
    double game_started_at;            /* elapsed_time at GameStarted */
    int    game_size_index;            /* index the cached size belongs to */
    long   game_size_bytes;
    bool   game_size_valid;
    long   game_played_seconds;        /* detail: total playtime */
    long   game_last_epoch;            /* detail: last played */

    /* S35: grouped Games column, favourites and search. */
    struct library_view library;
    long   game_last_epochs[64];       /* last_epoch per game, 0 = never */
    char   favorite_ids[64][128];
    int    favorite_count;
    int    library_search_inflight;    /* system OSK owns input */
    int    library_filter_on;          /* a search filter is applied */

    /* ── Lifecycle ── */
    bool   is_suspended;
    bool   game_running;   /* a game is launched and has not yet exited */

    /* ── Power / thermal status (Sprint 9) ── */
    PlayOSPowerInfo  power_info;          /* Cached battery/temp/profile state */
    bool             power_info_valid;    /* power_info has been filled */
    struct timespec  last_status_refresh; /* Monotonic time of last refresh */

    /* ── Display brightness (Sprint 9.5) ── */
    int              display_brightness;        /* 0..100, -1 when unavailable */
    bool             display_brightness_valid;  /* display_brightness filled */
    char             hdmi_mode[16];             /* "mirror" | "external" (S40) */
    int              audio_volume_percent;      /* persisted master volume 0..100 */

    /* ── Settings cursor ── */
    int    settings_tab;            /* enum playos_settings_tab */
    int    settings_pending_tab;    /* one-shot tab request for the next enter; -1 = none */
    int    recovery_mode;           /* 1 = launched with PLAYOS_RECOVERY=1 */
    int    recovery_cursor;         /* active recovery menu item */
    int    recovery_confirm;        /* 1 = confirm modal active */
    int    recovery_log_view;       /* 1 = showing /data/log file list */
    int    recovery_log_cursor;     /* selected log file index */
    int    recovery_log_content;    /* 1 = viewing a log file's contents */
    int    recovery_log_count;      /* number of log files listed */
    char   recovery_log_files[24][96];
    long   recovery_log_sizes[24];
    long   recovery_log_mtimes[24];
    struct shell_hold_confirm recovery_hold; /* destructive confirm hold timer */
    int    recovery_hold_item;      /* 0 = factory reset, 1 = rollback */
    double recovery_scroll_next;
    int    recovery_scroll_dir;
    char   recovery_log_path[256];  /* currently open log file */
    char   recovery_log_lines[SHELL_TAIL_MAX_LINES][SHELL_TAIL_LINE_LEN];
    int    recovery_log_line_count; /* cached tail lines for draw (P1-S1) */
    float  settings_tab_scroll;     /* horizontal tab-bar scroll offset (px) */
    float  settings_content_scroll; /* vertical content scroll offset (px) */
    int    settings_appearance_cursor; /* 0 = palette, 1 = accent, ... 12 = font */
    int    settings_font_open;         /* Appearance font dropdown open */
    int    settings_font_cursor;       /* highlighted font in dropdown */
    int    settings_lang_open;         /* Appearance language dropdown open */
    int    settings_lang_cursor;       /* highlighted language in dropdown */
    int    settings_display_cursor;    /* 0 = brightness, 1 = HDMI output, 2 = panel overdrive (S98) */
    int    settings_perf_cursor;       /* S98 Performance & Power rows: 0 = profile, then battery/TDP */

    /* ── Bluetooth (Sprint 99) ── */
    int    hw_cap_bluetooth;
    int    settings_bt_cursor;      /* S115: row cursor in the Bluetooth tab */
    int    settings_bt_pair_open;
    int    settings_bt_pair_cursor;
    int    settings_bt_status_valid;
    double settings_bt_next_poll;
    double settings_bt_confirm_until;
    char   settings_bt_confirm_addr[18];
    char   settings_bt_pair_notified[160];
    char   settings_bt_last_notified[160];
    float  settings_bt_scroll;      /* S115: Bluetooth tab content scroll */
    struct bt_status settings_bt;

    /* ── Developer Companion (Sprint 114, dev images only) ── */
    int    dev_cursor;
    int    dev_status_valid;
    int    dev_supported;
    int    dev_ssh_supported;
    int    dev_ssh_enabled;
    int    dev_ssh_running;
    int    dev_devd_supported;
    int    dev_devd_enabled;
    int    dev_devd_running;
    double dev_next_poll;

    /* ── Hardware policy (Sprint 98) ── */
    int    hw_cap_battery_limit;       /* playos_device_has_capability("power.battery_limit") */
    int    hw_cap_tdp;                 /* playos_device_has_capability("power.tdp") */
    int    hw_cap_panel_overdrive;     /* playos_device_has_capability("display.panel_overdrive") */
    int    hw_battery_limit;           /* 60/80/100 (default 100) */
    char   hw_tdp_preset[16];          /* auto|low|balanced|performance */
    int    hw_panel_overdrive;         /* 0/1 */
    int    settings_hub_cursor;        /* Settings hub card 0..8 (S115: 9 cards) */
    char   settings_storage_summary[48]; /* P1-S1: cached hub storage line */
    double settings_storage_refresh_at;
    float  settings_hub_scroll;        /* S115: hub grid vertical scroll offset */
    int    settings_hub_open;          /* 1 = inside a settings area */
    int    text_scale;                 /* per-user typography percent 100..120 */

    /* ── Status bar (persisted appearance option) ── */
    int    status_bar_mode;         /* enum shell_status_bar_mode */
    bool   status_time;             /* show Time in status bar */
    bool   status_wifi;             /* show Wi-Fi in status bar */
    bool   status_battery;          /* show Battery in status bar */
    bool   status_profile;          /* show Perf profile in status bar */
    bool   status_hz;               /* show Refresh Hz in status bar */
    bool   waves_stars;             /* ambient XMB waves + star particles */
    bool   reduce_motion;           /* disable easing/scale animations */
    bool   ui_sounds;               /* navigation tones enabled */
    /* ── Selectable rows (System tab) ── */
    int    settings_power_cursor;   /* 0 = Screenshot, 1 = Power Off, 2 = Restart,
                                       3 = Check for Update, 4 = Apply Update,
                                       5 = Restart to Apply */
    bool   power_confirm;           /* confirmation dialog active */
    struct shell_hold_confirm power_hold; /* power/update-restart confirm hold */

    /* ── Screenshot (COMMAND reserved button) ── */
    bool   screenshot_enabled;      /* capture on reserved button when true */
    bool   screenshot_pending;      /* one-frame request to capture */
    bool   screenshot_ok;           /* last capture result */
    double screenshot_flash_until;  /* elapsed_time until toast/thumb hides */
    double screenshot_debounce_until; /* ignore repeat presses until then */

    /* ── Software update (Sprint 11; flow in S23.4) ── */
    char   update_bundle_path[512]; /* selected *.playosb from /data/updates */
    bool   update_bundle_found;     /* a single update bundle was found */
    struct shell_update_flow update_flow; /* check/download/stage/apply state */
    struct shell_downloads   downloads;   /* shared Downloads queue */
    char   boot_slot[16];           /* boot.json active slot 'a'/'b' or unknown */
    char   boot_slot_health[16];    /* active slot health, or "unknown" */
    char   boot_slot_version[64];   /* active slot version, or "unknown" */
    bool   update_restart_confirm;  /* "Restart to apply update?" modal active */
    bool   install_payload_present; /* S13.7: playos-a payload found on boot medium */

    /* ── P1-S1: async probes (no render-thread I/O or mount) ── */
    struct shell_probe probe_update_bundle;
    struct shell_probe probe_install_payload;
    struct shell_probe probe_installer_disks;
    unsigned update_bundle_gen;
    unsigned install_payload_gen;
    unsigned installer_disks_gen;
    bool   update_bundle_scanning;
    bool   install_payload_checking;
    bool   install_payload_nav_pending;
    bool   installer_scanning;
    bool   offline_check_pending;
    char   offline_check_version[64];
    char   offline_check_reason[64];
    long long offline_check_size;

    /* ── Installer front-end (S14-T10) ──────────────────────────────────
     * The shell shows the app-styled disk picker and the destructive confirm;
     * init then hands the chosen disk to the installer (PLAYOS_INSTALL_TARGET)
     * so the destructive phase starts without asking again. */
#define SHELL_INSTALLER_MAX_DISKS 8

/* Install stages (S14.5-T4): the picker/confirm the user drives, then the three
 * stages the worker's events move us through. */
#define SHELL_INSTALL_IDLE      0
#define SHELL_INSTALL_PROGRESS  1
#define SHELL_INSTALL_COMPLETE  2
#define SHELL_INSTALL_ERROR     3

/* The end-state cards ignore input for this long after appearing, so a button
 * that was already held when the install finished cannot skip them. */
#define INSTALL_CARD_HOLD_OFF   1.0
    char   installer_path[SHELL_INSTALLER_MAX_DISKS][80];   /* /dev/nvme0n1 */
    char   installer_label[SHELL_INSTALLER_MAX_DISKS][96];  /* model + size  */
    int    installer_count;
    int    installer_cursor;
    bool   installer_confirm;       /* hold-A confirmation stage active */
    struct shell_hold_confirm installer_hold; /* installer confirm hold */

    /* S14.5-T4: the shell draws the install itself - no second fullscreen app.
     * The worker reports progress over the trusted socket and init relays it. */
    int    install_stage;           /* SHELL_INSTALL_* */
    double install_stage_since;     /* elapsed_time the stage was entered */
    int    install_step;            /* 0-based step the worker is on */
    int    install_count;           /* steps in total */
    int    install_percent;
    char   install_step_name[64];
    char   install_error[192];
    char   installer_payload_dev[64]; /* the partition the payload was found on
                                       * (content-verified by the payload check) */

    /* ── Transient toast (Sprint 11) ── */
    char   toast_msg[256];          /* message shown while toast_until active */
    double toast_until;             /* elapsed_time until toast hides */

    /* ── (ipc_fd removed — per-call connect/launch/disconnect pattern) ── */
};

/* P2-S3: single motion gate for easing/animation (NULL is disabled). */
static inline bool
shell_motion_enabled(const struct playos_shell *s)
{
    return s && !s->reduce_motion;
}

/* ── Lifecycle (defined in main.c) ──────────────────────────────────── */

void shell_handle_lifecycle(struct playos_shell *s);

/* ── Shared empty state (defined in main.c) ───────────────────────────── */

void shell_draw_empty_state(struct playos_shell *s, const char *title,
                            const char *detail, const char *hint);

/* ── Transient toast + boot slot (defined in main.c) ─────────────────── */

void shell_set_toast(struct playos_shell *s, const char *msg);
void shell_toast_push(struct playos_shell *s, const char *msg, double seconds);
void shell_refresh_boot_slot(struct playos_shell *s);

/* Navigation tones (defined in main.c; no-op when UI sounds are disabled). */
enum shell_ui_tone {
    SHELL_TONE_MOVE = 0,
    SHELL_TONE_CONFIRM,
    SHELL_TONE_BACK,
    SHELL_TONE_ERROR
};
void shell_ui_tone_play(struct playos_shell *s, enum shell_ui_tone tone);
void shell_ui_sounds_set_enabled(struct playos_shell *s, bool enabled);

/* ── Screen switching (defined in main.c) ───────────────────────────────
 * Sets previous/current screen and runs the target's screen_*_enter logic.
 * Every screen transition goes through this, so the state machine and the
 * enter-time data loading (library scan, Wi-Fi scan, ...) stay in one place. */
void shell_switch_screen(struct playos_shell *s, enum playos_screen screen);
void shell_topbar_focus_enter(struct playos_shell *s);
int  shell_topbar_selected_nav(const struct playos_shell *s);

/* ── Screen functions (defined in screen_*.c) ────────────────────────── */

void screen_home_enter(struct playos_shell *s);
void screen_home_update(struct playos_shell *s);
void screen_home_draw(struct playos_shell *s);
bool screen_home_busy(const struct playos_shell *s);
bool screen_home_hud_owns(const struct playos_shell *s);

void screen_library_view_set_filter(struct playos_shell *s, int filter);
void screen_library_view_enter(struct playos_shell *s);
void screen_library_view_update(struct playos_shell *s);
void screen_library_view_draw(struct playos_shell *s);
bool screen_library_view_hud_owns(const struct playos_shell *s);

void screen_network_view_enter(struct playos_shell *s);
void screen_network_view_update(struct playos_shell *s);
void screen_network_view_draw(struct playos_shell *s);
bool screen_network_view_hud_owns(const struct playos_shell *s);

void screen_system_view_enter(struct playos_shell *s);
void screen_system_view_update(struct playos_shell *s);
void screen_system_view_draw(struct playos_shell *s);
bool screen_system_view_hud_owns(const struct playos_shell *s);

void screen_library_load(struct playos_shell *s, bool force);
long screen_library_game_size(const char *id);

/* S35: grouped view, favourites and search (defined in screen_library.c). */
void library_view_rebuild(struct playos_shell *s);
void library_search_start(struct playos_shell *s);
void library_search_poll(struct playos_shell *s);
int  library_search_active(const struct playos_shell *s);
void library_search_clear(struct playos_shell *s);
int  library_is_favorite(const struct playos_shell *s, int game_index);
void library_favorite_toggle(struct playos_shell *s, int game_index);
bool screen_library_draw_icon(struct playos_shell *s, int index,
                              float x, float y, float size, float alpha);
int  screen_library_find_index(const struct playos_shell *s, const char *app_id);

void screen_game_detail_enter(struct playos_shell *s);
void screen_game_detail_update(struct playos_shell *s);
void screen_game_detail_draw(struct playos_shell *s);

void screen_settings_enter(struct playos_shell *s);
void screen_settings_update(struct playos_shell *s);
void screen_settings_draw(struct playos_shell *s);
bool screen_settings_hud_owns(const struct playos_shell *s);

/* S119: PlayOS Store screens. */
void screen_store_enter(struct playos_shell *s);
void screen_store_update(struct playos_shell *s);
void screen_store_draw(struct playos_shell *s);
bool screen_store_hud_owns(const struct playos_shell *s);
bool screen_store_busy(const struct playos_shell *s);

void screen_store_detail_enter(struct playos_shell *s);
void screen_store_detail_update(struct playos_shell *s);
void screen_store_detail_draw(struct playos_shell *s);
bool screen_store_detail_hud_owns(const struct playos_shell *s);
bool screen_store_detail_busy(const struct playos_shell *s);

void screen_store_sources_enter(struct playos_shell *s);
void screen_store_sources_update(struct playos_shell *s);
void screen_store_sources_draw(struct playos_shell *s);
bool screen_store_sources_hud_owns(const struct playos_shell *s);
bool screen_store_sources_busy(const struct playos_shell *s);

void screen_store_downloads_enter(struct playos_shell *s);
void screen_store_downloads_update(struct playos_shell *s);
void screen_store_downloads_draw(struct playos_shell *s);
bool screen_store_downloads_hud_owns(const struct playos_shell *s);
bool screen_store_downloads_busy(const struct playos_shell *s);

/* S119: Store runtime (store_runtime.c). */
void shell_store_init(struct playos_shell *s);
void shell_store_tick(struct playos_shell *s);
int  shell_store_busy(const struct playos_shell *s);
void shell_store_enter(struct playos_shell *s);
void shell_store_load_sources(struct playos_shell *s);
void shell_store_load_items(struct playos_shell *s);
const PlayOSStoreSource *shell_store_active_source(
    const struct playos_shell *s);
void shell_store_select_source(struct playos_shell *s, int index, int refresh);
void shell_store_refresh_active(struct playos_shell *s);
void shell_store_retry(struct playos_shell *s);
void shell_store_kick_queue(struct playos_shell *s);
int  shell_store_start_action(struct playos_shell *s,
                              const PlayOSStoreItem *it, const char *action);
int  shell_store_start_uninstall(struct playos_shell *s, const char *app_id);
void shell_store_detail_primary(struct playos_shell *s);
void shell_store_open_detail(struct playos_shell *s, const char *app_id);
void shell_store_open_downloads(struct playos_shell *s,
                                enum playos_screen origin);
int  shell_store_add_source_api(struct playos_shell *s,
                                const PlayOSStoreSource *src);
int  shell_store_remove_source_api(struct playos_shell *s,
                                   const char *store_id);

/* S119: one-frame touch tap consumer (main.c); returns 1 and consumes the
 * latch when the tap point lies inside the rectangle. */
int shell_input_touch_tap(struct playos_shell *s,
                          float x, float y, float w, float h);

/* OpenXMB User Profile screen (Stitch). */
void screen_profile_enter(struct playos_shell *s);
void screen_profile_update(struct playos_shell *s);
void screen_profile_draw(struct playos_shell *s);
bool screen_profile_hud_owns(const struct playos_shell *s);

/* OpenXMB Media screen (Stitch Media). */
void screen_media_enter(struct playos_shell *s);
void screen_media_update(struct playos_shell *s);
void screen_media_draw(struct playos_shell *s);
bool screen_media_busy(const struct playos_shell *s);
bool screen_media_hud_owns(const struct playos_shell *s);

/* S33: build and device information (rail-less panel). */
void screen_time_enter(struct playos_shell *s);
void screen_time_update(struct playos_shell *s);
void screen_time_draw(struct playos_shell *s);

void screen_about_enter(struct playos_shell *s);
void screen_about_update(struct playos_shell *s);
void screen_about_draw(struct playos_shell *s);

/* Sprint 140: Storage & Saves (internal storage + removable microSD card). */
void screen_storage_enter(struct playos_shell *s);
void screen_storage_update(struct playos_shell *s);
void screen_storage_draw(struct playos_shell *s);

/* Sprint 114: Developer Companion (dev images only). */
int  screen_developer_available(void);
void screen_developer_enter(struct playos_shell *s);
void screen_developer_update(struct playos_shell *s);
void screen_developer_draw(struct playos_shell *s);
bool screen_developer_hud_owns(const struct playos_shell *s);

/* Sprint 25: PlayOSUniverse account panel (System -> Account). */
void screen_account_enter(struct playos_shell *s);
void screen_account_update(struct playos_shell *s);
void screen_account_draw(struct playos_shell *s);
bool screen_account_hud_owns(const struct playos_shell *s);
void screen_account_register_enter(struct playos_shell *s);
void screen_account_register_update(struct playos_shell *s);
void screen_account_register_draw(struct playos_shell *s);

/* S113: PlayOSUniverse trophies and leaderboards screens. */
void screen_trophies_enter(struct playos_shell *s);
void screen_trophies_update(struct playos_shell *s);
void screen_trophies_draw(struct playos_shell *s);
bool screen_trophies_hud_owns(const struct playos_shell *s);
bool screen_trophies_busy(const struct playos_shell *s);
void screen_leaderboard_enter(struct playos_shell *s);
void screen_leaderboard_update(struct playos_shell *s);
void screen_leaderboard_draw(struct playos_shell *s);
bool screen_leaderboard_hud_owns(const struct playos_shell *s);
bool screen_leaderboard_busy(const struct playos_shell *s);
struct cloud_worker *shell_cloud_worker(struct playos_shell *s);
void shell_cloud_worker_shutdown(struct playos_shell *s);
bool screen_account_register_hud_owns(const struct playos_shell *s);

/* S38: screenshot gallery (rail-less panel). */
void screen_gallery_enter(struct playos_shell *s);
void screen_gallery_update(struct playos_shell *s);
void screen_gallery_draw(struct playos_shell *s);

/* S14 P4: true when the visible settings tab must render at full rate
 * (the Live Input Test diagnostic). */
bool screen_settings_wants_full_rate(const struct playos_shell *s);

/* Settings logic helpers (defined in screen_settings.c). */
int  settings_adjust_brightness(struct playos_shell *s, int delta);

/* P1-S1: async I/O probes (defined in shell_probes.c). */
void shell_probes_init(struct playos_shell *s);
void shell_probes_tick(struct playos_shell *s);
bool shell_probes_busy(struct playos_shell *s);
void shell_probes_shutdown(struct playos_shell *s);
bool shell_probe_request_update_bundle(struct playos_shell *s);
bool shell_probe_request_install_payload(struct playos_shell *s);
bool shell_probe_request_installer_disks(struct playos_shell *s);

/* ── Network logic layer (defined in screen_network.c, S71) ─────────────
 * State lives in s->network (shell_network_state); the OpenXMB Network view
 * drives the scan/status/connect/OSK operations. */
struct net_ap_view {
    char ssid[64];
    char security[16];
    int  dbm;
    int  saved;             /* S48: stored profile exists */
};

void net_enter(struct playos_shell *s); /* cancel scan, reset state, scan */
int  net_ap_count(struct playos_shell *s);
void net_ap_get(struct playos_shell *s, int i, struct net_ap_view *out);
int  net_current_saved(struct playos_shell *s);
void net_forget(struct playos_shell *s, const char *ssid);
int  net_forget_pending(struct playos_shell *s);
int  net_scanning(struct playos_shell *s);
int  net_have_scanned(struct playos_shell *s);
const char *net_state(struct playos_shell *s);
const char *net_ssid(struct playos_shell *s);
const char *net_ip(struct playos_shell *s);
const char *net_lan_ip(struct playos_shell *s);
const char *net_message(struct playos_shell *s);
int  net_message_is_error(const struct playos_shell *s);
double net_message_age(const struct playos_shell *s);
int  net_kb_open(struct playos_shell *s);
const char *net_pass_masked(struct playos_shell *s);

void net_tick(struct playos_shell *s);
void net_select(struct playos_shell *s, int idx);
void net_rescan(struct playos_shell *s);
void net_disconnect(struct playos_shell *s);
void net_pass_poll(struct playos_shell *s);
void net_link_tick(struct playos_shell *s);

/* S14-T6: recovery menu shown when launched with PLAYOS_RECOVERY=1. */
void screen_recovery_enter(struct playos_shell *s);
void screen_recovery_update(struct playos_shell *s);
void screen_recovery_draw(struct playos_shell *s);

/* Recovery logic helpers (defined in screen_recovery.c). */
void recovery_log_load(struct playos_shell *s);
int  recovery_log_tail(struct playos_shell *s, char *out, size_t out_sz);
void recovery_rollback(struct playos_shell *s);

/* S14-T10: app-style installer front-end (disk picker + destructive confirm)
 * launched from Settings, handing the chosen disk to the runtime installer. */
void screen_installer_enter(struct playos_shell *s);
void screen_installer_update(struct playos_shell *s);
void screen_installer_draw(struct playos_shell *s);

/* S21: local user selection, Add User, Manage and Switch User. */
void screen_users_enter(struct playos_shell *s);
void screen_users_update(struct playos_shell *s);
void screen_users_draw(struct playos_shell *s);
bool screen_users_busy(const struct playos_shell *s);

/* S77 follow-up: boot splash overlay shown before the login picker. */
void screen_splash_enter(struct playos_shell *s);
void screen_splash_update(struct playos_shell *s);
void screen_splash_draw(struct playos_shell *s);
bool screen_splash_busy(const struct playos_shell *s);
void shell_profile_color_rgb(const char *color, float *r, float *g, float *b);

/* S21: build <data>/profiles/<active-or-default>/<sub> (no trailing slash).
 * S135: honour PLAYOS_DATA_DIR so a host session never touches /data. */
static inline int
shell_profile_subdir(const struct playos_shell *s, const char *sub,
                     char *out, size_t outsz)
{
    const char *pid = (s && s->profile_id[0]) ? s->profile_id : "default";
    const char *root = getenv("PLAYOS_DATA_DIR");
    int n;
    if (!out || outsz == 0)
        return -1;
    if (!root || !root[0])
        root = "/data";
    n = snprintf(out, outsz, "%s/profiles/%s/%s", root, pid, sub ? sub : "");
    return (n > 0 && (size_t)n < outsz) ? 0 : -1;
}

/* Installer hold-to-confirm action. */
void installer_confirm_start(struct playos_shell *s);

/* System category actions, labels/values and confirm overlays (Sprint 29/S71). */
int  screen_system_item_count(void);
const char *screen_system_item_label(int item);
void screen_system_item_value(const struct playos_shell *s, int item,
                              char *out, size_t outsz);
void screen_system_activate(struct playos_shell *s, int item);
int  screen_power_item_count(void);
const char *screen_power_item_label(int item);
void screen_power_item_value(const struct playos_shell *s, int item,
                             char *out, size_t outsz);
void screen_power_activate(struct playos_shell *s, int item);
void screen_system_update_modal(struct playos_shell *s);
void screen_system_draw_modal(struct playos_shell *s);

/* ── Full-output capture (defined in screencopy.c) ───────────────────── */

/* Capture the composited output (game, overlay and shell together) into a
 * PNG at `path` using zwlr_screencopy_manager_v1. Returns 1 on success and 0
 * when screencopy is unavailable or the copy failed; the caller then falls
 * back to a shell-surface grab. */
int shell_capture_output(const char *path);

/* Persisted "screenshot buttons" preference (defined in main.c). */
void shell_screenshot_setting_save(const struct playos_shell *s);
void shell_status_bar_setting_save(const struct playos_shell *s);
const char *shell_status_bar_mode_label(int mode);

/* S33 playtime helpers (defined in main.c). */
int  shell_clock_text(char *time_out, size_t time_sz,
                      char *stamp_out, size_t stamp_sz);
void shell_playtime_get(const char *id, long *total_seconds, long *last_epoch);
void shell_playtime_format_played(long seconds, char *out, size_t out_sz);
void shell_playtime_format_last(long last_epoch, char *out, size_t out_sz);
void shell_reduce_motion_setting_save(const struct playos_shell *s);
void shell_ui_sounds_setting_save(const struct playos_shell *s);

/* ── Input (defined in input.c) ──────────────────────────────────────── */

int  shell_input_init(struct playos_shell *s);
void shell_input_poll(struct playos_shell *s);
int  shell_input_button_pressed(const struct playos_shell *s,
                                playos_button_mask_t button);
int  shell_input_button_released(const struct playos_shell *s,
                                 playos_button_mask_t button);
int  shell_input_button_held(const struct playos_shell *s,
                             playos_button_mask_t button);

/* ── Raylib PlayOS backend accessor (defined in rcore_playos.c) ──────── */

struct playos_manager_v1 *platform_get_playos_manager(void);
void platform_playos_set_frame_pacing(int enabled, double target_fps);

/* ── Render utilities (defined in render_util.c) ─────────────────────── */

void render_draw_rect(float x, float y, float w, float h,
                      float r, float g, float b, float a);
void render_draw_rect_gradient_v(float x, float y, float w, float h,
                                 float r0, float g0, float b0, float a0,
                                 float r1, float g1, float b1, float a1);
void render_draw_triangle(float x1, float y1, float x2, float y2,
                          float x3, float y3,
                          float r, float g, float b, float a);
void render_draw_circle(float cx, float cy, float radius,
                        float r, float g, float b, float a);
void render_draw_circle_lines(float cx, float cy, float radius,
                              float r, float g, float b, float a);
void render_draw_ring(float cx, float cy, float inner, float outer,
                      float start_angle, float end_angle,
                      float r, float g, float b, float a);
void render_draw_circle_sector(float cx, float cy, float radius,
                               float start_angle, float end_angle,
                               float r, float g, float b, float a);
void render_draw_line(float x1, float y1, float x2, float y2, float thick,
                      float r, float g, float b, float a);
void render_draw_rect_lines(float x, float y, float w, float h, float thick,
                            float r, float g, float b, float a);
void render_draw_rect_rounded(float x, float y, float w, float h, float radius,
                              float r, float g, float b, float a);
void render_draw_rect_rounded_lines(float x, float y, float w, float h,
                                    float radius, float thick,
                                    float r, float g, float b, float a);
void render_begin_scissor(int x, int y, int w, int h);
void render_end_scissor(void);
int  render_font_size(float scale);
void render_draw_text(const char *text, float x, float y,
                      float scale, float r, float g, float b, float a);
void render_draw_text_bold(const char *text, float x, float y,
                           float scale, float r, float g, float b, float a);
void render_draw_text_clipped(const char *text, float x, float y, float scale,
                              float max_w,
                              float r, float g, float b, float a);
void render_draw_text_bold_clipped(const char *text, float x, float y,
                                   float scale, float max_w,
                                   float r, float g, float b, float a);
void render_draw_text_gradient(const char *text, float x, float y, float scale,
                               float bottom_r, float bottom_g, float bottom_b,
                               float top_r, float top_g, float top_b);
void render_begin_frame(float r, float g, float b, float a);
void render_end_frame(struct playos_shell *s);
void render_screen_dims(int *w, int *h);
float render_text_width(const char *text, float scale);
float render_text_width_bold(const char *text, float scale);

enum render_font_face {
    RENDER_FONT_BODY = 0,        /* Ubuntu Regular (login UI) */
    RENDER_FONT_BODY_MEDIUM,     /* Ubuntu Medium */
    RENDER_FONT_DISPLAY,         /* Space Grotesk Bold */
    RENDER_FONT_DISPLAY_SEMIBOLD,/* Space Grotesk SemiBold */
    RENDER_FONT_MONO             /* Space Mono */
};

void render_draw_text_face(int face, const char *text, float x, float y,
                           float scale, float r, float g, float b, float a);
void render_draw_text_face_clipped(int face, const char *text, float x,
                                   float y, float scale, float max_w,
                                   float r, float g, float b, float a);
float render_text_width_face(int face, const char *text, float scale);
void render_font_init(void);
void render_font_sync_family(void);
int  render_font_family_available(const char *id);

#endif /* PLAYOS_SHELL_H */

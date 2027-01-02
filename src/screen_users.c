/**
 * screen_users.c — local user selection (Sprint 21)
 *
 * PlayStation-style boot picker: existing local users, Guest (temporary) and
 * Add User (OSK name + colour, unlimited, no PIN/age/account restriction).
 * X opens Manage (rename, recolour, delete with data choice); System →
 * Switch User reopens the picker with the current user highlighted.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "motion.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "xmb_ui.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"
#include "json_util.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include "raylib.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define USER_TILES_PER_PAGE 8
#define USER_COLS           4
#define USER_ROWS           2
#define MAX_PROFILES_BUFFER 65536

static const struct xmb_backdrop_cfg k_users_backdrop_cfg = {
    .wave_count = 10,
    .wave_base_frac = 0.55f,
    .wave_spacing = 13.0f,
    .wave_freq_a = 0.0032f,
    .wave_freq_b_scale = 0.55f,
    .wave_phase_mul = 0.65f,
    .wave_alpha_base = 0.10f,
    .wave_alpha_step = 0.05f,
    .wave_highlight = 4,
    .particle_count = 0,
    .glow_layer_count = 1,
    .glow_layers = {
        { 570.0f, 315.0f, 0.16f },
        { 0.0f, 0.0f, 0.0f },
    },
};

static const char *const k_colors[8] = {
    "blue", "teal", "amber", "violet", "red", "green", "pink", "slate"
};


enum users_mode {
    UM_PICKER = 0,
    UM_MANAGE,
    UM_COLOR,
    UM_DELETE,
    UM_POWER
};

enum osk_purpose {
    OSK_NONE = 0,
    OSK_ADD,
    OSK_RENAME
};


void
shell_profile_color_rgb(const char *color, float *r, float *g_out, float *b)
{
    float rr = 0.42f, gg = 0.62f, bb = 0.95f;

    if (color) {
        if (strcmp(color, "teal") == 0)        { rr = 0.22f; gg = 0.78f; bb = 0.72f; }
        else if (strcmp(color, "amber") == 0)  { rr = 0.96f; gg = 0.66f; bb = 0.20f; }
        else if (strcmp(color, "violet") == 0) { rr = 0.62f; gg = 0.42f; bb = 0.96f; }
        else if (strcmp(color, "red") == 0)    { rr = 0.92f; gg = 0.34f; bb = 0.34f; }
        else if (strcmp(color, "green") == 0)  { rr = 0.34f; gg = 0.80f; bb = 0.46f; }
        else if (strcmp(color, "pink") == 0)   { rr = 0.94f; gg = 0.45f; bb = 0.70f; }
        else if (strcmp(color, "slate") == 0)  { rr = 0.55f; gg = 0.60f; bb = 0.68f; }
    }
    if (r) *r = rr;
    if (g_out) *g_out = gg;
    if (b) *b = bb;
}

static int
color_index(const char *color)
{
    for (int i = 0; i < 8; i++)
        if (color && strcmp(color, k_colors[i]) == 0)
            return i;
    return 0;
}

static void
users_clear(struct shell_users_state *st)
{
    free(st->users);
    st->users = NULL;
    st->count = 0;
    st->cap = 0;
}

static struct user_entry *
users_append(struct shell_users_state *st)
{
    if (st->count == st->cap) {
        int ncap = st->cap ? st->cap * 2 : 8;
        struct user_entry *np = realloc(st->users,
                                        (size_t)ncap * sizeof(*np));
        if (!np)
            return NULL;
        st->users = np;
        st->cap = ncap;
    }
    memset(&st->users[st->count], 0, sizeof(st->users[st->count]));
    return &st->users[st->count++];
}

static void
show_message(struct playos_shell *s, const char *msg)
{
    shell_toast_push(s, msg ? msg : "", 3.5);
}

static int
users_load(struct playos_shell *s)
{
    users_clear(&s->users);
    s->users.active[0] = '\0';

#ifdef PLAYOS_TRUSTED_IPC
    char *buf = malloc(MAX_PROFILES_BUFFER);
    if (!buf)
        return -1;
    if (playos_trusted_list_profiles(-1, buf, MAX_PROFILES_BUFFER) != 0) {
        char reason[64] = "unavailable";
        char got[64] = {0};
        if (json_util_get_string(buf, "reason", got, sizeof(got)) && got[0])
            snprintf(reason, sizeof(reason), "%s", got);
        show_message(s, "Profiles unavailable");
        PLAYOS_LOG_W("users", "ListProfiles failed: %s", reason);
        free(buf);
        return -1;
    }
    (void)json_util_get_string(buf, "active", s->users.active, sizeof(s->users.active));
    {
        char obj[2048];
        for (int idx = 0; ; idx++) {
            struct user_entry *e;
            if (!json_util_get_array_object(buf, "profiles", idx,
                                            obj, sizeof(obj)))
                break;
            e = users_append(&s->users);
            if (!e)
                break;
            (void)json_util_get_string(obj, "id", e->id, sizeof(e->id));
            (void)json_util_get_string(obj, "name", e->name, sizeof(e->name));
            (void)json_util_get_string(obj, "color", e->color, sizeof(e->color));
            (void)json_util_get_ll(obj, "created_at", &e->created_at);
            (void)json_util_get_ll(obj, "last_active_at", &e->last_active_at);
        }
    }
    free(buf);
    if (!s->users.active[0])
        snprintf(s->users.active, sizeof(s->users.active), "default");
    return 0;
#else
    (void)s;
    snprintf(s->users.active, sizeof(s->users.active), "default");
    return -1;
#endif
}

/* ── Sign in / mutations ─────────────────────────────────────────────── */

static void
users_sign_in(struct playos_shell *s, const char *id, const char *name,
              const char *color)
{
    /* Persist any pending changes of the old user BEFORE asking init to
     * switch — leaving Guest makes init wipe its directory, so writing guest
     * settings after that would resurrect stale data. */
    settings_flush_now(s);
#ifdef PLAYOS_TRUSTED_IPC
    char reply[512];
    if (playos_trusted_set_active_profile(-1, id, reply, sizeof(reply)) != 0) {
        char reason[64] = "io";
        (void)json_util_get_string(reply, "reason", reason, sizeof(reason));
        show_message(s, "Could not switch user");
        PLAYOS_LOG_W("users", "SetActiveProfile(%s) failed: %s", id, reason);
        return;
    }
#endif
    /* P1-S2: validate once and use the canonical id everywhere (state and
     * PLAYOS_PROFILE_ID); an invalid request falls back to "default". */
    {
        const char *canon = settings_canonical_profile_id(id);
        char pid[33];

        if (!canon || !canon[0])
            canon = "default";
        snprintf(pid, sizeof(pid), "%s", canon);

        settings_load(s);
        shell_home_state_reset(&s->home);

        snprintf(s->profile_id, sizeof(s->profile_id), "%s", pid);
        snprintf(s->profile_name, sizeof(s->profile_name), "%s",
                 (name && name[0]) ? name : pid);
        snprintf(s->profile_color, sizeof(s->profile_color), "%s",
                 (color && color[0]) ? color : "blue");
        s->profile_signed_in = true;
        setenv("PLAYOS_PROFILE_ID", pid, 1);

        /* Return to Home on sign-in / switch. */
        s->users_from_switch = 0;

        PLAYOS_LOG_I("users", "signed in as %s (%s)", s->profile_name, pid);
    }
    shell_switch_screen(s, SCREEN_HOME);
}

static void
users_open_osk(struct playos_shell *s, int purpose)
{
    PlayOSTextRequest req;

    if (!playos_input_text_supported()) {
        show_message(s, "On-screen keyboard unavailable");
        return;
    }
    s->users.osk_text[0] = '\0';
    s->users.osk_open = 1;
    s->users.osk_purpose = purpose;
    memset(&req, 0, sizeof(req));
    req.prompt = (purpose == OSK_RENAME) ? "Rename user" : "User name";
    req.max_len = 32;
    req.masked = 0;
    if (playos_input_request_text(&req) != 0) {
        s->users.osk_open = 0;
        s->users.osk_purpose = OSK_NONE;
        show_message(s, "On-screen keyboard unavailable");
    }
}

static void
users_name_trim(const char *in, char *out, size_t outsz)
{
    const char *s = in;
    const char *e;
    size_t n;

    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' ||
                     e[-1] == '\r' || e[-1] == '\n'))
        e--;
    n = (size_t)(e - s);
    if (n >= outsz)
        n = outsz - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

static int
users_name_ok(const char *name)
{
    size_t len = strlen(name);
    if (len == 0 || len > 32)
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7f)
            return 0;
    }
    return 1;
}

static void
users_create_and_sign_in(struct playos_shell *s, const char *name,
                         const char *color)
{
#ifdef PLAYOS_TRUSTED_IPC
    char reply[1024];
    char id[33];

    if (playos_trusted_create_profile(-1, name, color, reply,
                                      sizeof(reply)) != 0) {
        char reason[64] = "io";
        (void)json_util_get_string(reply, "reason", reason, sizeof(reason));
        show_message(s, strcmp(reason, "invalid_name") == 0
                            ? "Invalid user name" : "Could not create user");
        s->users.mode = UM_PICKER;
        return;
    }
    if (!json_util_get_string(reply, "id", id, sizeof(id))) {
        show_message(s, "Could not create user");
        s->users.mode = UM_PICKER;
        return;
    }
    (void)users_load(s);
    s->users.mode = UM_PICKER;
    users_sign_in(s, id, name, color);
#else
    (void)s; (void)name; (void)color;
    show_message(s, "Profiles unavailable");
    s->users.mode = UM_PICKER;
#endif
}

static void
users_update_profile(struct playos_shell *s, const char *id, const char *name,
                     const char *color)
{
#ifdef PLAYOS_TRUSTED_IPC
    char reply[1024];
    if (playos_trusted_update_profile(-1, id, name, color, reply,
                                      sizeof(reply)) != 0) {
        char reason[64] = "io";
        (void)json_util_get_string(reply, "reason", reason, sizeof(reason));
        show_message(s, "Could not update user");
        PLAYOS_LOG_W("users", "UpdateProfile(%s) failed: %s", id, reason);
        return;
    }
    if (strcmp(s->profile_id, id) == 0) {
        snprintf(s->profile_name, sizeof(s->profile_name), "%s", name);
        snprintf(s->profile_color, sizeof(s->profile_color), "%s", color);
    }
    (void)users_load(s);
    s->users.mode = UM_PICKER;
    show_message(s, "User updated");
#else
    (void)s; (void)id; (void)name; (void)color;
    show_message(s, "Profiles unavailable");
#endif
}

static void
users_delete_profile(struct playos_shell *s, const char *id, int delete_data)
{
#ifdef PLAYOS_TRUSTED_IPC
    char reply[512];
    char active[33];
    int was_signed_in = (strcmp(s->profile_id, id) == 0);

    if (playos_trusted_delete_profile(-1, id, delete_data, reply,
                                      sizeof(reply)) != 0) {
        char reason[64] = "io";
        (void)json_util_get_string(reply, "reason", reason, sizeof(reason));
        show_message(s, strcmp(reason, "game_running") == 0
                            ? "Cannot change user while a game runs"
                            : "Could not delete user");
        s->users.mode = UM_PICKER;
        return;
    }
    (void)json_util_get_string(reply, "active", active, sizeof(active));
    (void)users_load(s);
    s->users.mode = UM_PICKER;
    s->users.cursor = 0;
    if (was_signed_in) {
        /* The deleted user was the active one: follow init's fallback. */
        if (strcmp(active, "guest") == 0) {
            users_sign_in(s, "guest", "Guest", "slate");
            return;
        }
        for (int i = 0; i < s->users.count; i++) {
            if (strcmp(s->users.users[i].id, active) == 0) {
                users_sign_in(s, s->users.users[i].id, s->users.users[i].name,
                              s->users.users[i].color);
                return;
            }
        }
    }
    show_message(s, delete_data ? "User deleted" : "User removed");
#else
    (void)s; (void)id; (void)delete_data;
    show_message(s, "Profiles unavailable");
#endif
}

/* ── Enter / update ──────────────────────────────────────────────────── */

void
screen_users_enter(struct playos_shell *s)
{
    shell_users_state_reset(&s->users);
    s->users.cursor = s->users.count > 0 ? 1 : 0;
    s->users.mode = UM_PICKER;
    s->users.color_cursor = 0;
    (void)users_load(s);

    s->users.cursor = s->users.count > 0 ? 1 : 0;
    for (int i = 0; i < s->users.count; i++) {
        if (strcmp(s->users.users[i].id, s->users.active) == 0) {
            s->users.cursor = i + 1;   /* order: Guest, users, Add User */
            break;
        }
    }
    if (s->users.cursor >= s->users.count + 2)
        s->users.cursor = 0;
    s->users.pos = (float)s->users.cursor;
    PLAYOS_LOG_I("users", "picker: %d local user(s), active %s, from_switch=%d",
                 s->users.count, s->users.active, s->users_from_switch);
}

static void
users_handle_osk(struct playos_shell *s)
{
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(s->users.osk_text, sizeof(s->users.osk_text), "%.*s",
                     (int)sizeof(s->users.osk_text) - 1, ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            char trimmed[65];
            s->users.osk_open = 0;
            snprintf(s->users.osk_text, sizeof(s->users.osk_text), "%.*s",
                     (int)sizeof(s->users.osk_text) - 1, ev.text);
            users_name_trim(s->users.osk_text, trimmed, sizeof(trimmed));
            if (!users_name_ok(trimmed)) {
                show_message(s, "Name must be 1-32 characters");
                s->users.osk_purpose = OSK_NONE;
                return;
            }
            if (s->users.osk_purpose == OSK_ADD) {
                snprintf(s->users.pending_name, sizeof(s->users.pending_name), "%s",
                         trimmed);
                s->users.pending_create = 1;
                s->users.color_cursor = s->users.count % 8;
                s->users.mode = UM_COLOR;
            } else if (s->users.osk_purpose == OSK_RENAME) {
                users_update_profile(s, s->users.target_id, trimmed,
                                     s->users.target_color);
            }
            s->users.osk_purpose = OSK_NONE;
        } else {
            s->users.osk_open = 0;
            s->users.osk_purpose = OSK_NONE;
        }
    }
}

static void
users_activate_tile(struct playos_shell *s, int idx)
{
    if (idx <= 0) {
        users_sign_in(s, "guest", "Guest", "slate");
    } else if (idx <= s->users.count) {
        int u = idx - 1;
        users_sign_in(s, s->users.users[u].id, s->users.users[u].name,
                      s->users.users[u].color);
    } else {
        users_open_osk(s, OSK_ADD);
    }
}

static void
users_anim_tick(struct playos_shell *s)
{
    float target = (float)s->users.cursor;
    float diff = target - s->users.pos;
    float dt;

    if (!shell_motion_enabled(s) || fabsf(diff) < 0.0015f) {
        s->users.pos = target;
        return;
    }
    dt = s->frame_time;
    if (!(dt > 0.0f))
        dt = 1.0f / 60.0f;
    if (dt > 0.1f)
        dt = 0.1f;
    s->users.pos = shell_motion_ease(s->users.pos, target, dt, 0.085f,
                                     shell_motion_enabled(s));
}

void
screen_users_update(struct playos_shell *s)
{
    int total = s->users.count + 2;

    if (s->is_suspended)
        return;

    users_anim_tick(s);

    if (s->users.osk_open) {
        users_handle_osk(s);
        return;
    }

    if (s->users.mode == UM_PICKER) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT))
            s->users.cursor = (s->users.cursor + total - 1) % total;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                 shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
            s->users.cursor = (s->users.cursor + 1) % total;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            s->users.cursor = (s->users.cursor + total - 1) % total;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            s->users.cursor = (s->users.cursor + 1) % total;
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            users_activate_tile(s, s->users.cursor);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            if (s->users.cursor >= 1 && s->users.cursor <= s->users.count) {
                int u = s->users.cursor - 1;
                snprintf(s->users.target_id, sizeof(s->users.target_id), "%s",
                         s->users.users[u].id);
                snprintf(s->users.target_name, sizeof(s->users.target_name), "%s",
                         s->users.users[u].name);
                snprintf(s->users.target_color, sizeof(s->users.target_color), "%s",
                         s->users.users[u].color);
                s->users.manage_cursor = 0;
                s->users.mode = UM_MANAGE;
            } else {
                show_message(s, "Guest and Create New User cannot be managed");
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            if (s->users_from_switch) {
                s->users_from_switch = 0;
                shell_switch_screen(s, SCREEN_HOME);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST) ||
                   shell_input_button_pressed(s, PLAYOS_BUTTON_START)) {
            s->users.power_cursor = 0;
            s->users.power_confirm = 0;
            shell_hold_confirm_reset(&s->users.power_hold);
            s->users.target_color[0] = '\0';
            s->users.mode = UM_POWER;
        }
        return;
    }

    if (s->users.mode == UM_POWER) {
        if (s->users.power_confirm) {
            if (shell_hold_confirm_update(&s->users.power_hold,
                    shell_input_button_held(s, PLAYOS_BUTTON_SOUTH),
                    s->elapsed_time, SHELL_HOLD_CONFIRM_DEFAULT_S)) {
                int cursor = s->users.power_cursor;
                settings_flush_now(s);
#ifdef PLAYOS_TRUSTED_IPC
                if (cursor == 1) {
                    PLAYOS_LOG_I("users", "power: restart confirmed");
                    playos_trusted_reboot(-1);
                } else {
                    PLAYOS_LOG_I("users", "power: power-off confirmed");
                    playos_trusted_shutdown(-1);
                }
#endif
                shell_hold_confirm_reset(&s->users.power_hold);
                s->users.power_confirm = 0;
                s->users.mode = UM_PICKER;
            } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
                shell_hold_confirm_reset(&s->users.power_hold);
                s->users.power_confirm = 0;
            }
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            s->users.power_cursor > 0)
            s->users.power_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 s->users.power_cursor < 2)
            s->users.power_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->users.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->users.power_cursor == 0) {
                settings_flush_now(s);
#ifdef PLAYOS_TRUSTED_IPC
                PLAYOS_LOG_I("users", "power: rest mode requested");
                (void)playos_trusted_suspend(-1);
#endif
                s->users.mode = UM_PICKER;
            } else {
                s->users.power_confirm = 1;
                shell_hold_confirm_reset(&s->users.power_hold);
            }
        }
        return;
    }

    if (s->users.mode == UM_MANAGE) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            s->users.manage_cursor > 0)
            s->users.manage_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 s->users.manage_cursor < 2)
            s->users.manage_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->users.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->users.manage_cursor == 0) {
                users_open_osk(s, OSK_RENAME);
                if (s->users.osk_open)
                    s->users.mode = UM_PICKER;
            } else if (s->users.manage_cursor == 1) {
                s->users.pending_create = 0;
                s->users.color_cursor = color_index(s->users.target_color);
                s->users.mode = UM_COLOR;
            } else {
                s->users.delete_cursor = 0;
                shell_hold_confirm_reset(&s->users.delete_hold);
                s->users.mode = UM_DELETE;
            }
        }
        return;
    }

    if (s->users.mode == UM_COLOR) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT))
            s->users.color_cursor = (s->users.color_cursor + 7) % 8;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
            s->users.color_cursor = (s->users.color_cursor + 1) % 8;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->users.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (s->users.pending_create) {
                char cname[16];
                snprintf(cname, sizeof(cname), "%s", k_colors[s->users.color_cursor]);
                users_create_and_sign_in(s, s->users.pending_name, cname);
            } else {
                users_update_profile(s, s->users.target_id, s->users.target_name,
                                     k_colors[s->users.color_cursor]);
            }
        }
        return;
    }

    if (s->users.mode == UM_DELETE) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            s->users.delete_cursor = !s->users.delete_cursor;
            shell_hold_confirm_reset(&s->users.delete_hold);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            shell_hold_confirm_reset(&s->users.delete_hold);
            s->users.mode = UM_PICKER;
        } else if (shell_hold_confirm_update(&s->users.delete_hold,
                shell_input_button_held(s, PLAYOS_BUTTON_SOUTH),
                s->elapsed_time, SHELL_HOLD_CONFIRM_DEFAULT_S)) {
            shell_hold_confirm_reset(&s->users.delete_hold);
            users_delete_profile(s, s->users.target_id,
                                 s->users.delete_cursor == 0);
        }
        return;
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static float
users_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void
users_fill_circle(float cx, float cy, float radius,
                  float r, float g, float b, float a)
{
    if (radius <= 0.0f)
        return;
    render_draw_circle(cx, cy, radius, r, g, b, a);
}

static void
users_ring(float cx, float cy, float radius, float thickness,
           float r, float g, float b, float a)
{
    float inner, outer;
    if (radius <= 0.0f || thickness <= 0.0f)
        return;
    inner = radius - thickness * 0.5f;
    outer = radius + thickness * 0.5f;
    if (inner < 0.0f)
        inner = 0.0f;
    render_draw_ring(cx, cy, inner, outer, 0.0f, 360.0f, r, g, b, a);
}

static void
users_draw_pill(float x, float y, float w, float h,
                float r, float g_c, float b, float a)
{
    float rad;

    if (w <= 0.0f || h <= 0.0f)
        return;
    rad = h * 0.5f;
    if (w <= h) {
        render_draw_circle(x + w * 0.5f, y + rad, rad, r, g_c, b, a);
        return;
    }
    render_draw_rect_rounded(x, y, w, h, rad, r, g_c, b, a);
}

static void
users_text_center(const char *text, float cx, float y, float scale,
                  float r, float g, float b, float a, bool bold)
{
    float tw = bold ? render_text_width_bold(text, scale)
                    : render_text_width(text, scale);

    if (bold)
        render_draw_text_bold(text, cx - tw * 0.5f, y, scale, r, g, b, a);
    else
        render_draw_text(text, cx - tw * 0.5f, y, scale, r, g, b, a);
}

static void
users_tile_text(const struct playos_shell *s, int idx, const char **label,
                const char **color, int *kind)
{
    if (idx <= 0) {
        *label = "Guest";
        *color = "slate";
        *kind = 1;
    } else if (idx <= s->users.count) {
        *label = s->users.users[idx - 1].name;
        *color = s->users.users[idx - 1].color;
        *kind = 0;
    } else {
        *label = "Add User";
        *color = "teal";
        *kind = 2;
    }
}

static void
users_last_active_text(long long ts, char *out, size_t outsz)
{
    time_t when, now;
    struct tm wt, nt;
    char clock[32];

    if (ts <= 0) {
        snprintf(out, outsz, "Last active: Never");
        return;
    }
    when = (time_t)ts;
    now = time(NULL);
    if (!localtime_r(&when, &wt) || !localtime_r(&now, &nt)) {
        snprintf(out, outsz, "Last active: unknown");
        return;
    }
    strftime(clock, sizeof(clock), "%I:%M %p", &wt);
    if (clock[0] == '0' && clock[1] != '\0')
        memmove(clock, clock + 1, strlen(clock));
    if (wt.tm_year == nt.tm_year && wt.tm_yday == nt.tm_yday)
        snprintf(out, outsz, "Last active: Today, %s", clock);
    else if (wt.tm_year == nt.tm_year && wt.tm_yday + 1 == nt.tm_yday)
        snprintf(out, outsz, "Last active: Yesterday, %s", clock);
    else {
        char date[32];
        strftime(date, sizeof(date), "%b %d", &wt);
        snprintf(out, outsz, "Last active: %s, %s", date, clock);
    }
}

static void
users_draw_plus(float cx, float cy, float size, float thick,
                float r, float g_out, float b, float a)
{
    float len = size * 0.30f;
    render_draw_rect_rounded(cx - len, cy - thick * 0.5f, len * 2.0f,
                             thick, thick * 0.5f, r, g_out, b, a);
    render_draw_rect_rounded(cx - thick * 0.5f, cy - len, thick,
                             len * 2.0f, thick * 0.5f, r, g_out, b, a);
}

static void
users_draw_person(float cx, float cy, float size,
                  float r, float g_out, float b, float a)
{
    users_fill_circle(cx, cy - size * 0.20f, size * 0.18f,
                      r, g_out, b, a);
    users_fill_circle(cx, cy + size * 0.34f, size * 0.36f,
                      r, g_out, b, a);
}

static void
users_draw_dashed_ring(float cx, float cy, float radius, float thickness,
                       float r, float g_out, float b, float a)
{
    float inner = radius - thickness * 0.5f;
    float outer = radius + thickness * 0.5f;
    const int dashes = 22;
    float step = 360.0f / (float)dashes;
    float span = step * 0.55f;

    if (inner < 0.0f)
        inner = 0.0f;
    for (int i = 0; i < dashes; i++) {
        float a0 = (float)i * step;
        render_draw_ring(cx, cy, inner, outer, a0, a0 + span,
                         r, g_out, b, a);
    }
}

static void
users_card_initials(const char *name, char *out, size_t outsz)
{
    const char *p = name;
    size_t n = 0;
    int start = 1;

    while (p && *p && n + 1 < outsz && n < 2) {
        unsigned char c = (unsigned char)*p++;
        if (c == ' ' || c == '\t') {
            start = 1;
            continue;
        }
        if (start) {
            out[n++] = (char)toupper(c);
            start = 0;
        }
    }
    if (n == 0)
        out[n++] = '?';
    out[n] = '\0';
}

static float
users_smoothstep01(float t)
{
    t = users_clampf(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void
users_draw_strip_node(struct playos_shell *s, int idx, float cx,
                      float main_cy, float u, float opacity)
{
    const char *label;
    const char *color_unused;
    int kind;
    float ad = fabsf((float)idx - s->users.pos);
    float focus = users_clampf(1.0f - ad, 0.0f, 1.0f);
    float av_design, av_d, av_r, av_cy, node_op;
    float fill_r, fill_g, fill_b, fill_a;
    float tr, tg, tb;
    float br, bg_c, bb, ba, bthick;
    float icr, icg, icb, ica;
    float label_design, label_scale, label_px, name_y, name_w;
    float lr, lg, lb;
    float meta_a, pill_y;

    users_tile_text(s, idx, &label, &color_unused, &kind);
    (void)color_unused;

    if (ad <= 1.0f) {
        av_design = ui_lerpf(117.0f, 174.0f, 1.0f - ad);
        node_op = ui_lerpf(0.65f, 1.0f, 1.0f - ad);
    } else {
        float t = users_clampf(ad - 1.0f, 0.0f, 1.0f);

        av_design = ui_lerpf(117.0f, 96.0f, t);
        node_op = ui_lerpf(0.65f, 0.35f, t);
    }
    node_op *= opacity;
    if (node_op <= 0.01f)
        return;

    av_d = av_design * u;
    av_r = av_d * 0.5f;
    av_cy = main_cy - 30.0f * u;

    if (focus > 0.01f) {
        xmb_draw_glow(cx, av_cy, av_r * 1.75f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.30f * focus * node_op);
        xmb_draw_glow(cx, av_cy, av_r * 2.45f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.15f * focus * node_op);
        xmb_draw_glow(cx, av_cy, av_r * 3.30f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                      0.06f * focus * node_op);
        users_ring(cx, av_cy, av_r + 10.0f * u * focus,
                   1.2f * u, XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                   XMB_GLOW_CYAN_B, 0.42f * focus * node_op);
        users_ring(cx, av_cy, av_r + 4.0f * u * focus,
                   1.0f * u, XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                   0.50f * focus * node_op);
    }

    tr = ui_lerpf(XMB_SURF_HIGH_R, XMB_GLOW_CYAN_R, 0.22f);
    tg = ui_lerpf(XMB_SURF_HIGH_G, XMB_GLOW_CYAN_G, 0.22f);
    tb = ui_lerpf(XMB_SURF_HIGH_B, XMB_GLOW_CYAN_B, 0.22f);
    fill_r = ui_lerpf(kind == 1 ? XMB_SURF_CONT_R : XMB_SURF_HIGH_R,
                      tr, focus);
    fill_g = ui_lerpf(kind == 1 ? XMB_SURF_CONT_G : XMB_SURF_HIGH_G,
                      tg, focus);
    fill_b = ui_lerpf(kind == 1 ? XMB_SURF_CONT_B : XMB_SURF_HIGH_B,
                      tb, focus);
    fill_a = ui_lerpf((kind == 1 ? 0.55f : 0.72f) * node_op,
                      0.95f * node_op, focus);
    users_fill_circle(cx, av_cy, av_r, fill_r, fill_g, fill_b, fill_a);

    br = ui_lerpf(XMB_OUTLINE_VAR_R, XMB_FOCUS_R, focus);
    bg_c = ui_lerpf(XMB_OUTLINE_VAR_G, XMB_FOCUS_G, focus);
    bb = ui_lerpf(XMB_OUTLINE_VAR_B, XMB_FOCUS_B, focus);
    ba = ui_lerpf(0.80f * node_op, 1.0f * node_op, focus);
    bthick = ui_lerpf(1.0f, 2.2f, focus) * u;
    if (bthick < 1.0f)
        bthick = 1.0f;
    if (kind == 2 && focus < 0.5f)
        users_draw_dashed_ring(cx, av_cy, av_r - bthick * 0.5f,
                               bthick, br, bg_c, bb, ba);
    else
        users_ring(cx, av_cy, av_r - bthick * 0.5f, bthick,
                   br, bg_c, bb, ba);

    icr = ui_lerpf(XMB_ON_SURF_VAR_R, XMB_FOCUS_R, focus);
    icg = ui_lerpf(XMB_ON_SURF_VAR_G, XMB_FOCUS_G, focus);
    icb = ui_lerpf(XMB_ON_SURF_VAR_B, XMB_FOCUS_B, focus);
    ica = node_op;
    if (kind == 2) {
        float size = ui_lerpf(33.0f, 45.0f, focus) * u;
        float thick = ui_lerpf(3.0f, 3.9f, focus) * u;

        users_draw_plus(cx, av_cy, size, thick, icr, icg, icb, ica);
    } else if (kind == 1) {
        float size = ui_lerpf(39.0f, 51.0f, focus) * u;

        users_draw_person(cx, av_cy, size, icr, icg, icb, ica);
    } else if (idx == s->users.cursor) {
        float size = 51.0f * u;

        shell_icons_draw_icon(s, SHELL_ICON_GAMES,
                              cx - size * 0.5f,
                              av_cy - size * 0.5f,
                              size, XMB_FOCUS_R, XMB_FOCUS_G,
                              XMB_FOCUS_B, node_op);
    } else {
        char initials[4];
        float iscale = xmb_font_scale(av_design * 0.34f, u);
        float ipx = (float)render_font_size(iscale);
        float iw;

        users_card_initials(label, initials, sizeof(initials));
        iw = render_text_width_face(RENDER_FONT_DISPLAY, initials, iscale);
        render_draw_text_face(RENDER_FONT_DISPLAY, initials,
                              cx - iw * 0.5f,
                              av_cy - ipx * 0.52f, iscale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B,
                              node_op);
    }

    label_design = ui_lerpf(12.5f, 21.0f, focus);
    label_scale = xmb_font_scale(label_design, u);
    label_px = (float)render_font_size(label_scale);
    name_y = av_cy + av_r + 12.0f * u;
    lr = ui_lerpf(kind == 0 ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                  XMB_ON_SURF_R, focus);
    lg = ui_lerpf(kind == 0 ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                  XMB_ON_SURF_G, focus);
    lb = ui_lerpf(kind == 0 ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                  XMB_ON_SURF_B, focus);
    name_w = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD, label,
                                    label_scale);
    if (focus > 0.02f)
        xmb_draw_text_glow_face(RENDER_FONT_DISPLAY_SEMIBOLD, label,
                                cx - name_w * 0.5f, name_y, label_scale,
                                XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                                XMB_GLOW_CYAN_B, 0.22f * focus * node_op);
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, label,
                          cx - name_w * 0.5f, name_y, label_scale,
                          lr, lg, lb, node_op);

    meta_a = users_smoothstep01((focus - 0.45f) / 0.45f) * node_op;
    if (meta_a <= 0.01f)
        return;
    {
        char meta[96];
        float mscale = xmb_font_scale(15.0f, u);
        float mpx = (float)render_font_size(mscale);
        float tw, ph = 30.0f * u;

        if (kind == 0)
            users_last_active_text(s->users.users[idx - 1].last_active_at,
                                   meta, sizeof(meta));
        else if (kind == 1)
            snprintf(meta, sizeof(meta), "Quick Play");
        else
            snprintf(meta, sizeof(meta), "New Profile");
        tw = render_text_width_face(RENDER_FONT_MONO, meta, mscale);
        pill_y = name_y + label_px + 8.0f * u;
        render_draw_text_face(RENDER_FONT_MONO, meta,
                              cx - tw * 0.5f,
                              pill_y + (ph - mpx) * 0.5f, mscale,
                              XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                              meta_a);
    }
}

static void
users_draw_power(struct playos_shell *s)
{
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    static const char *rows[3] = { "Rest Mode", "Restart", "Turn Off" };
    int i;

    if (s->users.power_confirm) {
        const char *title = (s->users.power_cursor == 1) ? "Restart PlayOS?"
                                                  : "Turn Off PlayOS?";
        ui_rect box;
        ui_modal_begin(s, 0.42f, 0.30f, &box);
        bx = box.x; by = box.y; bw = box.w; bh = box.h;
        render_draw_text_bold("POWER", bx + bw * 0.07f, by + bh * 0.09f,
                              base * 0.28f, XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.85f);
        users_text_center(title, bx + bw * 0.5f, by + bh * 0.30f,
                          base * 0.50f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f, true);
        users_text_center("Any open games will close.",
                          bx + bw * 0.5f, by + bh * 0.50f, base * 0.34f,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.9f, false);
        users_text_center("Hold A to confirm",
                          bx + bw * 0.5f, by + bh * 0.66f, base * 0.30f,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.85f, false);
        {
            struct ui_bar_colors colors = {
                XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.30f,
                XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 1.0f
            };
            float bar_h = h * 0.012f;
            if (bar_h < 8.0f)
                bar_h = 8.0f;
            ui_hold_gauge_draw(&s->users.power_hold, s->elapsed_time,
                               bx + bw * 0.14f, by + bh * 0.78f,
                               bw * 0.72f, bar_h, bar_h * 0.5f, &colors);
        }
        return;
    }

    ui_rect box;
    ui_modal_begin(s, 0.38f, 0.45f, &box);
    bx = box.x; by = box.y; bw = box.w; bh = box.h;
    render_draw_text_bold("POWER", bx + bw * 0.07f, by + bh * 0.075f,
                          base * 0.28f, XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.85f);
    render_draw_text_bold("Console", bx + bw * 0.07f, by + bh * 0.17f,
                          base * 0.54f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    for (i = 0; i < 3; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float row_h = h * 0.062f;
        float row_gap = h * 0.012f;
        float ry = by + bh * 0.34f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.48f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == s->users.power_cursor);
        if (sel) {
            users_draw_pill(rx, ry, rw, row_h,
                            XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 0.28f);
            users_draw_pill(rx + rw * 0.02f, ry + row_h * 0.22f,
                            rw * 0.012f + h * 0.005f, row_h * 0.56f,
                            1.0f, 1.0f, 1.0f, 0.90f);
        }
        render_draw_text(rows[i], rx + rw * 0.07f,
                         ry + (row_h - rf) * 0.32f, row_scale,
                         sel ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                         sel ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                         sel ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B, 0.88f);
    }
}

static void
users_draw_manage(struct playos_shell *s)
{
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    float cr, cg, cb;
    float row_h = h * 0.062f;
    float row_gap = h * 0.012f;
    int i;
    static const char *rows[3] = {
        "Rename", "Change colour", "Delete"
    };

    ui_rect box;
    ui_modal_begin(s, 0.40f, 0.45f, &box);
    bx = box.x; by = box.y; bw = box.w; bh = box.h;
    shell_profile_color_rgb(s->users.target_color, &cr, &cg, &cb);

    render_draw_text_bold("USER OPTIONS", bx + bw * 0.08f, by + bh * 0.075f,
                          base * 0.28f, XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.85f);
    {
        float r = h * 0.028f;
        float ax = bx + bw * 0.13f;
        float ay = by + bh * 0.20f;
        float name_font = (float)render_font_size(base * 0.55f);
        users_fill_circle(ax, ay, r, cr, cg, cb, 1.0f);
        users_ring(ax, ay, r, r * 0.06f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 0.35f);
        render_draw_text_bold(s->users.target_name, ax + r * 1.5f,
                              ay - name_font * 0.42f, base * 0.55f,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    }

    for (i = 0; i < 3; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float ry = by + bh * 0.36f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.48f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == s->users.manage_cursor);
        if (sel) {
            users_draw_pill(rx, ry, rw, row_h,
                            XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 0.28f);
            users_draw_pill(rx + rw * 0.02f, ry + row_h * 0.22f,
                            rw * 0.012f + h * 0.005f, row_h * 0.56f,
                            1.0f, 1.0f, 1.0f, 0.90f);
        }
        render_draw_text(rows[i], rx + rw * 0.07f,
                         ry + (row_h - rf) * 0.32f, row_scale,
                         sel ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                         sel ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                         sel ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B, 0.88f);
    }

}

static void
users_draw_color(struct playos_shell *s)
{
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    float step, cx, cy;
    char title[160];
    char cname[24];
    int i;

    ui_rect box;
    ui_modal_begin(s, 0.52f, 0.38f, &box);
    bx = box.x; by = box.y; bw = box.w; bh = box.h;
    snprintf(title, sizeof(title), "%s",
             s->users.pending_create ? s->users.pending_name : s->users.target_name);
    render_draw_text_bold(s->users.pending_create ? "NEW USER" : "CHANGE COLOUR",
                          bx + bw * 0.07f, by + bh * 0.085f,
                          base * 0.28f, XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.85f);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.18f,
                          base * 0.54f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    cy = by + bh * 0.48f;
    step = (bw * 0.86f) / 8.0f;
    cx = bx + bw * 0.07f + step * 0.5f;
    {
        float rr, gg, bb;
        shell_profile_color_rgb(k_colors[s->users.color_cursor], &rr, &gg, &bb);
        xmb_draw_glow(cx + step * (float)s->users.color_cursor, cy,
                        step * 0.85f, rr, gg, bb, 0.34f);
    }
    for (i = 0; i < 8; i++) {
        float rr, gg, bb;
        bool sel = (i == s->users.color_cursor);
        shell_profile_color_rgb(k_colors[i], &rr, &gg, &bb);
        users_fill_circle(cx, cy, step * 0.34f,
                          rr * 0.80f, gg * 0.80f, bb * 0.80f, 1.0f);
        users_fill_circle(cx - step * 0.03f, cy - step * 0.04f,
                          step * 0.29f, rr, gg, bb, 1.0f);
        users_fill_circle(cx - step * 0.09f, cy - step * 0.11f,
                          step * 0.15f, 1.0f, 1.0f, 1.0f, 0.12f);
        if (sel) {
            users_ring(cx, cy, step * 0.45f, step * 0.035f,
                       1.0f, 1.0f, 1.0f, 0.95f);
            users_ring(cx, cy, step * 0.45f + step * 0.055f,
                       step * 0.015f, 1.0f, 1.0f, 1.0f, 0.32f);
        }
        cx += step;
    }

    snprintf(cname, sizeof(cname), "%s", k_colors[s->users.color_cursor]);
    for (i = 0; cname[i]; i++)
        cname[i] = (char)toupper((unsigned char)cname[i]);
    users_text_center(cname, bx + bw * 0.5f, by + bh * 0.67f,
                      base * 0.38f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 0.92f, true);

}

static void
users_draw_delete(struct playos_shell *s)
{
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    float row_h = h * 0.064f;
    float row_gap = h * 0.014f;
    char title[160];
    int i;
    static const char *rows[2] = {
        "Delete user and saved data",
        "Remove user only (keeps files)"
    };

    ui_rect box;
    ui_modal_begin(s, 0.47f, 0.42f, &box);
    bx = box.x; by = box.y; bw = box.w; bh = box.h;
    snprintf(title, sizeof(title), "Delete %s?", s->users.target_name);
    render_draw_text_bold("DELETE USER", bx + bw * 0.07f, by + bh * 0.085f,
                          base * 0.28f, 1.0f, 0.55f, 0.52f, 0.90f);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.18f,
                          base * 0.54f, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);

    for (i = 0; i < 2; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float ry = by + bh * 0.38f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.44f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == s->users.delete_cursor);
        if (sel) {
            users_draw_pill(rx, ry, rw, row_h, 1.0f, 0.32f, 0.30f, 0.30f);
            users_draw_pill(rx + rw * 0.02f, ry + row_h * 0.22f,
                            rw * 0.012f + h * 0.005f, row_h * 0.56f,
                            1.0f, 0.55f, 0.52f, 0.90f);
        }
        render_draw_text(rows[i], rx + rw * 0.07f,
                         ry + (row_h - rf) * 0.32f, row_scale,
                         sel ? 1.0f : 0.72f, sel ? 0.82f : 0.76f,
                         sel ? 0.78f : 0.84f, sel ? 1.0f : 0.90f);
    }

    users_text_center(s->users.delete_cursor == 0 ? "This cannot be undone."
                                           : "The profile is removed; files stay on disk.",
                      bx + bw * 0.5f, by + bh * 0.72f, base * 0.32f,
                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.85f, false);
    users_text_center("Hold A to confirm",
                      bx + bw * 0.5f, by + bh * 0.79f, base * 0.30f,
                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.85f, false);
    {
        struct ui_bar_colors colors = {
            XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.30f,
            XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 1.0f
        };
        float bar_h = h * 0.012f;
        if (bar_h < 8.0f)
            bar_h = 8.0f;
        ui_hold_gauge_draw(&s->users.delete_hold, s->elapsed_time,
                           bx + bw * 0.14f, by + bh * 0.86f, bw * 0.72f,
                           bar_h, bar_h * 0.5f, &colors);
    }
}

bool
screen_users_busy(const struct playos_shell *s)
{
    if (s->users.osk_open || s->users.mode != UM_PICKER)
        return true;
    if (shell_motion_enabled(s) &&
        fabsf(s->users.pos - (float)s->users.cursor) > 0.002f)
        return true;
    return false;
}

void
screen_users_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    int total = s->users.count + 2;
    float u, safe_y, header_h, header_bottom, footer_top;
    float main_cy, pitch, fade_zone;

    if (w <= 0 || h <= 0)
        return;

    u = h / 720.0f;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    {
        struct xmb_backdrop_cfg cfg = k_users_backdrop_cfg;
        cfg.wave_r = XMB_WAVE_R;
        cfg.wave_g = XMB_WAVE_G;
        cfg.wave_b = XMB_WAVE_B;
        xmb_draw_backdrop(s, u, &cfg);
    }

    safe_y = XMB_SAFE_Y * u;
    header_h = 38.0f * u;
    header_bottom = safe_y + header_h;
    footer_top = h - safe_y;
    main_cy = (header_bottom + footer_top) * 0.5f;

    xmb_draw_glow(w * 0.5f, main_cy - 18.0f * u, 375.0f * u,
                  XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B,
                  0.12f);

    pitch = 176.0f * u;
    fade_zone = 0.20f * w;
    {
        int ids[16];
        int n = 0;
        int base = (int)floorf(s->users.pos);

        for (int k = -4; k <= 4; k++) {
            int idx = base + k;
            if (idx < 0 || idx >= total)
                continue;
            ids[n++] = idx;
        }
        /* Draw farthest nodes first so the centred profile stays on top. */
        for (int i = 0; i < n; i++) {
            for (int j = i + 1; j < n; j++) {
                float da = fabsf((float)ids[i] - s->users.pos);
                float db = fabsf((float)ids[j] - s->users.pos);
                if (db > da) {
                    int ti = ids[i];
                    ids[i] = ids[j];
                    ids[j] = ti;
                }
            }
        }
        for (int i = 0; i < n; i++) {
            int idx = ids[i];
            float d = (float)idx - s->users.pos;
            float cx = w * 0.5f + d * pitch;
            float fade_l = users_smoothstep01(cx / fade_zone);
            float fade_r = users_smoothstep01((w - cx) / fade_zone);
            float opacity = fade_l * fade_r;

            if (opacity <= 0.01f)
                continue;
            users_draw_strip_node(s, idx, cx, main_cy, u, opacity);
        }
    }

    if (!s->users.osk_open)
        shell_hud_draw_login(s);

    if (s->users.osk_open) {
        render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.42f);
        if (s->users.osk_text[0]) {
            float scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
            float tw = render_text_width(s->users.osk_text, scale);
            render_draw_text_bold(s->users.osk_text, (w - tw) * 0.5f, h * 0.80f,
                                  scale, 1.0f, 1.0f, 1.0f, 0.95f);
        }
    } else if (s->users.mode == UM_POWER) {
        users_draw_power(s);
    } else if (s->users.mode == UM_MANAGE) {
        users_draw_manage(s);
    } else if (s->users.mode == UM_COLOR) {
        users_draw_color(s);
    } else if (s->users.mode == UM_DELETE) {
        users_draw_delete(s);
    }
}

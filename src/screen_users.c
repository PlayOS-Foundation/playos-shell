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
#include "media_bar.h"
#include "media_bar_theme.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include "raylib.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define USER_TILES_PER_PAGE 8
#define USER_COLS           4
#define USER_ROWS           2
#define MAX_PROFILES_BUFFER 65536

static const char *const k_colors[8] = {
    "blue", "teal", "amber", "violet", "red", "green", "pink", "slate"
};

struct user_entry {
    char      id[33];
    char      name[65];
    char      color[16];
    long long created_at;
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

static struct {
    struct user_entry *users;
    int    count;
    int    cap;
    char   active[33];

    int    cursor;
    float  pos;         /* eased cursor position for smooth carousel motion */
    int    mode;
    int    manage_cursor;
    int    delete_cursor;      /* 0 erase data, 1 remove user only */
    int    power_cursor;       /* 0 rest mode, 1 restart, 2 turn off */
    int    power_confirm;
    int    color_cursor;
    int    pending_create;     /* 1 Add User, 0 recolour existing */
    char   pending_name[65];

    char   target_id[33];
    char   target_name[65];
    char   target_color[16];

    int    osk_open;
    int    osk_purpose;
    char   osk_text[PLAYOS_TEXT_MAX];
    char   message[160];
    double message_until;

    Texture2D glow_tex;
    bool      glow_done;
} g;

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

/* ── Minimal JSON reader for ProfilesReport / replies ─────────────────── */

static const char *
skip_ws(const char *p)
{
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static int
json_parse_string(const char **pp, char *out, size_t outsz)
{
    const char *p = skip_ws(*pp);
    size_t o = 0;

    if (!p || *p != '"')
        return -1;
    p++;
    while (*p && *p != '"') {
        char c;
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            default: c = *p; break;
            }
            p++;
        } else {
            c = *p++;
        }
        if (out && o + 1 < outsz)
            out[o++] = c;
    }
    if (*p != '"')
        return -1;
    p++;
    if (out && outsz > 0)
        out[o < outsz ? o : outsz - 1] = '\0';
    *pp = p;
    return 0;
}

static int
json_find_string(const char *json, const char *key, char *out, size_t outsz)
{
    char needle[64];
    const char *p;

    if (!json || !key || !out || outsz == 0)
        return -1;
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    p = strstr(json, needle);
    if (!p)
        return -1;
    p = skip_ws(p + strlen(needle));
    if (*p != ':')
        return -1;
    p = skip_ws(p + 1);
    if (*p != '"')
        return -1;
    return json_parse_string(&p, out, outsz);
}

static int
json_skip_value(const char **pp, int depth)
{
    const char *p = skip_ws(*pp);

    if (depth > 8 || !p)
        return -1;
    if (*p == '"') {
        if (json_parse_string(pp, NULL, 0) < 0)
            return -1;
        return 0;
    }
    if (*p == '{' || *p == '[') {
        char close = (*p == '{') ? '}' : ']';
        p++;
        p = skip_ws(p);
        if (*p == close) {
            *pp = p + 1;
            return 0;
        }
        for (;;) {
            p = skip_ws(p);
            if (close == '}') {
                if (json_parse_string(&p, NULL, 0) < 0)
                    return -1;
                p = skip_ws(p);
                if (*p != ':')
                    return -1;
                p++;
            }
            if (json_skip_value(&p, depth + 1) < 0)
                return -1;
            p = skip_ws(p);
            if (*p == ',') {
                p++;
                continue;
            }
            if (*p == close) {
                *pp = p + 1;
                return 0;
            }
            return -1;
        }
    }
    if (strncmp(p, "true", 4) == 0 || strncmp(p, "null", 4) == 0) {
        *pp = p + 4;
        return 0;
    }
    if (strncmp(p, "false", 5) == 0) {
        *pp = p + 5;
        return 0;
    }
    {
        char *end = NULL;
        (void)strtoll(p, &end, 10);
        if (!end || end == p)
            return -1;
        *pp = end;
        return 0;
    }
}

static int
json_parse_profile_object(const char **pp, struct user_entry *e)
{
    const char *p = skip_ws(*pp);

    memset(e, 0, sizeof(*e));
    if (*p != '{')
        return -1;
    p++;
    p = skip_ws(p);
    if (*p == '}') {
        *pp = p + 1;
        return 0;
    }
    for (;;) {
        char key[64];
        p = skip_ws(p);
        if (json_parse_string(&p, key, sizeof(key)) < 0)
            return -1;
        p = skip_ws(p);
        if (*p != ':')
            return -1;
        p++;
        p = skip_ws(p);
        if (strcmp(key, "id") == 0) {
            if (json_parse_string(&p, e->id, sizeof(e->id)) < 0)
                return -1;
        } else if (strcmp(key, "name") == 0) {
            if (json_parse_string(&p, e->name, sizeof(e->name)) < 0)
                return -1;
        } else if (strcmp(key, "color") == 0) {
            if (json_parse_string(&p, e->color, sizeof(e->color)) < 0)
                return -1;
        } else if (strcmp(key, "created_at") == 0) {
            char *end = NULL;
            e->created_at = strtoll(p, &end, 10);
            if (!end || end == p)
                return -1;
            p = end;
        } else {
            if (json_skip_value(&p, 1) < 0)
                return -1;
        }
        p = skip_ws(p);
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == '}') {
            *pp = p + 1;
            return 0;
        }
        return -1;
    }
}

static void
users_clear(void)
{
    free(g.users);
    g.users = NULL;
    g.count = 0;
    g.cap = 0;
}

static struct user_entry *
users_append(void)
{
    if (g.count == g.cap) {
        int ncap = g.cap ? g.cap * 2 : 8;
        struct user_entry *np = realloc(g.users,
                                        (size_t)ncap * sizeof(*np));
        if (!np)
            return NULL;
        g.users = np;
        g.cap = ncap;
    }
    memset(&g.users[g.count], 0, sizeof(g.users[g.count]));
    return &g.users[g.count++];
}

static void
show_message(struct playos_shell *s, const char *msg)
{
    snprintf(g.message, sizeof(g.message), "%s", msg ? msg : "");
    g.message_until = s->elapsed_time + 3.5;
}

static int
users_load(struct playos_shell *s)
{
    users_clear();
    g.active[0] = '\0';

#ifdef PLAYOS_TRUSTED_IPC
    char *buf = malloc(MAX_PROFILES_BUFFER);
    if (!buf)
        return -1;
    if (playos_trusted_list_profiles(-1, buf, MAX_PROFILES_BUFFER) != 0) {
        char reason[64] = "unavailable";
        (void)json_find_string(buf, "reason", reason, sizeof(reason));
        show_message(s, "Profiles unavailable");
        PLAYOS_LOG_W("users", "ListProfiles failed: %s", reason);
        free(buf);
        return -1;
    }
    (void)json_find_string(buf, "active", g.active, sizeof(g.active));
    {
        const char *p = strstr(buf, "\"profiles\"");
        if (p) {
            p = strchr(p, '[');
            if (p) {
                p++;
                p = skip_ws(p);
                while (*p && *p != ']') {
                    if (*p == ',') {
                        p = skip_ws(p + 1);
                        continue;
                    }
                    if (*p != '{')
                        break;
                    {
                        struct user_entry *e = users_append();
                        if (!e || json_parse_profile_object(&p, e) < 0) {
                            if (e)
                                g.count--;
                            break;
                        }
                    }
                    p = skip_ws(p);
                }
            }
        }
    }
    free(buf);
    if (!g.active[0])
        snprintf(g.active, sizeof(g.active), "default");
    return 0;
#else
    (void)s;
    snprintf(g.active, sizeof(g.active), "default");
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
        (void)json_find_string(reply, "reason", reason, sizeof(reason));
        show_message(s, "Could not switch user");
        PLAYOS_LOG_W("users", "SetActiveProfile(%s) failed: %s", id, reason);
        return;
    }
#endif
    if (settings_set_profile(id) != 0)
        settings_set_profile("default");
    settings_load(s);

    snprintf(s->profile_id, sizeof(s->profile_id), "%s", id);
    snprintf(s->profile_name, sizeof(s->profile_name), "%s", name ? name : id);
    snprintf(s->profile_color, sizeof(s->profile_color), "%s",
             color ? color : "blue");
    s->profile_signed_in = true;
    setenv("PLAYOS_PROFILE_ID", id, 1);

    /* Return to the Games column on sign-in / switch. */
    s->media_bar.category = MEDIA_BAR_GAMES;
    s->media_bar.item = 0;
    s->media_bar.initialized = false;
    s->users_from_switch = 0;

    PLAYOS_LOG_I("users", "signed in as %s (%s)", s->profile_name, id);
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
    g.osk_text[0] = '\0';
    g.osk_open = 1;
    g.osk_purpose = purpose;
    memset(&req, 0, sizeof(req));
    req.prompt = (purpose == OSK_RENAME) ? "Rename user" : "User name";
    req.max_len = 32;
    req.masked = 0;
    if (playos_input_request_text(&req) != 0) {
        g.osk_open = 0;
        g.osk_purpose = OSK_NONE;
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
        (void)json_find_string(reply, "reason", reason, sizeof(reason));
        show_message(s, strcmp(reason, "invalid_name") == 0
                            ? "Invalid user name" : "Could not create user");
        g.mode = UM_PICKER;
        return;
    }
    if (json_find_string(reply, "id", id, sizeof(id)) != 0) {
        show_message(s, "Could not create user");
        g.mode = UM_PICKER;
        return;
    }
    (void)users_load(s);
    g.mode = UM_PICKER;
    users_sign_in(s, id, name, color);
#else
    (void)s; (void)name; (void)color;
    show_message(s, "Profiles unavailable");
    g.mode = UM_PICKER;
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
        (void)json_find_string(reply, "reason", reason, sizeof(reason));
        show_message(s, "Could not update user");
        PLAYOS_LOG_W("users", "UpdateProfile(%s) failed: %s", id, reason);
        return;
    }
    if (strcmp(s->profile_id, id) == 0) {
        snprintf(s->profile_name, sizeof(s->profile_name), "%s", name);
        snprintf(s->profile_color, sizeof(s->profile_color), "%s", color);
    }
    (void)users_load(s);
    g.mode = UM_PICKER;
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
        (void)json_find_string(reply, "reason", reason, sizeof(reason));
        show_message(s, strcmp(reason, "game_running") == 0
                            ? "Cannot change user while a game runs"
                            : "Could not delete user");
        g.mode = UM_PICKER;
        return;
    }
    (void)json_find_string(reply, "active", active, sizeof(active));
    (void)users_load(s);
    g.mode = UM_PICKER;
    g.cursor = 0;
    if (was_signed_in) {
        /* The deleted user was the active one: follow init's fallback. */
        if (strcmp(active, "guest") == 0) {
            users_sign_in(s, "guest", "Guest", "slate");
            return;
        }
        for (int i = 0; i < g.count; i++) {
            if (strcmp(g.users[i].id, active) == 0) {
                users_sign_in(s, g.users[i].id, g.users[i].name,
                              g.users[i].color);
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
    Texture2D keep_tex = g.glow_tex;
    bool keep_done = g.glow_done;

    memset(&g, 0, sizeof(g));
    g.glow_tex = keep_tex;
    g.glow_done = keep_done;
    g.cursor = 0;
    g.mode = UM_PICKER;
    g.color_cursor = 0;
    (void)users_load(s);

    for (int i = 0; i < g.count; i++) {
        if (strcmp(g.users[i].id, g.active) == 0) {
            g.cursor = i;
            break;
        }
    }
    if (g.cursor >= g.count + 2)
        g.cursor = 0;
    g.pos = (float)g.cursor;
    PLAYOS_LOG_I("users", "picker: %d local user(s), active %s, from_switch=%d",
                 g.count, g.active, s->users_from_switch);
}

static void
users_handle_osk(struct playos_shell *s)
{
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(g.osk_text, sizeof(g.osk_text), "%.*s",
                     (int)sizeof(g.osk_text) - 1, ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            char trimmed[65];
            g.osk_open = 0;
            snprintf(g.osk_text, sizeof(g.osk_text), "%.*s",
                     (int)sizeof(g.osk_text) - 1, ev.text);
            users_name_trim(g.osk_text, trimmed, sizeof(trimmed));
            if (!users_name_ok(trimmed)) {
                show_message(s, "Name must be 1-32 characters");
                g.osk_purpose = OSK_NONE;
                return;
            }
            if (g.osk_purpose == OSK_ADD) {
                snprintf(g.pending_name, sizeof(g.pending_name), "%s",
                         trimmed);
                g.pending_create = 1;
                g.color_cursor = g.count % 8;
                g.mode = UM_COLOR;
            } else if (g.osk_purpose == OSK_RENAME) {
                users_update_profile(s, g.target_id, trimmed,
                                     g.target_color);
            }
            g.osk_purpose = OSK_NONE;
        } else {
            g.osk_open = 0;
            g.osk_purpose = OSK_NONE;
        }
    }
}

static void
users_activate_tile(struct playos_shell *s, int idx)
{
    if (idx < g.count) {
        users_sign_in(s, g.users[idx].id, g.users[idx].name,
                      g.users[idx].color);
    } else if (idx == g.count) {
        users_sign_in(s, "guest", "Guest", "slate");
    } else {
        users_open_osk(s, OSK_ADD);
    }
}

static void
users_anim_tick(struct playos_shell *s)
{
    float target = (float)g.cursor;
    float diff = target - g.pos;
    float dt;

    if (s->reduce_motion || fabsf(diff) < 0.0015f) {
        g.pos = target;
        return;
    }
    dt = s->frame_time;
    if (!(dt > 0.0f))
        dt = 1.0f / 60.0f;
    if (dt > 0.1f)
        dt = 0.1f;
    g.pos += diff * (1.0f - expf(-dt / 0.085f));
}

void
screen_users_update(struct playos_shell *s)
{
    int total = g.count + 2;

    if (s->is_suspended)
        return;

    users_anim_tick(s);

    if (g.osk_open) {
        users_handle_osk(s);
        return;
    }

    if (g.mode == UM_PICKER) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) && g.cursor > 0)
            g.cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) &&
                 g.cursor + 1 < total)
            g.cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
                 g.cursor >= USER_COLS)
            g.cursor -= USER_COLS;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 g.cursor + USER_COLS < total)
            g.cursor += USER_COLS;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1) && g.cursor > 0)
            g.cursor = g.cursor > USER_TILES_PER_PAGE
                           ? g.cursor - USER_TILES_PER_PAGE : 0;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1) &&
                 g.cursor + USER_TILES_PER_PAGE < total)
            g.cursor += USER_TILES_PER_PAGE;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            users_activate_tile(s, g.cursor);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            if (g.cursor < g.count) {
                snprintf(g.target_id, sizeof(g.target_id), "%s",
                         g.users[g.cursor].id);
                snprintf(g.target_name, sizeof(g.target_name), "%s",
                         g.users[g.cursor].name);
                snprintf(g.target_color, sizeof(g.target_color), "%s",
                         g.users[g.cursor].color);
                g.manage_cursor = 0;
                g.mode = UM_MANAGE;
            } else {
                show_message(s, "Guest and Add User cannot be managed");
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            if (s->users_from_switch) {
                s->users_from_switch = 0;
                shell_switch_screen(s, SCREEN_HOME);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_START)) {
            g.power_cursor = 0;
            g.power_confirm = 0;
            g.target_color[0] = '\0';
            g.mode = UM_POWER;
        }
        return;
    }

    if (g.mode == UM_POWER) {
        if (g.power_confirm) {
            if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
                settings_flush_now(s);
#ifdef PLAYOS_TRUSTED_IPC
                if (g.power_cursor == 1) {
                    PLAYOS_LOG_I("users", "power: restart confirmed");
                    playos_trusted_reboot(-1);
                } else {
                    PLAYOS_LOG_I("users", "power: power-off confirmed");
                    playos_trusted_shutdown(-1);
                }
#endif
                g.power_confirm = 0;
                g.mode = UM_PICKER;
            } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
                g.power_confirm = 0;
            }
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            g.power_cursor > 0)
            g.power_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 g.power_cursor < 2)
            g.power_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (g.power_cursor == 0) {
                settings_flush_now(s);
#ifdef PLAYOS_TRUSTED_IPC
                PLAYOS_LOG_I("users", "power: rest mode requested");
                (void)playos_trusted_suspend(-1);
#endif
                g.mode = UM_PICKER;
            } else {
                g.power_confirm = 1;
            }
        }
        return;
    }

    if (g.mode == UM_MANAGE) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) &&
            g.manage_cursor > 0)
            g.manage_cursor--;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
                 g.manage_cursor < 2)
            g.manage_cursor++;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (g.manage_cursor == 0) {
                users_open_osk(s, OSK_RENAME);
                if (g.osk_open)
                    g.mode = UM_PICKER;
            } else if (g.manage_cursor == 1) {
                g.pending_create = 0;
                g.color_cursor = color_index(g.target_color);
                g.mode = UM_COLOR;
            } else {
                g.delete_cursor = 0;
                g.mode = UM_DELETE;
            }
        }
        return;
    }

    if (g.mode == UM_COLOR) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT))
            g.color_cursor = (g.color_cursor + 7) % 8;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
            g.color_cursor = (g.color_cursor + 1) % 8;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (g.pending_create) {
                char cname[16];
                snprintf(cname, sizeof(cname), "%s", k_colors[g.color_cursor]);
                users_create_and_sign_in(s, g.pending_name, cname);
            } else {
                users_update_profile(s, g.target_id, g.target_name,
                                     k_colors[g.color_cursor]);
            }
        }
        return;
    }

    if (g.mode == UM_DELETE) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN))
            g.delete_cursor = !g.delete_cursor;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.mode = UM_PICKER;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            users_delete_profile(s, g.target_id, g.delete_cursor == 0);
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

static Color
users_rgba(float r, float g, float b, float a)
{
    Color c;
    c.r = (unsigned char)(users_clampf(r, 0.0f, 1.0f) * 255.0f);
    c.g = (unsigned char)(users_clampf(g, 0.0f, 1.0f) * 255.0f);
    c.b = (unsigned char)(users_clampf(b, 0.0f, 1.0f) * 255.0f);
    c.a = (unsigned char)(users_clampf(a, 0.0f, 1.0f) * 255.0f);
    return c;
}

static int
users_circle_segments(float radius)
{
    int seg = (int)(radius * 1.1f);
    if (seg < 32) seg = 32;
    if (seg > 192) seg = 192;
    return seg;
}

static void
users_fill_circle(float cx, float cy, float radius,
                  float r, float g, float b, float a)
{
    if (radius <= 0.0f)
        return;
    DrawCircleSector((Vector2){ cx, cy }, radius, 0.0f, 360.0f,
                     users_circle_segments(radius), users_rgba(r, g, b, a));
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
    DrawRing((Vector2){ cx, cy }, inner, outer, 0.0f, 360.0f,
             users_circle_segments(outer), users_rgba(r, g, b, a));
}

static void
users_glow_ensure(void)
{
    if (g.glow_done)
        return;
    g.glow_done = true;
    {
        Image img = GenImageGradientRadial(256, 256, 0.0f, WHITE, BLANK);
        g.glow_tex = LoadTextureFromImage(img);
        UnloadImage(img);
    }
}

static void
users_draw_glow(float cx, float cy, float radius,
                float r, float g_out, float b, float a)
{
    if (g.glow_tex.id == 0 || radius <= 0.0f)
        return;
    DrawTexturePro(g.glow_tex,
                   (Rectangle){ 0.0f, 0.0f, (float)g.glow_tex.width,
                                (float)g.glow_tex.height },
                   (Rectangle){ cx - radius, cy - radius,
                                radius * 2.0f, radius * 2.0f },
                   (Vector2){ 0.0f, 0.0f }, 0.0f,
                   users_rgba(r, g_out, b, a));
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
        users_fill_circle(x + w * 0.5f, y + rad, rad, r, g_c, b, a);
        return;
    }
    render_draw_rect(x + rad, y, w - h, h, r, g_c, b, a);
    users_fill_circle(x + rad, y + rad, rad, r, g_c, b, a);
    users_fill_circle(x + w - rad, y + rad, rad, r, g_c, b, a);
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

typedef struct {
    const char *badge;
    const char *label;
} users_hint;

static void
users_draw_hints(struct playos_shell *s, float y,
                 const users_hint *hints, int n)
{
    float w = (float)s->output_width;
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float bscale = base * 0.30f;
    float lscale = base * 0.38f;
    float bh = (float)render_font_size(bscale) * 1.25f;
    float gap_in = base * 0.55f;
    float gap_out = base * 2.1f;
    float total = 0.0f;
    int i;
    float x;

    for (i = 0; i < n; i++) {
        float bw = render_text_width_bold(hints[i].badge, bscale) + base * 1.15f;
        if (bw < bh)
            bw = bh;
        total += bw + gap_in + render_text_width(hints[i].label, lscale);
        if (i + 1 < n)
            total += gap_out;
    }
    x = (w - total) * 0.5f;
    for (i = 0; i < n; i++) {
        float bw = render_text_width_bold(hints[i].badge, bscale) + base * 1.15f;
        float bfont = (float)render_font_size(bscale);
        float lfont = (float)render_font_size(lscale);
        if (bw < bh)
            bw = bh;
        users_draw_pill(x, y, bw, bh, 1.0f, 1.0f, 1.0f, 0.14f);
        users_text_center(hints[i].badge, x + bw * 0.5f,
                          y + (bh - bfont) * 0.30f, bscale,
                          1.0f, 1.0f, 1.0f, 0.96f, true);
        x += bw + gap_in;
        render_draw_text(hints[i].label, x, y + (bh - lfont) * 0.18f,
                         lscale, 0.84f, 0.88f, 0.95f, 0.90f);
        x += render_text_width(hints[i].label, lscale) + gap_out;
    }
}

static void
users_tile_text(int idx, const char **label, const char **color, int *kind)
{
    if (idx < g.count) {
        *label = g.users[idx].name;
        *color = g.users[idx].color;
        *kind = 0;
    } else if (idx == g.count) {
        *label = "Guest";
        *color = "slate";
        *kind = 1;
    } else {
        *label = "Add User";
        *color = "teal";
        *kind = 2;
    }
}

static void
users_color_at(int idx, float *r, float *g_out, float *b)
{
    const char *color = "slate";

    if (idx < 0)
        idx = 0;
    if (idx >= g.count + 2)
        idx = g.count + 1;
    if (idx < g.count)
        color = g.users[idx].color;
    else if (idx == g.count)
        color = "slate";
    else
        color = "teal";
    shell_profile_color_rgb(color, r, g_out, b);
}

static void
users_focus_rgb(float *r, float *g_out, float *b)
{
    int i0 = (int)floorf(g.pos);
    float frac = users_clampf(g.pos - (float)i0, 0.0f, 1.0f);
    float r0, g0, b0, r1, g1, b1;

    users_color_at(i0, &r0, &g0, &b0);
    users_color_at(i0 + 1, &r1, &g1, &b1);
    *r = r0 + (r1 - r0) * frac;
    *g_out = g0 + (g1 - g0) * frac;
    *b = b0 + (b1 - b0) * frac;
}

static void
users_draw_background(struct playos_shell *s, float fr, float fg, float fb)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    const struct media_bar_theme *t = media_bar_theme_get();
    float r0 = users_clampf(t->bg_r * 0.62f + 0.035f, 0.0f, 1.0f);
    float g0 = users_clampf(t->bg_g * 0.68f + 0.050f, 0.0f, 1.0f);
    float b0 = users_clampf(t->bg_b * 0.72f + 0.105f, 0.0f, 1.0f);
    float r1 = users_clampf(t->bg_r * 0.16f + 0.005f, 0.0f, 1.0f);
    float g1 = users_clampf(t->bg_g * 0.18f + 0.008f, 0.0f, 1.0f);
    float b1 = users_clampf(t->bg_b * 0.20f + 0.025f, 0.0f, 1.0f);
    float cy = h * 0.48f;
    int i;

    render_draw_rect_gradient_v(0.0f, 0.0f, w, h,
                                r0, g0, b0, 1.0f,
                                r1, g1, b1, 1.0f);

    /* Soft radial halo behind the focused avatar (PS5-style spotlight). */
    users_glow_ensure();
    users_draw_glow(w * 0.5f, cy, h * 0.72f, fr, fg, fb, 0.42f);
    users_draw_glow(w * 0.5f, cy, h * 0.40f, fr, fg, fb, 0.22f);

    /* Cool ambient wash on the far corners. */
    users_draw_glow(w * 0.06f, h * 0.14f, h * 0.68f, 0.18f, 0.40f, 0.92f, 0.18f);
    users_draw_glow(w * 0.95f, h * 0.84f, h * 0.62f, 0.32f, 0.24f, 0.86f, 0.16f);

    /* Deterministic sparse bokeh dots. */
    for (i = 0; i < 56; i++) {
        float fx = (float)((i * 173 + 37) % 1000) / 1000.0f;
        float fy = (float)((i * 271 + 89) % 1000) / 1000.0f * 0.82f;
        float rad = (i % 7 == 0) ? h * 0.0032f : h * 0.0015f;
        float a = 0.05f + (float)((i * 19) % 30) / 400.0f;
        users_fill_circle(fx * w, fy * h, rad, 0.72f, 0.84f, 1.0f, a);
    }

    /* Bottom vignette so the hint strip reads cleanly. */
    render_draw_rect_gradient_v(0.0f, h * 0.72f, w, h * 0.28f,
                                0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, 0.0f, 0.55f);
}

static void
users_draw_tile(struct playos_shell *s, int idx, float cx, float cy,
                float radius, float dist)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float focus = users_clampf(1.0f - dist, 0.0f, 1.0f);
    float alpha = users_clampf(1.0f - 0.30f * dist, 0.36f, 1.0f);
    float solid = alpha + (1.0f - alpha) * focus;
    const char *label;
    const char *color;
    int kind;
    float cr, cg, cb;
    float label_scale = base * (0.42f + 0.20f * focus);
    float label_font = (float)render_font_size(label_scale);
    float label_y = cy + radius + h * (0.015f + 0.007f * focus);
    float clip_w = w * (0.145f + 0.055f * focus);

    users_tile_text(idx, &label, &color, &kind);
    shell_profile_color_rgb(color, &cr, &cg, &cb);

    if (focus > 0.01f) {
        users_glow_ensure();
        users_draw_glow(cx, cy, radius * 2.15f, cr, cg, cb, 0.40f * focus);
    }
    users_fill_circle(cx, cy + radius * (0.05f + 0.01f * focus), radius * 1.04f,
                      0.0f, 0.0f, 0.0f, 0.30f + 0.12f * focus);

    if (kind == 2) {
        float ar, ag, ab;
        float len = radius * 0.62f;
        float thick = radius * 0.105f;

        shell_profile_color_rgb("teal", &ar, &ag, &ab);
        users_fill_circle(cx, cy, radius, 0.09f, 0.13f, 0.21f,
                          (0.72f + 0.22f * focus) * alpha);
        users_fill_circle(cx, cy, radius * 0.90f, ar, ag, ab,
                          (0.05f + 0.05f * focus) * alpha);
        users_ring(cx, cy, radius, radius * 0.022f + h * 0.0015f,
                   ar, ag, ab, (0.55f + 0.40f * focus) * alpha);
        users_ring(cx, cy, radius * 0.985f, radius * 0.010f + h * 0.0008f,
                   ar, ag, ab, (0.22f + 0.28f * focus) * alpha);
        render_draw_rect(cx - len, cy - thick * 0.5f, len * 2.0f, thick,
                         0.93f, 0.97f, 1.0f,
                         (0.65f + 0.35f * focus) * alpha);
        render_draw_rect(cx - thick * 0.5f, cy - len, thick, len * 2.0f,
                         0.93f, 0.97f, 1.0f,
                         (0.65f + 0.35f * focus) * alpha);
    } else {
        users_fill_circle(cx, cy, radius,
                          cr * 0.55f, cg * 0.55f, cb * 0.55f, solid);
        users_fill_circle(cx - radius * 0.03f, cy - radius * 0.04f,
                          radius * 0.90f, cr * 0.94f, cg * 0.94f, cb * 0.94f,
                          solid * (0.90f + 0.06f * focus));
        users_fill_circle(cx - radius * 0.24f, cy - radius * 0.28f,
                          radius * 0.56f, 1.0f, 1.0f, 1.0f,
                          (0.04f + 0.03f * focus) * alpha);
        users_ring(cx, cy, radius * 0.97f, radius * 0.012f + h * 0.0008f,
                   1.0f, 1.0f, 1.0f, 0.09f + 0.11f * focus);

        if (kind == 1) {
            users_fill_circle(cx, cy - radius * 0.16f, radius * 0.23f,
                              0.86f, 0.90f, 0.96f,
                              (0.78f + 0.14f * focus) * alpha);
            users_fill_circle(cx, cy + radius * 0.50f, radius * 0.41f,
                              0.86f, 0.90f, 0.96f,
                              (0.78f + 0.14f * focus) * alpha);
        } else {
            char initial[8];
            float iscale = base * (1.05f + 0.85f * focus);
            float iw;
            float ih = (float)render_font_size(iscale);
            float tx, ty;

            initial[0] = (char)toupper((unsigned char)(label[0] ? label[0] : '?'));
            initial[1] = '\0';
            iw = render_text_width_bold(initial, iscale);
            tx = cx - iw * 0.5f;
            ty = cy - ih * 0.46f;
            render_draw_text_bold(initial, tx + ih * 0.03f, ty + ih * 0.04f,
                                  iscale, 0.0f, 0.0f, 0.0f,
                                  (0.22f + 0.10f * focus) * alpha);
            render_draw_text_bold(initial, tx, ty, iscale, 1.0f, 1.0f, 1.0f,
                                  solid);
        }
    }

    if (focus > 0.01f) {
        users_ring(cx, cy, radius * 1.055f,
                   radius * 0.030f + h * 0.0015f,
                   1.0f, 1.0f, 1.0f, 0.95f * focus);
        users_ring(cx, cy, radius * 1.055f + radius * 0.045f,
                   radius * 0.010f + h * 0.0008f,
                   1.0f, 1.0f, 1.0f, 0.32f * focus);
    }

    render_begin_scissor((int)(cx - clip_w * 0.5f),
                         (int)(label_y - h * 0.01f),
                         (int)clip_w, (int)(label_font + h * 0.04f));
    users_text_center(label, cx, label_y, label_scale,
                      1.0f, 1.0f, 1.0f,
                      users_clampf(alpha * 0.92f + focus * 0.30f, 0.0f, 1.0f),
                      true);
    render_end_scissor();

    {
        const char *badge = NULL;
        bool accent = false;
        bool is_active = (kind == 0 &&
                          strcmp(g.users[idx].id, g.active) == 0);
        bool is_target = (idx == g.cursor);
        float bscale = base * 0.28f;
        float tw, ph, pw, by, ba;

        if (kind == 0) {
            if (is_active) {
                badge = "LAST USED";
                accent = true;
            } else if (is_target) {
                badge = "SIGN IN";
            }
        } else if (kind == 1) {
            if (is_target)
                badge = "TEMPORARY";
        } else {
            if (is_target)
                badge = "NEW PROFILE";
        }
        if (!badge)
            return;
        ba = is_active
                 ? users_clampf(alpha * 0.85f + focus * 0.35f, 0.0f, 1.0f)
                 : focus * 0.95f;
        if (ba < 0.04f)
            return;

        tw = render_text_width_bold(badge, bscale);
        ph = h * 0.034f;
        pw = tw + h * 0.024f;
        by = label_y + label_font + h * 0.013f;
        if (pw < ph)
            pw = ph;
        {
            float ty = by + (ph - (float)render_font_size(bscale)) * 0.34f;
            if (accent) {
                users_draw_pill(cx - pw * 0.5f, by, pw, ph,
                                cr, cg, cb, 0.22f * ba);
                users_text_center(badge, cx, ty, bscale,
                                  users_clampf(cr * 1.35f, 0.0f, 1.0f),
                                  users_clampf(cg * 1.35f, 0.0f, 1.0f),
                                  users_clampf(cb * 1.35f, 0.0f, 1.0f),
                                  0.95f * ba, true);
            } else if (kind == 2) {
                users_draw_pill(cx - pw * 0.5f, by, pw, ph,
                                0.22f, 0.78f, 0.72f, 0.20f * ba);
                users_text_center(badge, cx, ty, bscale,
                                  0.72f, 0.96f, 0.92f, 0.95f * ba, true);
            } else {
                users_draw_pill(cx - pw * 0.5f, by, pw, ph,
                                0.65f, 0.72f, 0.82f, 0.16f * ba);
                users_text_center(badge, cx, ty, bscale,
                                  0.82f, 0.86f, 0.94f, 0.85f * ba, true);
            }
        }
    }
}

static const char *
users_context_text(void)
{
    int idx = g.cursor;

    if (idx < g.count)
        return "Press A to sign in";
    if (idx == g.count)
        return "Guest session - saves, settings and screenshots are erased when you leave";
    return "Create a user - any name and colour, no PIN, age or account restrictions";
}

static void
users_draw_modal_box(struct playos_shell *s, float bw_frac, float bh_frac,
                     float *bx, float *by, float *bw, float *bh)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    const char *ac = g.target_color[0] ? g.target_color : "teal";
    float ar, ag, ab;
    float line = h * 0.002f;

    shell_profile_color_rgb(ac, &ar, &ag, &ab);
    render_draw_rect(0.0f, 0.0f, w, h, 0.01f, 0.02f, 0.04f, 0.74f);

    *bw = w * bw_frac;
    *bh = h * bh_frac;
    *bx = (w - *bw) * 0.5f;
    *by = (h - *bh) * 0.5f;

    render_draw_rect(*bx + h * 0.006f, *by + h * 0.012f, *bw, *bh,
                     0.0f, 0.0f, 0.0f, 0.35f);
    render_draw_rect_gradient_v(*bx, *by, *bw, *bh,
        users_clampf(t->bg_r * 1.65f + 0.045f, 0.0f, 1.0f),
        users_clampf(t->bg_g * 1.75f + 0.050f, 0.0f, 1.0f),
        users_clampf(t->bg_b * 1.75f + 0.075f, 0.0f, 1.0f), 0.97f,
        users_clampf(t->bg_r * 0.85f + 0.015f, 0.0f, 1.0f),
        users_clampf(t->bg_g * 0.90f + 0.018f, 0.0f, 1.0f),
        users_clampf(t->bg_b * 0.95f + 0.030f, 0.0f, 1.0f), 0.98f);
    render_draw_rect(*bx, *by, *bw, line, 1.0f, 1.0f, 1.0f, 0.18f);
    render_draw_rect(*bx, *by + *bh - line, *bw, line,
                     1.0f, 1.0f, 1.0f, 0.10f);
    render_draw_rect(*bx, *by, line, *bh, 1.0f, 1.0f, 1.0f, 0.08f);
    render_draw_rect(*bx + *bw - line, *by, line, *bh,
                     1.0f, 1.0f, 1.0f, 0.08f);
    render_draw_rect(*bx, *by, *bw, h * 0.004f, ar, ag, ab, 0.85f);
}

static void
users_draw_power(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    static const char *rows[3] = { "Rest Mode", "Restart", "Turn Off" };
    int i;

    if (g.power_confirm) {
        const char *title = (g.power_cursor == 1) ? "Restart PlayOS?"
                                                  : "Turn Off PlayOS?";
        users_draw_modal_box(s, 0.42f, 0.30f, &bx, &by, &bw, &bh);
        render_draw_text_bold("POWER", bx + bw * 0.07f, by + bh * 0.09f,
                              base * 0.28f, 0.68f, 0.78f, 0.95f, 0.85f);
        users_text_center(title, bx + bw * 0.5f, by + bh * 0.30f,
                          base * 0.50f, 1.0f, 1.0f, 1.0f, 1.0f, true);
        users_text_center("Any open games will close.",
                          bx + bw * 0.5f, by + bh * 0.50f, base * 0.34f,
                          t->dim_r, t->dim_g, t->dim_b, 0.9f, false);
        {
            users_hint hints[2] = { { "A", "Confirm" }, { "B", "Cancel" } };
            users_draw_hints(s, by + bh * 0.72f, hints, 2);
        }
        return;
    }

    users_draw_modal_box(s, 0.38f, 0.45f, &bx, &by, &bw, &bh);
    render_draw_text_bold("POWER", bx + bw * 0.07f, by + bh * 0.075f,
                          base * 0.28f, 0.68f, 0.78f, 0.95f, 0.85f);
    render_draw_text_bold("Console", bx + bw * 0.07f, by + bh * 0.17f,
                          base * 0.54f, 1.0f, 1.0f, 1.0f, 1.0f);
    for (i = 0; i < 3; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float row_h = h * 0.062f;
        float row_gap = h * 0.012f;
        float ry = by + bh * 0.34f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.48f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == g.power_cursor);
        if (sel) {
            users_draw_pill(rx, ry, rw, row_h,
                            t->focus_r, t->focus_g, t->focus_b, 0.28f);
            users_draw_pill(rx + rw * 0.02f, ry + row_h * 0.22f,
                            rw * 0.012f + h * 0.005f, row_h * 0.56f,
                            1.0f, 1.0f, 1.0f, 0.90f);
        }
        render_draw_text(rows[i], rx + rw * 0.07f,
                         ry + (row_h - rf) * 0.32f, row_scale,
                         sel ? 1.0f : 0.68f, sel ? 1.0f : 0.72f,
                         sel ? 1.0f : 0.82f, sel ? 1.0f : 0.88f);
    }
    {
        users_hint hints[2] = { { "A", "Select" }, { "B", "Back" } };
        users_draw_hints(s, by + bh * 0.88f, hints, 2);
    }
}

static void
users_draw_manage(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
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

    users_draw_modal_box(s, 0.40f, 0.45f, &bx, &by, &bw, &bh);
    shell_profile_color_rgb(g.target_color, &cr, &cg, &cb);

    render_draw_text_bold("USER OPTIONS", bx + bw * 0.08f, by + bh * 0.075f,
                          base * 0.28f, 0.68f, 0.78f, 0.95f, 0.85f);
    {
        float r = h * 0.028f;
        float ax = bx + bw * 0.13f;
        float ay = by + bh * 0.20f;
        float name_font = (float)render_font_size(base * 0.55f);
        users_fill_circle(ax, ay, r, cr, cg, cb, 1.0f);
        users_ring(ax, ay, r, r * 0.06f, 1.0f, 1.0f, 1.0f, 0.35f);
        render_draw_text_bold(g.target_name, ax + r * 1.5f,
                              ay - name_font * 0.42f, base * 0.55f,
                              1.0f, 1.0f, 1.0f, 1.0f);
    }

    for (i = 0; i < 3; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float ry = by + bh * 0.36f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.48f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == g.manage_cursor);
        if (sel) {
            users_draw_pill(rx, ry, rw, row_h,
                            t->focus_r, t->focus_g, t->focus_b, 0.28f);
            users_draw_pill(rx + rw * 0.02f, ry + row_h * 0.22f,
                            rw * 0.012f + h * 0.005f, row_h * 0.56f,
                            1.0f, 1.0f, 1.0f, 0.90f);
        }
        render_draw_text(rows[i], rx + rw * 0.07f,
                         ry + (row_h - rf) * 0.32f, row_scale,
                         sel ? 1.0f : 0.68f, sel ? 1.0f : 0.72f,
                         sel ? 1.0f : 0.82f, sel ? 1.0f : 0.88f);
    }

    {
        users_hint hints[2] = { { "A", "Select" }, { "B", "Back" } };
        users_draw_hints(s, by + bh * 0.88f, hints, 2);
    }
}

static void
users_draw_color(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    float step, cx, cy;
    char title[160];
    char cname[24];
    int i;

    users_draw_modal_box(s, 0.52f, 0.38f, &bx, &by, &bw, &bh);
    snprintf(title, sizeof(title), "%s",
             g.pending_create ? g.pending_name : g.target_name);
    render_draw_text_bold(g.pending_create ? "NEW USER" : "CHANGE COLOUR",
                          bx + bw * 0.07f, by + bh * 0.085f,
                          base * 0.28f, 0.68f, 0.78f, 0.95f, 0.85f);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.18f,
                          base * 0.54f, 1.0f, 1.0f, 1.0f, 1.0f);

    cy = by + bh * 0.48f;
    step = (bw * 0.86f) / 8.0f;
    cx = bx + bw * 0.07f + step * 0.5f;
    users_glow_ensure();
    {
        float rr, gg, bb;
        shell_profile_color_rgb(k_colors[g.color_cursor], &rr, &gg, &bb);
        users_draw_glow(cx + step * (float)g.color_cursor, cy,
                        step * 0.85f, rr, gg, bb, 0.34f);
    }
    for (i = 0; i < 8; i++) {
        float rr, gg, bb;
        bool sel = (i == g.color_cursor);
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

    snprintf(cname, sizeof(cname), "%s", k_colors[g.color_cursor]);
    for (i = 0; cname[i]; i++)
        cname[i] = (char)toupper((unsigned char)cname[i]);
    users_text_center(cname, bx + bw * 0.5f, by + bh * 0.67f,
                      base * 0.38f, 0.86f, 0.90f, 0.96f, 0.92f, true);

    {
        users_hint hints[3] = { { "L/R", "Colour" }, { "A", "Confirm" }, { "B", "Cancel" } };
        users_draw_hints(s, by + bh * 0.84f, hints, 3);
    }
    (void)t;
}

static void
users_draw_delete(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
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

    users_draw_modal_box(s, 0.47f, 0.42f, &bx, &by, &bw, &bh);
    snprintf(title, sizeof(title), "Delete %s?", g.target_name);
    render_draw_text_bold("DELETE USER", bx + bw * 0.07f, by + bh * 0.085f,
                          base * 0.28f, 1.0f, 0.55f, 0.52f, 0.90f);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.18f,
                          base * 0.54f, 1.0f, 1.0f, 1.0f, 1.0f);

    for (i = 0; i < 2; i++) {
        float rx = bx + bw * 0.06f;
        float rw = bw * 0.88f;
        float ry = by + bh * 0.38f + (float)i * (row_h + row_gap);
        float row_scale = base * 0.44f;
        float rf = (float)render_font_size(row_scale);
        bool sel = (i == g.delete_cursor);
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

    users_text_center(g.delete_cursor == 0 ? "This cannot be undone."
                                           : "The profile is removed; files stay on disk.",
                      bx + bw * 0.5f, by + bh * 0.72f, base * 0.32f,
                      t->dim_r, t->dim_g, t->dim_b, 0.85f, false);

    {
        users_hint hints[2] = { { "A", "Confirm" }, { "B", "Cancel" } };
        users_draw_hints(s, by + bh * 0.86f, hints, 2);
    }
}

bool
screen_users_busy(const struct playos_shell *s)
{
    if (g.osk_open || g.mode != UM_PICKER)
        return true;
    if (s && !s->reduce_motion &&
        fabsf(g.pos - (float)g.cursor) > 0.002f)
        return true;
    return g.message[0] && s && s->elapsed_time < g.message_until;
}

void
screen_users_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;
    int total = g.count + 2;
    float fr = 0.42f, fg = 0.62f, fb = 0.95f;
    float cy = h * 0.48f;
    float pitch = w * 0.195f;
    float rsel = h * 0.145f;

    if (w <= 0 || h <= 0)
        return;

    users_focus_rgb(&fr, &fg, &fb);
    render_begin_frame(0.015f, 0.022f, 0.045f, 1.0f);
    users_draw_background(s, fr, fg, fb);

    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &ar, &ag, &ab);
        users_text_center("PLAYOS", w * 0.5f, h * 0.055f, base * 0.30f,
                          users_clampf(ar * 1.25f, 0.0f, 1.0f),
                          users_clampf(ag * 1.25f, 0.0f, 1.0f),
                          users_clampf(ab * 1.25f, 0.0f, 1.0f),
                          0.90f, true);
        users_text_center(s->users_from_switch ? "Switch User"
                                               : "Who's using this console?",
                          w * 0.5f, h * 0.085f, base * 1.45f,
                          1.0f, 1.0f, 1.0f, 0.98f, true);
        users_text_center(s->users_from_switch ? "Choose a user to continue"
                                               : "Select a user to continue",
                          w * 0.5f, h * 0.185f, base * 0.46f,
                          t->dim_r, t->dim_g, t->dim_b, 0.95f, false);
        users_draw_pill(w * 0.5f - w * 0.035f, h * 0.235f,
                        w * 0.07f, h * 0.004f,
                        ar, ag, ab, 0.75f);
    }

    if (total <= 5) {
        /* Few profiles: whole row centred, selection scales/slides smoothly. */
        float row_pitch = w * (total <= 3 ? 0.20f : 0.175f);
        int order[5];
        int i, j;

        for (i = 0; i < total; i++)
            order[i] = i;
        for (i = 0; i < total; i++) {
            for (j = i + 1; j < total; j++) {
                float da = fabsf((float)order[i] - g.pos);
                float db = fabsf((float)order[j] - g.pos);
                if (db > da) {
                    int tmp = order[i];
                    order[i] = order[j];
                    order[j] = tmp;
                }
            }
        }
        for (i = 0; i < total; i++) {
            int idx = order[i];
            float dist = fabsf((float)idx - g.pos);
            float rdist = users_clampf(dist, 0.0f, 2.4f);
            float r = rsel / (1.0f + 0.30f * rdist);
            float x = w * 0.5f +
                      ((float)idx - (float)(total - 1) * 0.5f) * row_pitch;
            users_draw_tile(s, idx, x, cy, r, dist);
        }
    } else {
        int ids[9];
        int n = 0;
        int lo = (int)floorf(g.pos) - 3;
        int hi = (int)ceilf(g.pos) + 3;
        int i, j;

        if (lo < 0) lo = 0;
        if (hi >= total) hi = total - 1;
        for (i = lo; i <= hi && n < 9; i++)
            ids[n++] = i;
        for (i = 0; i < n; i++) {
            for (j = i + 1; j < n; j++) {
                float da = fabsf((float)ids[i] - g.pos);
                float db = fabsf((float)ids[j] - g.pos);
                if (db > da) {
                    int tmp = ids[i];
                    ids[i] = ids[j];
                    ids[j] = tmp;
                }
            }
        }
        for (i = 0; i < n; i++) {
            int idx = ids[i];
            float dist = fabsf((float)idx - g.pos);
            float rdist = users_clampf(dist, 0.0f, 2.4f);
            float r = rsel / (1.0f + 0.30f * rdist);
            float x = w * 0.5f + ((float)idx - g.pos) * pitch;
            if (x < -rsel || x > w + rsel)
                continue;
            users_draw_tile(s, idx, x, cy, r, dist);
        }
    }

    if (g.message[0] && s->elapsed_time < g.message_until) {
        float mscale = base * 0.42f;
        float mw = render_text_width(g.message, mscale);
        float ph = h * 0.042f;
        float pw = mw + h * 0.04f;
        users_draw_pill((w - pw) * 0.5f, h * 0.795f, pw, ph,
                        0.0f, 0.0f, 0.0f, 0.62f);
        users_text_center(g.message, w * 0.5f,
                          h * 0.795f + (ph - (float)render_font_size(mscale)) * 0.34f,
                          mscale, 0.95f, 0.97f, 1.0f, 1.0f, false);
    } else if (!g.osk_open) {
        users_text_center(users_context_text(), w * 0.5f, h * 0.82f,
                          base * 0.36f,
                          t->dim_r, t->dim_g, t->dim_b, 0.80f, false);
    }

    if (!g.osk_open) {
        users_hint hints[5];
        int n = 0;
        hints[n].badge = "A"; hints[n].label = "Sign in"; n++;
        hints[n].badge = "X"; hints[n].label = "Manage"; n++;
        if (s->users_from_switch) {
            hints[n].badge = "B"; hints[n].label = "Back"; n++;
        }
        hints[n].badge = "L1/R1"; hints[n].label = "Browse"; n++;
        hints[n].badge = "START"; hints[n].label = "Power"; n++;
        users_draw_hints(s, h * 0.885f, hints, n);
    }

    if (g.osk_open) {
        render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.42f);
        if (g.osk_text[0])
            users_text_center(g.osk_text, w * 0.5f, h * 0.80f,
                              base * 0.55f, 1.0f, 1.0f, 1.0f, 0.95f, true);
    } else if (g.mode == UM_POWER) {
        users_draw_power(s);
    } else if (g.mode == UM_MANAGE) {
        users_draw_manage(s);
    } else if (g.mode == UM_COLOR) {
        users_draw_color(s);
    } else if (g.mode == UM_DELETE) {
        users_draw_delete(s);
    }
}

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
    UM_DELETE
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
    int    mode;
    int    manage_cursor;
    int    delete_cursor;      /* 0 erase data, 1 remove user only */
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
    memset(&g, 0, sizeof(g));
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

void
screen_users_update(struct playos_shell *s)
{
    int total = g.count + 2;

    if (s->is_suspended)
        return;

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

static void
users_draw_tile(struct playos_shell *s, int idx, float x, float y,
                float w, float h)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    bool focused = (idx == g.cursor);
    char initial[8];
    const char *label;
    const char *sub = NULL;
    const char *color = "slate";
    float cr, cg, cb;
    float cx = x + w * 0.5f;
    float cy = y + h * 0.38f;
    float radius = w * 0.18f;

    if (idx < g.count) {
        const struct user_entry *u = &g.users[idx];
        label = u->name;
        color = u->color;
        initial[0] = u->name[0] ? u->name[0] : '?';
        initial[1] = '\0';
        if (strcmp(u->id, g.active) == 0)
            sub = "Last used";
    } else if (idx == g.count) {
        label = "Guest";
        sub = "Temporary";
        color = "slate";
        snprintf(initial, sizeof(initial), "G");
    } else {
        label = "Add User";
        sub = "No restrictions";
        color = "teal";
        snprintf(initial, sizeof(initial), "+");
    }

    shell_profile_color_rgb(color, &cr, &cg, &cb);

    render_draw_rect(x, y, w, h,
                     t->focus_r * 0.28f, t->focus_g * 0.28f, t->focus_b * 0.28f,
                     focused ? 0.95f : 0.55f);
    if (focused) {
        DrawRectangleLinesEx((Rectangle){ x, y, w, h }, 3.0f,
                             (Color){ (unsigned char)(t->focus_r * 255),
                                      (unsigned char)(t->focus_g * 255),
                                      (unsigned char)(t->focus_b * 255),
                                      255 });
    }

    render_draw_circle(cx, cy, radius, cr, cg, cb, 1.0f);
    {
        float iw = render_text_width_bold(initial, base * 0.9f);
        render_draw_text_bold(initial, cx - iw * 0.5f,
                              cy - base * 0.45f, base * 0.9f,
                              0.05f, 0.06f, 0.09f, 1.0f);
    }

    render_begin_scissor((int)x, (int)y, (int)w, (int)h);
    {
        float lw = render_text_width_bold(label, base * 0.56f);
        render_draw_text_bold(label, cx - lw * 0.5f, y + h * 0.64f,
                              base * 0.56f, t->text_r, t->text_g, t->text_b,
                              1.0f);
    }
    if (sub) {
        float sw = render_text_width(sub, base * 0.38f);
        render_draw_text(sub, cx - sw * 0.5f, y + h * 0.78f, base * 0.38f,
                         t->dim_r, t->dim_g, t->dim_b, 0.95f);
    }
    render_end_scissor();

    if (idx == g.count && idx == g.cursor) {
        /* Guest explanation in the footer area already; keep tile clean. */
    }
}

static void
users_draw_modal_box(struct playos_shell *s, float *bx, float *by,
                     float *bw, float *bh)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.55f);
    *bw = w * 0.42f;
    *bh = h * 0.36f;
    *bx = (w - *bw) * 0.5f;
    *by = (h - *bh) * 0.5f;
    render_draw_rect(*bx, *by, *bw, *bh,
                     t->bg_r * 1.25f + 0.03f, t->bg_g * 1.25f + 0.03f,
                     t->bg_b * 1.25f + 0.03f, 0.98f);
    DrawRectangleLinesEx((Rectangle){ *bx, *by, *bw, *bh }, 2.0f,
                         (Color){ (unsigned char)(t->focus_r * 255),
                                  (unsigned char)(t->focus_g * 255),
                                  (unsigned char)(t->focus_b * 255),
                                  255 });
}

static void
users_draw_manage(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    static const char *rows[3] = {
        "Rename", "Change colour", "Delete"
    };

    users_draw_modal_box(s, &bx, &by, &bw, &bh);
    render_begin_scissor((int)bx, (int)by, (int)bw, (int)bh);
    render_draw_text_bold(g.target_name, bx + bw * 0.08f, by + bh * 0.10f,
                          base * 0.62f, t->text_r, t->text_g, t->text_b, 1.0f);
    for (int i = 0; i < 3; i++) {
        float ry = by + bh * (0.30f + 0.16f * (float)i);
        if (i == g.manage_cursor) {
            render_draw_rect(bx + bw * 0.05f, ry - base * 0.22f,
                             bw * 0.90f, base * 1.6f,
                             t->focus_r, t->focus_g, t->focus_b, 0.35f);
        }
        render_draw_text(rows[i], bx + bw * 0.10f, ry, base * 0.50f,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    }
    render_end_scissor();
    render_draw_text("A: Select   B: Back", bx + bw * 0.08f,
                     by + bh * 0.86f, base * 0.40f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

static void
users_draw_color(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    char title[160];
    float step, cx;

    users_draw_modal_box(s, &bx, &by, &bw, &bh);
    snprintf(title, sizeof(title), "%s — %s",
             g.pending_create ? "New user" : "Change colour",
             g.pending_create ? g.pending_name : g.target_name);
    render_begin_scissor((int)bx, (int)by, (int)bw, (int)bh);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.10f,
                          base * 0.58f, t->text_r, t->text_g, t->text_b, 1.0f);
    render_end_scissor();

    step = (bw * 0.86f) / 8.0f;
    cx = bx + bw * 0.07f + step * 0.5f;
    for (int i = 0; i < 8; i++) {
        float rr, gg, bb;
        float cy = by + bh * 0.48f;
        shell_profile_color_rgb(k_colors[i], &rr, &gg, &bb);
        render_draw_circle(cx, cy, step * 0.32f, rr, gg, bb, 1.0f);
        if (i == g.color_cursor) {
            render_draw_circle_lines(cx, cy, step * 0.40f,
                                     t->focus_r, t->focus_g, t->focus_b, 1.0f);
            render_draw_circle_lines(cx, cy, step * 0.44f,
                                     t->focus_r, t->focus_g, t->focus_b, 0.5f);
        }
        cx += step;
    }
    render_draw_text("Left/Right: Colour   A: Confirm   B: Cancel",
                     bx + bw * 0.07f, by + bh * 0.78f, base * 0.38f,
                     t->dim_r, t->dim_g, t->dim_b, 0.95f);
}

static void
users_draw_delete(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float base = (float)s->output_height / 240.0f * s->dpi_scale;
    float bx, by, bw, bh;
    char title[160];
    static const char *rows[2] = {
        "Delete user and saved data",
        "Remove user only (keeps files)"
    };

    users_draw_modal_box(s, &bx, &by, &bw, &bh);
    snprintf(title, sizeof(title), "Delete %s?", g.target_name);
    render_begin_scissor((int)bx, (int)by, (int)bw, (int)bh);
    render_draw_text_bold(title, bx + bw * 0.07f, by + bh * 0.10f,
                          base * 0.58f, t->text_r, t->text_g, t->text_b, 1.0f);
    for (int i = 0; i < 2; i++) {
        float ry = by + bh * (0.32f + 0.18f * (float)i);
        if (i == g.delete_cursor) {
            render_draw_rect(bx + bw * 0.05f, ry - base * 0.22f,
                             bw * 0.90f, base * 1.7f,
                             1.0f, 0.35f, 0.30f, 0.35f);
            render_draw_text(rows[i], bx + bw * 0.10f, ry, base * 0.46f,
                             1.0f, 0.72f, 0.68f, 1.0f);
        } else {
            render_draw_text(rows[i], bx + bw * 0.10f, ry, base * 0.46f,
                             t->text_r, t->text_g, t->text_b, 1.0f);
        }
    }
    render_end_scissor();
    render_draw_text("A: Confirm   B: Cancel", bx + bw * 0.07f,
                     by + bh * 0.84f, base * 0.40f,
                     t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

bool
screen_users_busy(const struct playos_shell *s)
{
    if (g.osk_open || g.mode != UM_PICKER)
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
    int page = g.cursor / USER_TILES_PER_PAGE;
    int pages = (total + USER_TILES_PER_PAGE - 1) / USER_TILES_PER_PAGE;
    float margin = w * 0.07f;
    float gap = w * 0.025f;
    float tile_w = (w - margin * 2.0f - gap * (USER_COLS - 1)) / USER_COLS;
    float tile_h = h * 0.24f;
    float top = h * 0.28f;
    char page_text[64];

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    render_draw_text_bold(s->users_from_switch ? "Switch User"
                                               : "Who's using this console?",
                          margin, h * 0.09f, base * 0.92f,
                          t->text_r, t->text_g, t->text_b, 1.0f);
    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &ar, &ag, &ab);
        render_draw_rect(margin, h * 0.155f, w - margin * 2.0f,
                         base * 0.10f, ar, ag, ab, 0.7f);
    }
    if (pages > 1) {
        snprintf(page_text, sizeof(page_text), "Page %d/%d", page + 1, pages);
        render_draw_text(page_text, w - margin -
                         render_text_width(page_text, base * 0.46f),
                         h * 0.095f, base * 0.46f,
                         t->dim_r, t->dim_g, t->dim_b, 1.0f);
    }

    for (int slot = 0; slot < USER_TILES_PER_PAGE; slot++) {
        int idx = page * USER_TILES_PER_PAGE + slot;
        int col = slot % USER_COLS;
        int row = slot / USER_COLS;
        float x = margin + (float)col * (tile_w + gap);
        float y = top + (float)row * (tile_h + h * 0.045f);
        if (idx >= total)
            break;
        users_draw_tile(s, idx, x, y, tile_w, tile_h);
    }

    render_draw_text("A: Sign in   X: Manage   B: Back   L1/R1: Page",
                     margin, h * 0.865f, base * 0.44f,
                     t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_draw_text("Local profiles are not password-protected; Guest data is erased on sign-out.",
                     margin, h * 0.895f, base * 0.34f,
                     t->dim_r, t->dim_g, t->dim_b, 0.75f);

    if (g.osk_open) {
        render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.35f);
        render_draw_text(g.osk_text, margin, h * 0.80f, base * 0.6f,
                         t->text_r, t->text_g, t->text_b, 1.0f);
    } else if (g.mode == UM_MANAGE) {
        users_draw_manage(s);
    } else if (g.mode == UM_COLOR) {
        users_draw_color(s);
    } else if (g.mode == UM_DELETE) {
        users_draw_delete(s);
    }

    if (g.message[0] && s->elapsed_time < g.message_until) {
        float mw = render_text_width(g.message, base * 0.48f);
        render_draw_rect((w - mw) * 0.5f - base * 0.6f, h * 0.75f,
                         mw + base * 1.2f, base * 1.6f,
                         0.0f, 0.0f, 0.0f, 0.65f);
        render_draw_text(g.message, (w - mw) * 0.5f, h * 0.775f,
                         base * 0.48f, t->text_r, t->text_g, t->text_b, 1.0f);
    }
}

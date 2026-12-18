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
#include "ui_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "shell_hud.h"
#include "shell_icons.h"
#include "icon_registry.h"
#include "login_design.h"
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
#include <time.h>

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
    long long last_active_at;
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
        } else if (strcmp(key, "last_active_at") == 0) {
            char *end = NULL;
            e->last_active_at = strtoll(p, &end, 10);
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
            g.cursor = i + 1;   /* display order: 0 is Create New User */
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
    if (idx <= 0) {
        users_open_osk(s, OSK_ADD);
    } else if (idx <= g.count) {
        int u = idx - 1;
        users_sign_in(s, g.users[u].id, g.users[u].name,
                      g.users[u].color);
    } else {
        users_sign_in(s, "guest", "Guest", "slate");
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
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT))
            g.cursor = (g.cursor + total - 1) % total;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                 shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT))
            g.cursor = (g.cursor + 1) % total;
        else if (shell_input_button_pressed(s, PLAYOS_BUTTON_L1)) {
            g.cursor = (g.cursor + total - 1) % total;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_R1)) {
            g.cursor = (g.cursor + 1) % total;
        }

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            users_activate_tile(s, g.cursor);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            if (g.cursor >= 1 && g.cursor <= g.count) {
                int u = g.cursor - 1;
                snprintf(g.target_id, sizeof(g.target_id), "%s",
                         g.users[u].id);
                snprintf(g.target_name, sizeof(g.target_name), "%s",
                         g.users[u].name);
                snprintf(g.target_color, sizeof(g.target_color), "%s",
                         g.users[u].color);
                g.manage_cursor = 0;
                g.mode = UM_MANAGE;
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
users_draw_hint_row(struct playos_shell *s, const users_hint *hints, int n,
                    float y, bool right)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float scale = ui_font_scale(h, UI_FONT_META_FRAC);
    float bscale = scale * 0.78f;
    float d = h * 0.033f;
    float gap_in = h * 0.009f;
    float gap_out = h * 0.022f;
    float pad_x = h * 0.016f;
    float pad_y = h * 0.011f;
    float pill_h = d + pad_y * 2.0f;
    float lfont = (float)render_font_size(scale);
    float widths[8];
    float total = 0.0f;
    float max_bw = 0.0f;
    float x, content_y;

    if (n > 8)
        n = 8;
    for (int i = 0; i < n; i++) {
        float bw;
        if (strcmp(hints[i].badge, "START") == 0)
            continue;
        bw = render_text_width_bold(hints[i].badge, bscale);
        if (bw > max_bw)
            max_bw = bw;
    }
    if (max_bw > d * 0.78f)
        bscale *= (d * 0.78f) / max_bw;
    float bfont = (float)render_font_size(bscale);
    for (int i = 0; i < n; i++) {
        widths[i] = d + gap_in + render_text_width(hints[i].label, scale);
        total += widths[i] + (i ? gap_out : 0.0f);
    }
    if (right) {
        total += pad_x * 2.0f;
        x = w - w * UI_SIDE_MARGIN_FRAC - total;
        if (x < w * UI_SIDE_MARGIN_FRAC)
            x = w * UI_SIDE_MARGIN_FRAC;
        render_draw_rect_rounded(x, y, total, pill_h, pill_h * 0.5f,
                                 t->bg_r * 0.45f, t->bg_g * 0.45f,
                                 t->bg_b * 0.45f, 0.60f);
        render_draw_rect_rounded_lines(x, y, total, pill_h, pill_h * 0.5f,
                                       1.2f, t->text_r, t->text_g,
                                       t->text_b, 0.24f);
        x += pad_x;
        content_y = y + pad_y;
    } else {
        x = (w - total) * 0.5f;
        if (x < w * UI_SIDE_MARGIN_FRAC)
            x = w * UI_SIDE_MARGIN_FRAC;
        content_y = y;
    }
    for (int i = 0; i < n; i++) {
        float cx = x + d * 0.5f;
        float cy = content_y + d * 0.5f;
        users_ring(cx, cy, d * 0.5f, 1.4f,
                   t->text_r, t->text_g, t->text_b, 0.78f);
        if (strcmp(hints[i].badge, "START") == 0) {
            float lw = d * 0.40f;
            float lh = 1.6f;
            float step = d * 0.17f;
            for (int k = -1; k <= 1; k++)
                render_draw_rect(cx - lw * 0.5f,
                                 cy + (float)k * step - lh * 0.5f,
                                 lw, lh, t->text_r, t->text_g, t->text_b,
                                 0.95f);
        } else {
            float tw = render_text_width_bold(hints[i].badge, bscale);
            render_draw_text_bold(hints[i].badge, cx - tw * 0.5f,
                                  cy - bfont * 0.5f, bscale,
                                  t->text_r, t->text_g, t->text_b, 0.95f);
        }
        x += d + gap_in;
        render_draw_text_clipped(hints[i].label, x,
                                 content_y + (d - lfont) * 0.50f,
                                 scale, w * 0.30f,
                                 t->text_r, t->text_g, t->text_b, 0.90f);
        x += render_text_width(hints[i].label, scale) + gap_out;
    }
}

static void
users_draw_hints(struct playos_shell *s, float y,
                 const users_hint *hints, int n)
{
    users_draw_hint_row(s, hints, n, y, false);
}

static void
users_tile_text(int idx, const char **label, const char **color, int *kind)
{
    if (idx <= 0) {
        *label = "Create New User";
        *color = "teal";
        *kind = 2;
    } else if (idx <= g.count) {
        *label = g.users[idx - 1].name;
        *color = g.users[idx - 1].color;
        *kind = 0;
    } else {
        *label = "Guest";
        *color = "slate";
        *kind = 1;
    }
}

static void
users_draw_glow_ellipse(float cx, float cy, float rx, float ry,
                        float r, float g_out, float b, float a)
{
    if (g.glow_tex.id == 0 || rx <= 0.0f || ry <= 0.0f)
        return;
    DrawTexturePro(g.glow_tex,
                   (Rectangle){ 0.0f, 0.0f, (float)g.glow_tex.width,
                                (float)g.glow_tex.height },
                   (Rectangle){ cx - rx, cy - ry, rx * 2.0f, ry * 2.0f },
                   (Vector2){ 0.0f, 0.0f }, 0.0f,
                   users_rgba(r, g_out, b, a));
}

static void
users_draw_waves(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float design_w = w / u;
    float base = h * 0.55f;
    float time = (float)s->bg_anim_time * 0.48f;

    for (int i = 0; i < 10; i++) {
        float amp = (62.0f + (float)i * 4.0f) * u;
        float phase = time + (float)i * 0.20f;
        float offset = base + ((float)i - 5.0f) * 13.0f * u;
        float alpha = 0.10f + (float)(i % 3) * 0.05f;
        float lw = (i == 4 ? 2.2f : 1.3f) * u;
        float px = 0.0f, py = 0.0f;
        const int segs = 140;

        for (int k = 0; k <= segs; k++) {
            float xd = design_w * (float)k / (float)segs;
            float y = offset
                    + sinf(xd * 0.0032f + phase) * amp
                    + cosf(xd * 0.0032f * 0.55f - phase * 0.65f)
                      * amp * 0.45f;
            float xs = xd * u;
            if (k > 0)
                render_draw_line(px, py, xs, y, lw,
                                 LD_WAVE_R, LD_WAVE_G, LD_WAVE_B, alpha);
            px = xs;
            py = y;
        }
    }
}

static void
users_draw_background(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    render_draw_rect_gradient_v(0.0f, 0.0f, w, h * 0.5f,
                                LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B,
                                1.0f,
                                LD_BG_MID_R, LD_BG_MID_G, LD_BG_MID_B, 1.0f);
    render_draw_rect_gradient_v(0.0f, h * 0.5f, w, h * 0.5f,
                                LD_BG_MID_R, LD_BG_MID_G, LD_BG_MID_B, 1.0f,
                                LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B,
                                1.0f);
    users_draw_waves(s, u);
    users_glow_ensure();
    users_draw_glow_ellipse(w * 0.5f, h * 0.5f, 380.0f * u, 210.0f * u,
                            LD_GLOW_CYAN_R, LD_GLOW_CYAN_G, LD_GLOW_CYAN_B,
                            0.16f);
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
        DrawRing((Vector2){ cx, cy }, inner, outer, a0, a0 + span, 6,
                 users_rgba(r, g_out, b, a));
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
users_draw_card(struct playos_shell *s, int idx, float cx, float row_cy,
                float u, float focus, float depth, float opacity)
{
    const char *label;
    const char *color_unused;
    int kind;
    float f = users_clampf(focus, 0.0f, 1.0f);
    bool is_focus = (idx == g.cursor);
    float base_w, base_h, cs, su, cw, ch, left, top, radius;
    float base_op, card_a, fill_r, fill_g, fill_b, fill_a;
    float border_r, border_g, border_b, border_a, border_thick;
    float pad, inner_w, content_h, title_design, sub_design;
    float title_scale, sub_scale, title_px, sub_px, gap_xs, block_h;
    float av_design, av_d, av_r, av_cx, av_cy;
    float ur, ug, ub, ua, aur, aug, aub, aua;
    float base_br, base_bg, base_bb, base_ba, br, bg_c, bb, ba, bthick;
    float icr, icg, icb, ica;
    const char *title;
    char subtitle[96];

    users_tile_text(idx, &label, &color_unused, &kind);
    (void)color_unused;

    base_w = (LD_CARD_W + (LD_CARD_SEL_W - LD_CARD_W) * f) * u * depth;
    base_h = (LD_CARD_H + (LD_CARD_SEL_H - LD_CARD_H) * f) * u * depth;
    cs = 1.0f + 0.05f * f;
    su = u * cs * depth;
    cw = base_w * cs;
    ch = base_h * cs;
    left = cx - cw * 0.5f;
    top = row_cy - ch * 0.5f;
    radius = LD_CARD_RADIUS * su;

    base_op = (kind == 2) ? 0.75f : 0.80f;
    card_a = ui_lerpf(base_op, 1.0f, f) * opacity;

    ur = (kind == 2) ? LD_SURF_LOW_R : LD_SURF_CONT_R;
    ug = (kind == 2) ? LD_SURF_LOW_G : LD_SURF_CONT_G;
    ub = (kind == 2) ? LD_SURF_LOW_B : LD_SURF_CONT_B;
    ua = (kind == 2) ? 0.65f : 0.70f;
    fill_r = ui_lerpf(ur, LD_SURF_HIGH_R, f);
    fill_g = ui_lerpf(ug, LD_SURF_HIGH_G, f);
    fill_b = ui_lerpf(ub, LD_SURF_HIGH_B, f);
    fill_a = ui_lerpf(ua, 0.85f, f) * card_a;

    border_r = ui_lerpf(LD_OUTLINE_VAR_R, LD_FOCUS_R, f);
    border_g = ui_lerpf(LD_OUTLINE_VAR_G, LD_FOCUS_G, f);
    border_b = ui_lerpf(LD_OUTLINE_VAR_B, LD_FOCUS_B, f);
    border_a = ui_lerpf(0.80f * card_a, 1.0f, f);
    border_thick = (1.0f + f) * su;

    if (f > 0.01f && opacity > 0.01f) {
        users_glow_ensure();
        users_draw_glow(cx, row_cy, (cw > ch ? cw : ch) * 0.82f,
                        LD_GLOW_CYAN_R, LD_GLOW_CYAN_G, LD_GLOW_CYAN_B,
                        0.26f * f * opacity);
        for (int k = 1; k <= 6; k++) {
            float grow = 4.0f * su * f * (float)k;
            render_draw_rect_rounded(left - grow, top - grow,
                                     cw + 2.0f * grow,
                                     ch + 2.0f * grow,
                                     radius + grow,
                                     LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                                     LD_GLOW_CYAN_B, 0.022f * f * opacity);
        }
    }
    render_draw_rect_rounded(left, top, cw, ch, radius,
                             fill_r, fill_g, fill_b, fill_a);
    render_draw_rect_rounded_lines(left, top, cw, ch, radius,
                                   border_thick, border_r, border_g,
                                   border_b, border_a);

    pad = LD_ROW_PAD_X * su;
    inner_w = cw - 2.0f * pad;
    content_h = ch - 2.0f * pad;
    title_design = 18.0f + 10.0f * f;
    sub_design = 15.0f - 2.0f * f;
    title_scale = ld_font_scale(title_design, su);
    sub_scale = ld_font_scale(sub_design, su);
    title_px = (float)render_font_size(title_scale);
    sub_px = (float)render_font_size(sub_scale);
    gap_xs = 4.0f * su;
    block_h = title_px + gap_xs + sub_px;
    {
        float block_top = top + ch - pad - block_h;
        float text_x = left + pad;
        float text_w = inner_w;
        float tw;

        av_design = LD_AVATAR_UNSEL
                  + (LD_AVATAR_SEL - LD_AVATAR_UNSEL) * f;
        av_d = av_design * su;
        av_r = av_d * 0.5f;
        av_cx = cx;
        av_cy = top + pad + (content_h - block_h) * 0.5f;

        /* Avatar bloom and circle. */
        if (f > 0.01f && opacity > 0.01f) {
            users_glow_ensure();
            users_draw_glow(av_cx, av_cy, av_r + 22.0f * su,
                            LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                            LD_GLOW_CYAN_B, 0.55f * f * opacity);
            users_draw_glow(av_cx, av_cy, av_r + 38.0f * su,
                            LD_GLOW_CYAN_R, LD_GLOW_CYAN_G,
                            LD_GLOW_CYAN_B, 0.30f * f * opacity);
        }
        {
            float base_ar, base_ag, base_ab, base_aa;
            if (kind == 2) {
                base_ar = LD_SURF_CONT_R;
                base_ag = LD_SURF_CONT_G;
                base_ab = LD_SURF_CONT_B;
                base_aa = 0.80f;
            } else {
                base_ar = LD_SURF_HIGH_R;
                base_ag = LD_SURF_HIGH_G;
                base_ab = LD_SURF_HIGH_B;
                base_aa = 0.90f;
            }
            float tr = ui_lerpf(LD_SURF_HIGH_R, LD_GLOW_CYAN_R, 0.20f);
            float tg = ui_lerpf(LD_SURF_HIGH_G, LD_GLOW_CYAN_G, 0.20f);
            float tb = ui_lerpf(LD_SURF_HIGH_B, LD_GLOW_CYAN_B, 0.20f);
            aur = ui_lerpf(base_ar, tr, f);
            aug = ui_lerpf(base_ag, tg, f);
            aub = ui_lerpf(base_ab, tb, f);
            aua = ui_lerpf(base_aa * card_a, 1.0f, f);
            users_fill_circle(av_cx, av_cy, av_r, aur, aug, aub, aua);
        }
        if (kind == 2) {
            base_br = LD_OUTLINE_R;
            base_bg = LD_OUTLINE_G;
            base_bb = LD_OUTLINE_B;
            base_ba = 1.0f;
        } else {
            base_br = LD_OUTLINE_VAR_R;
            base_bg = LD_OUTLINE_VAR_G;
            base_bb = LD_OUTLINE_VAR_B;
            base_ba = 0.80f;
        }
        br = ui_lerpf(base_br, LD_FOCUS_R, f);
        bg_c = ui_lerpf(base_bg, LD_FOCUS_G, f);
        bb = ui_lerpf(base_bb, LD_FOCUS_B, f);
        ba = ui_lerpf(base_ba * card_a, 1.0f, f);
        bthick = (kind == 2 ? ui_lerpf(1.0f, 2.0f, f) : 2.0f) * su;
        if (bthick < 1.0f)
            bthick = 1.0f;
        if (kind == 2 && f < 0.5f)
            users_draw_dashed_ring(av_cx, av_cy, av_r - bthick * 0.5f,
                                   bthick, br, bg_c, bb, ba);
        else
            users_ring(av_cx, av_cy, av_r - bthick * 0.5f, bthick,
                       br, bg_c, bb, ba);

        /* Avatar glyph. */
        icr = ui_lerpf(LD_ON_SURF_R, LD_FOCUS_R, f);
        icg = ui_lerpf(LD_ON_SURF_G, LD_FOCUS_G, f);
        icb = ui_lerpf(LD_ON_SURF_B, LD_FOCUS_B, f);
        ica = card_a;
        if (kind == 2) {
            float size = (24.0f + 12.0f * f) * su;
            users_draw_plus(av_cx, av_cy, size, 2.2f * su,
                            icr, icg, icb, ica);
        } else if (kind == 1) {
            float size = (28.0f + 12.0f * f) * su;
            users_draw_person(av_cx, av_cy, size, icr, icg, icb, ica);
        } else if (is_focus) {
            float size = 52.0f * su;
            shell_icons_draw_icon(s, SHELL_ICON_GAMES,
                                  av_cx - size * 0.5f,
                                  av_cy - size * 0.5f,
                                  size,
                                  LD_FOCUS_R, LD_FOCUS_G, LD_FOCUS_B,
                                  1.0f);
        } else {
            char initials[4];
            float iscale = ld_font_scale(30.0f, su);
            float ipx = (float)render_font_size(iscale);
            float iw;
            users_card_initials(label, initials, sizeof(initials));
            iw = render_text_width_face(RENDER_FONT_DISPLAY, initials,
                                        iscale);
            render_draw_text_face(RENDER_FONT_DISPLAY, initials,
                                  av_cx - iw * 0.5f,
                                  av_cy - ipx * 0.52f,
                                  iscale, icr, icg, icb, ica);
        }

        /* Card labels. */
        if (kind == 2) {
            title = "Add User";
            snprintf(subtitle, sizeof(subtitle), "New Profile");
        } else if (kind == 1) {
            title = "Guest";
            snprintf(subtitle, sizeof(subtitle), "Quick Play");
        } else {
            title = label;
            if (is_focus)
                users_last_active_text(g.users[idx - 1].last_active_at,
                                       subtitle, sizeof(subtitle));
            else
                snprintf(subtitle, sizeof(subtitle), "Local Account");
        }

        {
            int tface = is_focus ? RENDER_FONT_DISPLAY
                                 : RENDER_FONT_DISPLAY_SEMIBOLD;
            float sr = ui_lerpf(LD_ON_SURF_VAR_R, LD_PRIMARY_R, f);
            float sg = ui_lerpf(LD_ON_SURF_VAR_G, LD_PRIMARY_G, f);
            float sb = ui_lerpf(LD_ON_SURF_VAR_B, LD_PRIMARY_B, f);

            tw = render_text_width_face(tface, title, title_scale);
            if (tw > text_w) {
                render_draw_text_face_clipped(tface, title, text_x,
                                              block_top, title_scale,
                                              text_w, LD_ON_SURF_R,
                                              LD_ON_SURF_G, LD_ON_SURF_B,
                                              card_a);
            } else {
                render_draw_text_face(tface, title,
                                      cx - tw * 0.5f, block_top,
                                      title_scale, LD_ON_SURF_R,
                                      LD_ON_SURF_G, LD_ON_SURF_B, card_a);
            }
            tw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, subtitle,
                                        sub_scale);
            if (tw > text_w) {
                render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM,
                                              subtitle, text_x,
                                              block_top + title_px + gap_xs,
                                              sub_scale, text_w,
                                              sr, sg, sb, card_a);
            } else {
                render_draw_text_face(RENDER_FONT_BODY_MEDIUM, subtitle,
                                      cx - tw * 0.5f,
                                      block_top + title_px + gap_xs,
                                      sub_scale, sr, sg, sb, card_a);
            }
        }
    }
}

static void
users_draw_modal_box(struct playos_shell *s, float bw_frac, float bh_frac,
                     float *bx, float *by, float *bw, float *bh)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;

    ui_glass_modal_backdrop(w, h);

    *bw = w * bw_frac;
    *bh = h * bh_frac;
    *bx = (w - *bw) * 0.5f;
    *by = (h - *bh) * 0.5f;

    ui_glass_panel(*bx, *by, *bw, *bh, h * UI_CARD_RADIUS_FRAC
                                      * 1.8f, true, 1.0f);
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

static float
users_footer_label_width(float u, const char *label)
{
    return render_text_width_face(RENDER_FONT_BODY_MEDIUM, label,
                                  ld_font_scale(17.0f, u));
}

static float
users_footer_badge_width(float u, const char *badge, int pill)
{
    float tw = render_text_width_face(RENDER_FONT_MONO, badge,
                                      ld_font_scale(15.0f, u));
    if (pill)
        return tw + 16.0f * u;
    return LD_HINT_CIRCLE * u;
}

static float
users_footer_item_width(float u, const char *badge, const char *label,
                        int pill)
{
    return users_footer_badge_width(u, badge, pill) + 10.0f * u
         + users_footer_label_width(u, label);
}

static void
users_draw_footer_item(float x, float cy, float u,
                       const char *badge, const char *label,
                       int primary, int pill,
                       float label_r, float label_g, float label_b)
{
    float h = LD_HINT_CIRCLE * u;
    float r = h * 0.5f;
    float border = 1.0f * u;
    float lscale = ld_font_scale(15.0f, u);
    float lpx = (float)render_font_size(lscale);
    float lab_scale = ld_font_scale(17.0f, u);
    float lab_px = (float)render_font_size(lab_scale);
    float bw = users_footer_badge_width(u, badge, pill);
    float tw = render_text_width_face(RENDER_FONT_MONO, badge, lscale);
    float bcx = x + bw * 0.5f;

    if (pill) {
        render_draw_rect_rounded_lines(x, cy - h * 0.5f, bw, h,
                                       h * 0.5f, border,
                                       LD_OUTLINE_R, LD_OUTLINE_G,
                                       LD_OUTLINE_B, 1.0f);
    } else {
        if (primary)
            users_fill_circle(x + r, cy, r - border,
                              LD_PRIMARY_R, LD_PRIMARY_G, LD_PRIMARY_B,
                              0.20f);
        users_ring(x + r, cy, r - border * 0.5f, border,
                   primary ? LD_FOCUS_R : LD_OUTLINE_R,
                   primary ? LD_FOCUS_G : LD_OUTLINE_G,
                   primary ? LD_FOCUS_B : LD_OUTLINE_B, 1.0f);
    }
    render_draw_text_face(RENDER_FONT_MONO, badge,
                          bcx - tw * 0.5f, cy - lpx * 0.50f, lscale,
                          primary ? LD_FOCUS_R : LD_ON_SURF_R,
                          primary ? LD_FOCUS_G : LD_ON_SURF_G,
                          primary ? LD_FOCUS_B : LD_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          x + bw + 10.0f * u,
                          cy - lab_px * 0.50f, lab_scale,
                          label_r, label_g, label_b, 1.0f);
}

static void
users_draw_footer(struct playos_shell *s, float u)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float safe_x = LD_SAFE_X * u;
    float cy = h - LD_SAFE_Y * u - LD_HINT_CIRCLE * 0.5f * u;
    float gap = 32.0f * u;
    const char *a_label = g.cursor == 0 ? "Create" : "Sign In";
    float total = users_footer_item_width(u, "A", a_label, 0) + gap
                + users_footer_item_width(u, "Y", "Options", 0) + gap
                + users_footer_item_width(u, "L1/R1", "Switch User", 1);
    float x = (w - total) * 0.5f;

    if (x < safe_x)
        x = safe_x;
    users_draw_footer_item(safe_x, cy, u, "X", "Power", 0, 0,
                           LD_ON_SURF_R, LD_ON_SURF_G, LD_ON_SURF_B);
    users_draw_footer_item(x, cy, u, "A", a_label, 1, 0,
                           LD_ON_SURF_R, LD_ON_SURF_G, LD_ON_SURF_B);
    x += users_footer_item_width(u, "A", a_label, 0) + gap;
    users_draw_footer_item(x, cy, u, "Y", "Options", 0, 0,
                           LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                           LD_ON_SURF_VAR_B);
    x += users_footer_item_width(u, "Y", "Options", 0) + gap;
    users_draw_footer_item(x, cy, u, "L1/R1", "Switch User", 0, 1,
                           LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                           LD_ON_SURF_VAR_B);
    {
        const char *right = "AUTOMATIC LOGIN OFF";
        float rs = ld_font_scale(13.0f, u);
        float rpx = (float)render_font_size(rs);
        float rw = render_text_width_face(RENDER_FONT_MONO, right, rs);
        float rx = w - safe_x - rw;
        if (rx > safe_x)
            render_draw_text_face(RENDER_FONT_MONO, right, rx,
                                  cy - rpx * 0.50f, rs,
                                  LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                                  LD_ON_SURF_VAR_B, 0.90f);
    }
}

void
screen_users_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    int total = g.count + 2;
    float u, safe_y, header_h, footer_h, header_bottom, footer_top;
    float main_cy, gap_xs, gap_stage, h1_scale, p_scale, h1_px, p_px;
    float welcome_h, row_h, stage_h, stage_top, row_cy;
    float pitch, fade_zone;

    if (w <= 0 || h <= 0)
        return;

    u = h / 720.0f;
    render_begin_frame(LD_BG_DEEP_R, LD_BG_DEEP_G, LD_BG_DEEP_B, 1.0f);
    users_draw_background(s, u);

    safe_y = LD_SAFE_Y * u;
    header_h = 38.0f * u;
    footer_h = LD_HINT_CIRCLE * u;
    header_bottom = safe_y + header_h;
    footer_top = h - safe_y - footer_h;
    main_cy = (header_bottom + footer_top) * 0.5f;

    h1_scale = ld_font_scale(34.0f, u);
    p_scale = ld_font_scale(18.0f, u);
    h1_px = (float)render_font_size(h1_scale);
    p_px = (float)render_font_size(p_scale);
    gap_xs = 4.0f * u;
    welcome_h = h1_px + gap_xs + p_px;
    gap_stage = 32.0f * u;
    row_h = LD_CARD_SEL_H * u;
    stage_h = welcome_h + gap_stage + row_h;
    stage_top = main_cy - stage_h * 0.5f;
    row_cy = stage_top + welcome_h + gap_stage + row_h * 0.5f;

    {
        const char *h1 = "Welcome Back to PlayOS";
        const char *sub = "Who's using this handheld?";
        float tw = render_text_width_face(RENDER_FONT_DISPLAY, h1,
                                          h1_scale);
        render_draw_text_face(RENDER_FONT_DISPLAY, h1,
                              (w - tw) * 0.5f, stage_top, h1_scale,
                              LD_ON_SURF_R, LD_ON_SURF_G, LD_ON_SURF_B, 1.0f);
        tw = render_text_width_face(RENDER_FONT_BODY, sub, p_scale);
        render_draw_text_face(RENDER_FONT_BODY, sub,
                              (w - tw) * 0.5f,
                              stage_top + h1_px + gap_xs, p_scale,
                              LD_ON_SURF_VAR_R, LD_ON_SURF_VAR_G,
                              LD_ON_SURF_VAR_B, 1.0f);
    }

    pitch = LD_CARD_PITCH * u;
    fade_zone = 0.22f * w;
    {
        int ids[16];
        int n = 0;
        int base = (int)floorf(g.pos);

        for (int k = -4; k <= 4; k++) {
            int idx = base + k;
            if (idx < 0 || idx >= total)
                continue;
            ids[n++] = idx;
        }
        /* Draw farthest cards first so the centred card stays on top. */
        for (int i = 0; i < n; i++) {
            for (int j = i + 1; j < n; j++) {
                float da = fabsf((float)ids[i] - g.pos);
                float db = fabsf((float)ids[j] - g.pos);
                if (db > da) {
                    int ti = ids[i];
                    ids[i] = ids[j];
                    ids[j] = ti;
                }
            }
        }
        for (int i = 0; i < n; i++) {
            int idx = ids[i];
            float d = (float)idx - g.pos;
            float ad = fabsf(d);
            float focus = users_clampf(1.0f - ad, 0.0f, 1.0f);
            float depth = ad > 1.0f
                        ? users_clampf(1.0f - 0.14f * (ad - 1.0f),
                                       0.55f, 1.0f)
                        : 1.0f;
            float cx_card = w * 0.5f + d * pitch;
            float fade_l = users_smoothstep01(cx_card / fade_zone);
            float fade_r = users_smoothstep01((w - cx_card) / fade_zone);
            float opacity = fade_l * fade_r;

            if (opacity <= 0.01f)
                continue;
            users_draw_card(s, idx, cx_card, row_cy, u, focus,
                            depth, opacity);
        }
    }

    if (!g.osk_open) {
        if (g.message[0] && s->elapsed_time < g.message_until) {
            float mscale = ui_font_scale(h, UI_FONT_BODY_FRAC);
            float mw = render_text_width(g.message, mscale);
            float mpx = (float)render_font_size(mscale);
            float ph = mpx * 1.9f;
            float pw = mw + ph * 1.2f;
            float py = h * 0.80f;
            render_draw_rect_rounded((w - pw) * 0.5f, py, pw, ph,
                                     ph * 0.5f, 0.0f, 0.0f, 0.0f, 0.62f);
            render_draw_text_clipped(g.message, (w - mw) * 0.5f,
                                     py + (ph - mpx) * 0.42f, mscale,
                                     pw * 0.92f,
                                     0.95f, 0.97f, 1.0f, 1.0f);
        }
        shell_hud_draw_login(s);
        users_draw_footer(s, u);
    }

    if (g.osk_open) {
        render_draw_rect(0.0f, 0.0f, w, h, 0.0f, 0.0f, 0.0f, 0.42f);
        if (g.osk_text[0]) {
            float scale = ui_font_scale(h, UI_FONT_BODY_FRAC);
            float tw = render_text_width(g.osk_text, scale);
            render_draw_text_bold(g.osk_text, (w - tw) * 0.5f, h * 0.80f,
                                  scale, 1.0f, 1.0f, 1.0f, 0.95f);
        }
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

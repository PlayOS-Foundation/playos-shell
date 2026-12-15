/**
 * settings.c — versioned, atomically written shell settings (Sprint 37)
 *
 * Split in Sprint 21:
 *   system store — /data/config/settings.json (hdmi_mode, time_zone)
 *   profile store — /data/profiles/<id>/settings/settings.json
 *                   (theme, accent, status_bar, screenshot, reduce_motion,
 *                    ui_sounds, favorites)
 *
 * The pre-split combined file is migrated once into the default profile store
 * and slimmed to system keys. Legacy one-value files are read once (S37) and
 * never written again.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "settings.h"
#include "media_bar_theme.h"

#include "timezone.h"
#include "playos/playos_logging.h"
#include "playos/playos_display.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SETTINGS_MAX_BYTES 16384
#define SETTINGS_VERSION   1

static char g_dir[256] = "/data/config";
static char g_sys_path[320];
static char g_profiles_root[256] = "/data/profiles";
static char g_profile_id[33] = "default";
static char g_profile_dir[360];
static char g_profile_path[400];
static bool g_dirty;
static double g_next_flush;

static const char *const k_themes[] = {
    "blue", "dark", "high-contrast", "oled", "midnight"
};
static const char *const k_accents[] = {
    "auto", "blue", "teal", "amber", "violet"
};

static int
profile_id_valid(const char *id)
{
    size_t len;

    if (!id || !id[0])
        return 0;
    len = strlen(id);
    if (len > 32)
        return 0;
    if (!((id[0] >= 'a' && id[0] <= 'z') ||
          (id[0] >= '0' && id[0] <= '9')))
        return 0;
    for (size_t i = 1; i < len; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static void
make_paths(void)
{
    snprintf(g_sys_path, sizeof(g_sys_path), "%s/settings.json", g_dir);
    if (!profile_id_valid(g_profile_id))
        snprintf(g_profile_id, sizeof(g_profile_id), "default");
    snprintf(g_profile_dir, sizeof(g_profile_dir), "%s/%s/settings",
             g_profiles_root, g_profile_id);
    snprintf(g_profile_path, sizeof(g_profile_path), "%s/settings.json",
             g_profile_dir);
}

const char *
settings_path(void)
{
    return g_sys_path;
}

const char *
settings_profile_path(void)
{
    return g_profile_path;
}

const char *
settings_profile_id(void)
{
    return g_profile_id;
}

bool
settings_is_dirty(void)
{
    return g_dirty;
}

static int
id_valid(const char *id)
{
    if (!id || !id[0] || strlen(id) >= SETTINGS_FAVORITE_LEN)
        return 0;
    for (const char *p = id; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '.' || *p == '_' ||
              *p == '-'))
            return 0;
    }
    return 1;
}

static int
in_list(const char *value, const char *const *list, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (strcmp(value, list[i]) == 0)
            return 1;
    return 0;
}

static void
set_defaults(struct shell_settings *st)
{
    memset(st, 0, sizeof(*st));
    snprintf(st->theme, sizeof(st->theme), "blue");
    snprintf(st->accent, sizeof(st->accent), "auto");
    snprintf(st->status_bar, sizeof(st->status_bar), "full");
    snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "mirror");
    st->screenshot = true;
    st->reduce_motion = false;
    st->ui_sounds = true;
    snprintf(st->time_zone, sizeof(st->time_zone), "UTC");
    st->brightness = -1;
    st->volume = -1;
}

/* ── Minimal JSON reader (flat object + favorites array) ───────────────── */

static const char *
find_value(const char *json, const char *key)
{
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\"", key);

    const char *p = strstr(json, pat);
    if (!p)
        return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != ':')
        return NULL;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static int
json_string(const char *json, const char *key, char *out, size_t out_sz)
{
    const char *p = find_value(json, key);
    size_t i = 0;

    if (!p || *p != '"')
        return -1;
    p++;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1])
            p++;
        if (i + 1 < out_sz)
            out[i++] = *p;
        p++;
    }
    if (*p != '"')
        return -1;
    out[i] = '\0';
    return 0;
}

static int
json_bool(const char *json, const char *key, bool *out)
{
    const char *p = find_value(json, key);
    if (!p)
        return -1;
    if (strncmp(p, "true", 4) == 0) {
        *out = true;
        return 0;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = false;
        return 0;
    }
    return -1;
}

static int
json_int(const char *json, const char *key, int *out)
{
    const char *p = find_value(json, key);
    char *end = NULL;
    long v;

    if (!p || !out)
        return -1;
    errno = 0;
    v = strtol(p, &end, 10);
    if (errno != 0 || end == p)
        return -1;
    *out = (int)v;
    return 0;
}

static int
json_version_ok(const char *json)
{
    const char *vp = find_value(json, "v");
    return vp && atoi(vp) == SETTINGS_VERSION;
}

static int
json_favorites(const char *json, struct shell_settings *st)
{
    const char *p = find_value(json, "favorites");
    st->favorite_count = 0;

    if (!p || *p != '[')
        return 0;   /* optional */
    p++;

    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t' ||
               *p == '\r' || *p == '\n')
            p++;
        if (*p == ']')
            return 0;
        if (*p != '"')
            return -1;
        p++;

        char id[SETTINGS_FAVORITE_LEN];
        size_t i = 0;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1])
                p++;
            if (i + 1 < sizeof(id))
                id[i++] = *p;
            p++;
        }
        if (*p != '"')
            return -1;
        id[i] = '\0';
        p++;

        if (id_valid(id) && st->favorite_count < SETTINGS_MAX_FAVORITES) {
            int dup = 0;
            for (int k = 0; k < st->favorite_count; k++)
                if (strcmp(st->favorites[k], id) == 0)
                    dup = 1;
            if (!dup)
                snprintf(st->favorites[st->favorite_count++],
                         SETTINGS_FAVORITE_LEN, "%s", id);
        }
    }
    return -1;
}

static int
parse_system_fields(const char *json, struct shell_settings *st)
{
    char tmp[32];

    if (json_string(json, "hdmi_mode", tmp, sizeof(tmp)) == 0 &&
        (strcmp(tmp, "mirror") == 0 || strcmp(tmp, "external") == 0))
        snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "%.*s", (int)sizeof(st->hdmi_mode) - 1, tmp);

    /* Sprint 49: an unknown id is ignored so the default (UTC) applies, and
     * the UI then shows UTC — never a silent half-shift. */
    {
        char zone[40];
        if (json_string(json, "time_zone", zone, sizeof(zone)) == 0 &&
            tz_valid(zone))
            snprintf(st->time_zone, sizeof(st->time_zone), "%s", zone);
    }
    {
        int n;
        if (json_int(json, "brightness", &n) == 0 && n >= 0 && n <= 100)
            st->brightness = n;
        if (json_int(json, "volume", &n) == 0 && n >= 0 && n <= 100)
            st->volume = n;
    }
    return 0;
}

static int
parse_profile_fields(const char *json, struct shell_settings *st)
{
    char tmp[32];

    if (json_string(json, "theme", tmp, sizeof(tmp)) == 0 &&
        in_list(tmp, k_themes, sizeof(k_themes) / sizeof(k_themes[0])))
        snprintf(st->theme, sizeof(st->theme), "%.*s", (int)sizeof(st->theme) - 1, tmp);

    if (json_string(json, "accent", tmp, sizeof(tmp)) == 0 &&
        in_list(tmp, k_accents, sizeof(k_accents) / sizeof(k_accents[0])))
        snprintf(st->accent, sizeof(st->accent), "%.*s", (int)sizeof(st->accent) - 1, tmp);

    if (json_string(json, "status_bar", tmp, sizeof(tmp)) == 0 &&
        (strcmp(tmp, "full") == 0 || strcmp(tmp, "compact") == 0 ||
         strcmp(tmp, "off") == 0))
        snprintf(st->status_bar, sizeof(st->status_bar), "%.*s", (int)sizeof(st->status_bar) - 1, tmp);

    (void)json_bool(json, "screenshot", &st->screenshot);
    (void)json_bool(json, "reduce_motion", &st->reduce_motion);
    (void)json_bool(json, "ui_sounds", &st->ui_sounds);

    return json_favorites(json, st);
}

/* ── Legacy migration ─────────────────────────────────────────────────── */

static int
read_line_file(const char *name, char *out, size_t out_sz)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", g_dir, name);

    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    if (!fgets(out, (int)out_sz, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    out[strcspn(out, "\r\n")] = '\0';
    return 0;
}

static int
read_bool_file(const char *name, bool *out)
{
    char buf[8];
    if (read_line_file(name, buf, sizeof(buf)) != 0)
        return -1;
    if (buf[0] == '1') { *out = true;  return 0; }
    if (buf[0] == '0') { *out = false; return 0; }
    return -1;
}

static int
migrate_legacy(struct shell_settings *st)
{
    char buf[64];
    int found = 0;

    if (read_line_file("theme", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_themes, sizeof(k_themes) / sizeof(k_themes[0]))) {
        snprintf(st->theme, sizeof(st->theme), "%.*s", (int)sizeof(st->theme) - 1, buf);
        found = 1;
    }

    if (read_line_file("accent", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_accents, sizeof(k_accents) / sizeof(k_accents[0]))) {
        snprintf(st->accent, sizeof(st->accent), "%.*s", (int)sizeof(st->accent) - 1, buf);
        found = 1;
    }

    if (read_line_file("status-bar", buf, sizeof(buf)) == 0) {
        if (strcmp(buf, "compact") == 0) {
            snprintf(st->status_bar, sizeof(st->status_bar), "compact");
            found = 1;
        } else if (strcmp(buf, "off") == 0 || strcmp(buf, "0") == 0) {
            snprintf(st->status_bar, sizeof(st->status_bar), "off");
            found = 1;
        } else if (strcmp(buf, "full") == 0 || strcmp(buf, "1") == 0) {
            snprintf(st->status_bar, sizeof(st->status_bar), "full");
            found = 1;
        }
    }

    if (read_bool_file("screenshot", &st->screenshot) == 0)
        found = 1;
    if (read_bool_file("reduce-motion", &st->reduce_motion) == 0)
        found = 1;
    if (read_bool_file("ui-sounds", &st->ui_sounds) == 0)
        found = 1;

    char path[320];
    snprintf(path, sizeof(path), "%s/favorites", g_dir);
    FILE *f = fopen(path, "r");
    if (f) {
        char line[SETTINGS_FAVORITE_LEN + 8];
        while (fgets(line, sizeof(line), f) &&
               st->favorite_count < SETTINGS_MAX_FAVORITES) {
            line[strcspn(line, "\r\n")] = '\0';
            if (!id_valid(line))
                continue;
            found = 1;
            int dup = 0;
            for (int k = 0; k < st->favorite_count; k++)
                if (strcmp(st->favorites[k], line) == 0)
                    dup = 1;
            if (!dup)
                snprintf(st->favorites[st->favorite_count++],
                         SETTINGS_FAVORITE_LEN, "%s", line);
        }
        fclose(f);
    }
    return found;
}

/* ── Serialization and atomic save ────────────────────────────────────── */

static int
build_system_json(char *buf, size_t n, const struct shell_settings *st)
{
    int off = snprintf(buf, n,
        "{\"v\":%d,\"hdmi_mode\":\"%s\",\"time_zone\":\"%s\"",
        SETTINGS_VERSION, st->hdmi_mode, st->time_zone);
    if (off < 0 || (size_t)off >= n)
        return -1;
    if (st->brightness >= 0 && st->brightness <= 100) {
        off += snprintf(buf + off, n - (size_t)off,
                        ",\"brightness\":%d", st->brightness);
        if ((size_t)off >= n)
            return -1;
    }
    if (st->volume >= 0 && st->volume <= 100) {
        off += snprintf(buf + off, n - (size_t)off,
                        ",\"volume\":%d", st->volume);
        if ((size_t)off >= n)
            return -1;
    }
    off += snprintf(buf + off, n - (size_t)off, "}\n");
    return (off > 0 && (size_t)off < n) ? 0 : -1;
}

static int
build_profile_json(char *buf, size_t n, const struct shell_settings *st)
{
    int off = snprintf(buf, n,
        "{\"v\":%d,\"theme\":\"%s\",\"accent\":\"%s\","
        "\"status_bar\":\"%s\",\"screenshot\":%s,"
        "\"reduce_motion\":%s,\"ui_sounds\":%s,\"favorites\":[",
        SETTINGS_VERSION, st->theme, st->accent, st->status_bar,
        st->screenshot ? "true" : "false",
        st->reduce_motion ? "true" : "false",
        st->ui_sounds ? "true" : "false");
    if (off < 0 || (size_t)off >= n)
        return -1;

    for (int i = 0; i < st->favorite_count; i++) {
        off += snprintf(buf + off, n - (size_t)off, "%s\"%s\"",
                        i ? "," : "", st->favorites[i]);
        if ((size_t)off >= n)
            return -1;
    }
    off += snprintf(buf + off, n - (size_t)off, "]}\n");
    return (size_t)off < n ? 0 : -1;
}

static int
copy_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "r");
    if (!in)
        return -1;
    FILE *out = fopen(dst, "w");
    if (!out) {
        fclose(in);
        return -1;
    }

    char buf[1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            return -1;
        }
    fclose(in);
    return fclose(out) == 0 ? 0 : -1;
}

static void
fsync_parent(const char *path)
{
    char dir[400];
    const char *slash = strrchr(path, '/');
    int fd;
    if (!slash)
        snprintf(dir, sizeof(dir), ".");
    else if (slash == path)
        snprintf(dir, sizeof(dir), "/");
    else {
        size_t n = (size_t)(slash - path);
        if (n >= sizeof(dir))
            return;
        memcpy(dir, path, n);
        dir[n] = '\0';
    }
    fd = open(dir, O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        (void)fsync(fd);
        close(fd);
    }
}

static int
ensure_parent_dir(const char *path)
{
    char dir[400];
    const char *slash = strrchr(path, '/');
    size_t len;
    char buf[400];

    if (!slash)
        return 0;
    len = (size_t)(slash - path);
    if (len >= sizeof(dir))
        return -1;
    memcpy(dir, path, len);
    dir[len] = '\0';
    if (len >= sizeof(buf))
        return -1;
    memcpy(buf, dir, len + 1);
    for (char *p = buf + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(buf, 0755) != 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }
    if (mkdir(buf, 0755) != 0 && errno != EEXIST)
        return -1;
    return 0;
}

static int
save_json(const char *path, const char *json,
          int (*verify)(const char *, struct shell_settings *),
          const struct shell_settings *st)
{
    char tmp[440], bak[440];
    struct shell_settings check;
    int fd;
    size_t len = strlen(json);

    if (ensure_parent_dir(path) != 0)
        return -1;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);

    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    if (write(fd, json, len) != (ssize_t)len || fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    close(fd);

    set_defaults(&check);
    if (!json_version_ok(json) || verify(json, &check) != 0) {
        unlink(tmp);
        return -1;
    }

    if (access(path, F_OK) == 0) {
        (void)unlink(bak);
        if (copy_file(path, bak) != 0)
            PLAYOS_LOG_W("settings", "backup copy failed");
    }

    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    fsync_parent(path);
    (void)st;
    return 0;
}

static int
save_system_store(const struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    if (build_system_json(json, sizeof(json), st) != 0)
        return -1;
    return save_json(g_sys_path, json, parse_system_fields, st);
}

static int
save_profile_store(const struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    if (build_profile_json(json, sizeof(json), st) != 0)
        return -1;
    return save_json(g_profile_path, json, parse_profile_fields, st);
}

/* Load one JSON store. Returns 0 ok, 1 missing, -1 corrupt/unreadable. */
static int
load_json(const char *path, char *json, size_t json_sz,
          int (*parse)(const char *, struct shell_settings *),
          struct shell_settings *st)
{
    FILE *f;
    size_t n;

    if (access(path, F_OK) != 0)
        return 1;
    f = fopen(path, "r");
    if (!f)
        return -1;
    n = fread(json, 1, json_sz - 1, f);
    fclose(f);
    json[n] = '\0';
    if (!json_version_ok(json))
        goto corrupt;
    if (parse(json, st) != 0)
        goto corrupt;
    return 0;

corrupt:
    {
        char bad[440], bak[440];
        snprintf(bad, sizeof(bad), "%s.bad", path);
        snprintf(bak, sizeof(bak), "%s.bak", path);
        (void)rename(path, bad);
        PLAYOS_LOG_W("settings", "%s corrupt; trying backup", path);
        f = fopen(bak, "r");
        if (!f)
            return -1;
        n = fread(json, 1, json_sz - 1, f);
        fclose(f);
        json[n] = '\0';
        if (!json_version_ok(json) || parse(json, st) != 0)
            return -1;
        return 0;
    }
}

/* ── Apply / capture ──────────────────────────────────────────────────── */

static int
status_mode_from(const char *value)
{
    if (strcmp(value, "off") == 0)
        return SHELL_STATUS_BAR_OFF;
    if (strcmp(value, "compact") == 0)
        return SHELL_STATUS_BAR_COMPACT;
    return SHELL_STATUS_BAR_FULL;
}

static void
status_mode_to(int mode, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "%s",
             mode == SHELL_STATUS_BAR_OFF ? "off"
           : mode == SHELL_STATUS_BAR_COMPACT ? "compact" : "full");
}

static void
apply_to_shell(struct playos_shell *s, const struct shell_settings *st)
{
    media_bar_theme_apply(st->theme);
    media_bar_accent_apply(st->accent);
    s->status_bar_mode = status_mode_from(st->status_bar);
    snprintf(s->hdmi_mode, sizeof(s->hdmi_mode), "%s", st->hdmi_mode);
    (void)settings_write_hdmi_mode(s->hdmi_mode);
    s->screenshot_enabled = st->screenshot;
    s->reduce_motion = st->reduce_motion;

    /* Sprint 49: one TZ for the whole process, applied here (load and change)
     * and never from a draw path — localtime_r is used everywhere after this. */
    setenv("TZ", st->time_zone[0] ? st->time_zone : "UTC", 1);
    tzset();
    PLAYOS_LOG_I("settings", "time zone: %s", st->time_zone);
    s->ui_sounds = st->ui_sounds;

    if (st->brightness >= 0) {
        if (playos_display_set_brightness(st->brightness) == 0) {
            s->display_brightness = st->brightness;
            s->display_brightness_valid = true;
            PLAYOS_LOG_I("settings", "brightness: %d%%", st->brightness);
        } else {
            int p = -1;
            if (playos_display_get_brightness(&p) == 0) {
                s->display_brightness = p;
                s->display_brightness_valid = true;
            } else {
                s->display_brightness = -1;
                s->display_brightness_valid = false;
            }
        }
    }
    s->audio_volume_percent = (st->volume >= 0 && st->volume <= 100)
                                  ? st->volume : 70;

    s->favorite_count = st->favorite_count;
    for (int i = 0; i < st->favorite_count; i++)
        snprintf(s->favorite_ids[i], sizeof(s->favorite_ids[0]),
                 "%s", st->favorites[i]);
}

void
settings_apply(struct playos_shell *s)
{
    struct shell_settings st;
    char json[SETTINGS_MAX_BYTES];
    int sys_rc;
    int prof_rc;

    set_defaults(&st);

    /* System store: combined legacy files still carry these keys too. */
    sys_rc = load_json(g_sys_path, json, sizeof(json), parse_system_fields, &st);
    if (sys_rc < 0) {
        /* corrupt with no usable backup: defaults */
        set_defaults(&st);
        PLAYOS_LOG_W("settings", "system store unusable; defaults applied");
    }

    /* Profile store. A missing default store may be migrated from the old
     * combined file or the S37 one-value files; other profiles and Guest start
     * from defaults without writing until the user changes something. */
    {
        struct shell_settings combined = st;
        char sys_json[SETTINGS_MAX_BYTES];
        int have_sys_json = (sys_rc == 0) &&
            load_json(g_sys_path, sys_json, sizeof(sys_json),
                      parse_system_fields, &combined) == 0;

        prof_rc = load_json(g_profile_path, json, sizeof(json),
                            parse_profile_fields, &st);
        if (prof_rc != 0 && strcmp(g_profile_id, "default") == 0) {
            int migrated = 0;
            if (have_sys_json && strstr(sys_json, "\"theme\"") != NULL &&
                json_version_ok(sys_json)) {
                struct shell_settings old;
                set_defaults(&old);
                (void)parse_profile_fields(sys_json, &old);
                memcpy(st.favorites, old.favorites, sizeof(st.favorites));
                st.favorite_count = old.favorite_count;
                snprintf(st.theme, sizeof(st.theme), "%s", old.theme);
                snprintf(st.accent, sizeof(st.accent), "%s", old.accent);
                snprintf(st.status_bar, sizeof(st.status_bar), "%s",
                         old.status_bar);
                st.screenshot = old.screenshot;
                st.reduce_motion = old.reduce_motion;
                st.ui_sounds = old.ui_sounds;
                migrated = 1;
                /* Slim the system file to system keys only. */
                (void)save_system_store(&st);
            }
            if (!migrated) {
                (void)migrate_legacy(&st);
            }
            if (save_profile_store(&st) != 0)
                PLAYOS_LOG_W("settings", "profile store save failed");
        } else if (prof_rc < 0) {
            PLAYOS_LOG_W("settings", "profile store unusable; defaults applied");
        }
    }

    if (sys_rc == 1)
        (void)save_system_store(&st);

    apply_to_shell(s, &st);
}

void
settings_load(struct playos_shell *s)
{
    settings_apply(s);
}

static void
capture_store(struct playos_shell *s, struct shell_settings *st)
{
    set_defaults(st);
    snprintf(st->theme, sizeof(st->theme), "%s", media_bar_theme_id());
    snprintf(st->accent, sizeof(st->accent), "%s", media_bar_accent_id());
    status_mode_to(s->status_bar_mode, st->status_bar, sizeof(st->status_bar));
    snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "%s", s->hdmi_mode);
    st->screenshot = s->screenshot_enabled;
    st->reduce_motion = s->reduce_motion;
    st->ui_sounds = s->ui_sounds;
    st->brightness = s->display_brightness_valid ? s->display_brightness : -1;
    st->volume = (s->audio_volume_percent >= 0 && s->audio_volume_percent <= 100)
                     ? s->audio_volume_percent : -1;
    /* Sprint 49: the zone is not part of the shell's UI state, so carry it
     * over explicitly — otherwise a theme switch would reset it to UTC. */
    snprintf(st->time_zone, sizeof(st->time_zone), "%s", settings_time_zone());
    st->favorite_count = s->favorite_count;
    for (int i = 0; i < s->favorite_count && i < SETTINGS_MAX_FAVORITES; i++)
        snprintf(st->favorites[i], SETTINGS_FAVORITE_LEN, "%s",
                 s->favorite_ids[i]);
}

int
settings_write_hdmi_mode(const char *mode)
{
    char path[340], tmp[340];

    if (!mode || !mode[0])
        mode = "mirror";
    if (strcmp(mode, "external") != 0)
        mode = "mirror";

    snprintf(path, sizeof(path), "%s/hdmi-mode", g_dir);
    snprintf(tmp, sizeof(tmp), "%s/hdmi-mode.tmp", g_dir);

    FILE *f = fopen(tmp, "w");
    if (!f)
        return -1;
    int ok = fprintf(f, "%s\n", mode) > 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    fsync_parent(path);
    return 0;
}

void
settings_mark_dirty(struct playos_shell *s)
{
    (void)s;
    g_dirty = true;
}

/* ── Sprint 47: clock display offset ──────────────────────────────────── */

static void
load_system_raw(struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];

    set_defaults(st);
    if (load_json(g_sys_path, json, sizeof(json), parse_system_fields, st) < 0)
        set_defaults(st);
}

const char *
settings_time_zone(void)
{
    static char zone[40];
    struct shell_settings st;

    load_system_raw(&st);
    snprintf(zone, sizeof(zone), "%s", st.time_zone);
    return zone;
}

int
settings_set_time_zone(const char *tz)
{
    struct shell_settings st;

    if (!tz_valid(tz))
        return -1;
    load_system_raw(&st);
    snprintf(st.time_zone, sizeof(st.time_zone), "%s", tz);
    return save_system_store(&st);
}

void
settings_flush(struct playos_shell *s)
{
    struct shell_settings st;

    if (!g_dirty || s->elapsed_time < g_next_flush)
        return;

    capture_store(s, &st);
    if (save_system_store(&st) != 0)
        PLAYOS_LOG_W("settings", "system save failed");
    if (save_profile_store(&st) != 0)
        PLAYOS_LOG_W("settings", "profile save failed");
    g_dirty = false;
    g_next_flush = s->elapsed_time + 1.0;
}

void
settings_flush_now(struct playos_shell *s)
{
    struct shell_settings st;

    if (!g_dirty)
        return;
    capture_store(s, &st);
    (void)save_system_store(&st);
    (void)save_profile_store(&st);
    g_dirty = false;
}

void
settings_init(const char *dir)
{
    if (dir && dir[0])
        snprintf(g_dir, sizeof(g_dir), "%s", dir);
    snprintf(g_profiles_root, sizeof(g_profiles_root), "/data/profiles");
    snprintf(g_profile_id, sizeof(g_profile_id), "default");
    make_paths();
    g_dirty = false;
    g_next_flush = 0.0;
}

void
settings_set_profiles_root(const char *root)
{
    if (root && root[0])
        snprintf(g_profiles_root, sizeof(g_profiles_root), "%s", root);
    make_paths();
}

int
settings_set_profile(const char *profile_id)
{
    if (!profile_id_valid(profile_id))
        return -1;
    snprintf(g_profile_id, sizeof(g_profile_id), "%s", profile_id);
    make_paths();
    return 0;
}

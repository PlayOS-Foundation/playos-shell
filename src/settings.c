/**
 * settings.c — versioned, atomically written shell settings (Sprint 37)
 *
 * One compact JSON file under /data/config. Legacy one-value files are read
 * once for migration and never written again.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "settings.h"
#include "media_bar_theme.h"

#include "timezone.h"
#include "playos/playos_logging.h"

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
static char g_path[320];
static bool g_dirty;
static double g_next_flush;

static const char *const k_themes[] = {
    "blue", "dark", "high-contrast", "oled", "midnight"
};
static const char *const k_accents[] = {
    "auto", "blue", "teal", "amber", "violet"
};

static void
make_paths(void)
{
    snprintf(g_path, sizeof(g_path), "%s/settings.json", g_dir);
}

const char *
settings_path(void)
{
    return g_path;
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
parse_store(const char *json, struct shell_settings *st)
{
    char tmp[32];
    const char *vp;

    set_defaults(st);

    vp = find_value(json, "v");
    if (!vp || atoi(vp) != SETTINGS_VERSION)
        return -1;

    if (json_string(json, "theme", tmp, sizeof(tmp)) == 0 &&
        in_list(tmp, k_themes, sizeof(k_themes) / sizeof(k_themes[0])))
        snprintf(st->theme, sizeof(st->theme), "%s", tmp);

    if (json_string(json, "accent", tmp, sizeof(tmp)) == 0 &&
        in_list(tmp, k_accents, sizeof(k_accents) / sizeof(k_accents[0])))
        snprintf(st->accent, sizeof(st->accent), "%s", tmp);

    if (json_string(json, "status_bar", tmp, sizeof(tmp)) == 0 &&
        (strcmp(tmp, "full") == 0 || strcmp(tmp, "compact") == 0 ||
         strcmp(tmp, "off") == 0))
        snprintf(st->status_bar, sizeof(st->status_bar), "%s", tmp);

    if (json_string(json, "hdmi_mode", tmp, sizeof(tmp)) == 0 &&
        (strcmp(tmp, "mirror") == 0 || strcmp(tmp, "external") == 0))
        snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "%s", tmp);

    (void)json_bool(json, "screenshot", &st->screenshot);
    (void)json_bool(json, "reduce_motion", &st->reduce_motion);
    (void)json_bool(json, "ui_sounds", &st->ui_sounds);

    /* Sprint 49: an unknown id is ignored so the default (UTC) applies, and
     * the UI then shows UTC — never a silent half-shift. The old
     * "time_offset_min" key is deliberately not read: a stored offset cannot
     * express DST (ADR-0019 decision 5). */
    {
        char zone[40];
        if (json_string(json, "time_zone", zone, sizeof(zone)) == 0 &&
            tz_valid(zone))
            snprintf(st->time_zone, sizeof(st->time_zone), "%s", zone);
    }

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

static void
migrate_legacy(struct shell_settings *st)
{
    char buf[64];

    set_defaults(st);

    if (read_line_file("theme", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_themes, sizeof(k_themes) / sizeof(k_themes[0])))
        snprintf(st->theme, sizeof(st->theme), "%s", buf);

    if (read_line_file("accent", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_accents, sizeof(k_accents) / sizeof(k_accents[0])))
        snprintf(st->accent, sizeof(st->accent), "%s", buf);

    if (read_line_file("status-bar", buf, sizeof(buf)) == 0) {
        if (strcmp(buf, "compact") == 0)
            snprintf(st->status_bar, sizeof(st->status_bar), "compact");
        else if (strcmp(buf, "off") == 0 || strcmp(buf, "0") == 0)
            snprintf(st->status_bar, sizeof(st->status_bar), "off");
        else if (strcmp(buf, "full") == 0 || strcmp(buf, "1") == 0)
            snprintf(st->status_bar, sizeof(st->status_bar), "full");
    }

    (void)read_bool_file("screenshot", &st->screenshot);
    (void)read_bool_file("reduce-motion", &st->reduce_motion);
    (void)read_bool_file("ui-sounds", &st->ui_sounds);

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
}

/* ── Serialization and atomic save ────────────────────────────────────── */

static int
build_json(char *buf, size_t n, const struct shell_settings *st)
{
    int off = snprintf(buf, n,
        "{\"v\":%d,\"theme\":\"%s\",\"accent\":\"%s\","
        "\"status_bar\":\"%s\",\"hdmi_mode\":\"%s\",\"screenshot\":%s,"
        "\"reduce_motion\":%s,\"ui_sounds\":%s,\"time_zone\":\"%s\","
        "\"favorites\":[",
        SETTINGS_VERSION, st->theme, st->accent, st->status_bar,
        st->hdmi_mode, st->screenshot ? "true" : "false",
        st->reduce_motion ? "true" : "false",
        st->ui_sounds ? "true" : "false", st->time_zone);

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
fsync_dir(void)
{
    int fd = open(g_dir, O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        (void)fsync(fd);
        close(fd);
    }
}

static int
save_store(const struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    char tmp[340], bak[340], bad[340];
    struct shell_settings verify;

    if (build_json(json, sizeof(json), st) != 0) {
        PLAYOS_LOG_W("settings", "build_json failed");
        return -1;
    }

    snprintf(tmp, sizeof(tmp), "%s.tmp", g_path);
    snprintf(bak, sizeof(bak), "%s.bak", g_path);
    snprintf(bad, sizeof(bad), "%s.bad", g_path);
    (void)bad;

    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    size_t len = strlen(json);
    if (write(fd, json, len) != (ssize_t)len || fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    close(fd);

    if (parse_store(json, &verify) != 0) {
        unlink(tmp);
        return -1;
    }

    if (access(g_path, F_OK) == 0) {
        (void)unlink(bak);
        if (copy_file(g_path, bak) != 0)
            PLAYOS_LOG_W("settings", "backup copy failed");
    }

    if (rename(tmp, g_path) != 0) {
        unlink(tmp);
        return -1;
    }
    fsync_dir();
    return 0;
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

void
settings_apply(struct playos_shell *s)
{
    struct shell_settings st;
    char json[SETTINGS_MAX_BYTES];

    FILE *f = fopen(g_path, "r");
    if (!f) {
        migrate_legacy(&st);
        (void)save_store(&st);
    } else {
        size_t n = fread(json, 1, sizeof(json) - 1, f);
        fclose(f);
        json[n] = '\0';
        if (parse_store(json, &st) != 0) {
            char bad[340], bak[340];
            snprintf(bad, sizeof(bad), "%s.bad", g_path);
            snprintf(bak, sizeof(bak), "%s.bak", g_path);
            (void)rename(g_path, bad);
            PLAYOS_LOG_W("settings", "settings.json corrupt; trying backup");

            FILE *b = fopen(bak, "r");
            if (!b || (n = fread(json, 1, sizeof(json) - 1, b)) == 0) {
                if (b)
                    fclose(b);
                migrate_legacy(&st);
            } else {
                fclose(b);
                json[n] = '\0';
                if (parse_store(json, &st) != 0)
                    migrate_legacy(&st);
            }
        }
    }

    media_bar_theme_apply(st.theme);
    media_bar_accent_apply(st.accent);
    s->status_bar_mode = status_mode_from(st.status_bar);
    snprintf(s->hdmi_mode, sizeof(s->hdmi_mode), "%s", st.hdmi_mode);
    (void)settings_write_hdmi_mode(s->hdmi_mode);
    s->screenshot_enabled = st.screenshot;
    s->reduce_motion = st.reduce_motion;

    /* Sprint 49: one TZ for the whole process, applied here (load and change)
     * and never from a draw path — localtime_r is used everywhere after this. */
    setenv("TZ", st.time_zone[0] ? st.time_zone : "UTC", 1);
    tzset();
    PLAYOS_LOG_I("settings", "time zone: %s", st.time_zone);
    s->ui_sounds = st.ui_sounds;

    s->favorite_count = st.favorite_count;
    for (int i = 0; i < st.favorite_count; i++)
        snprintf(s->favorite_ids[i], sizeof(s->favorite_ids[0]),
                 "%s", st.favorites[i]);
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
    fsync_dir();
    return 0;
}

void
settings_mark_dirty(struct playos_shell *s)
{
    (void)s;
    g_dirty = true;
}

/* ── Sprint 47: clock display offset ──────────────────────────────────── */

static int
load_store_raw(struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    FILE *f = fopen(g_path, "r");

    if (!f) {
        migrate_legacy(st);
        return 0;
    }
    {
        size_t n = fread(json, 1, sizeof(json) - 1, f);
        fclose(f);
        json[n] = '\0';
    }
    if (parse_store(json, st) != 0) {
        migrate_legacy(st);
        return -1;
    }
    return 0;
}

const char *
settings_time_zone(void)
{
    static char zone[40];
    struct shell_settings st;

    (void)load_store_raw(&st);
    snprintf(zone, sizeof(zone), "%s", st.time_zone);
    return zone;
}

int
settings_set_time_zone(const char *tz)
{
    struct shell_settings st;

    if (!tz_valid(tz))
        return -1;
    (void)load_store_raw(&st);
    snprintf(st.time_zone, sizeof(st.time_zone), "%s", tz);
    return save_store(&st);
}

void
settings_flush(struct playos_shell *s)
{
    struct shell_settings st;

    if (!g_dirty || s->elapsed_time < g_next_flush)
        return;

    capture_store(s, &st);
    if (save_store(&st) != 0)
        PLAYOS_LOG_W("settings", "save failed");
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
    (void)save_store(&st);
    g_dirty = false;
}

void
settings_init(const char *dir)
{
    if (dir && dir[0])
        snprintf(g_dir, sizeof(g_dir), "%s", dir);
    make_paths();
    g_dirty = false;
    g_next_flush = 0.0;
}

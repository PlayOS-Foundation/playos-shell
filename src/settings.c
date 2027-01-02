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

#include "shell_paths.h"
#include "shell.h"
#include "settings.h"
#include "shell_fonts.h"
#include "shell_strings.h"
#include "icon_registry.h"
#include "shell_theme.h"
#include "json_util.h"
#include "ui_metrics.h"
#include "playos-runtime/store.h"

#include "timezone.h"
#include "playos/playos_logging.h"
#include "playos/playos_display.h"
#include "playos/playos_system.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SETTINGS_MAX_BYTES 16384
#define SETTINGS_VERSION   1


static const char *const k_themes[] = {
    "blue", "dark", "high-contrast", "oled", "midnight"
};
static const char *const k_accents[] = {
    "auto", "blue", "teal", "amber", "violet"
};

static int
default_text_scale(void)
{
    const char *model = playos_system_device_model();

    if (model && (strstr(model, "ROG") || strstr(model, "Ally")))
        return 110;
    return 100;
}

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
ensure_roots(struct shell_settings_ctx *c)
{
    if (c->dir[0] == '\0')
        (void)shell_data_path(c->dir, sizeof(c->dir), "config");
    if (c->profiles_root[0] == '\0')
        (void)shell_data_path(c->profiles_root, sizeof(c->profiles_root),
                              "profiles");
}

static void
make_paths(struct shell_settings_ctx *c)
{
    ensure_roots(c);
    snprintf(c->sys_path, sizeof(c->sys_path), "%s/settings.json", c->dir);
    if (!profile_id_valid(c->profile_id))
        snprintf(c->profile_id, sizeof(c->profile_id), "default");
    snprintf(c->profile_dir, sizeof(c->profile_dir), "%s/%s/settings",
             c->profiles_root, c->profile_id);
    snprintf(c->profile_path, sizeof(c->profile_path), "%s/settings.json",
             c->profile_dir);
}

const char *
settings_path(const struct playos_shell *s)
{
    return s ? s->settings_ctx.sys_path : "";
}

const char *
settings_profile_path(const struct playos_shell *s)
{
    return s ? s->settings_ctx.profile_path : "";
}

const char *
settings_profile_id(const struct playos_shell *s)
{
    return s ? s->settings_ctx.profile_id : "";
}

bool
settings_is_dirty(const struct playos_shell *s)
{
    return s && s->settings_ctx.dirty;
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
    snprintf(st->font, sizeof(st->font), "default");
    snprintf(st->language, sizeof(st->language), "en");
    snprintf(st->icon_pack, sizeof(st->icon_pack), "lucide");
    snprintf(st->status_bar, sizeof(st->status_bar), "full");
    snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "mirror");
    st->screenshot = true;
    st->reduce_motion = false;
    st->ui_sounds = true;
    st->text_scale = default_text_scale();
    st->status_time = true;
    st->status_wifi = true;
    st->status_battery = true;
    st->status_profile = true;
    st->status_hz = true;
    st->waves_stars = true;
    snprintf(st->time_zone, sizeof(st->time_zone), "UTC");
    st->brightness = -1;
    st->volume = -1;
}

/* ── Shared JSON reader helpers (Sprint 70) ───────────────────────────── */

static int
settings_version_ok(const char *json)
{
    int v = 0;
    return json_util_get_int(json, "v", &v) && v == SETTINGS_VERSION;
}

static int
settings_parse_favorites(const char *json, struct shell_settings *st)
{
    st->favorite_count = 0;

    for (int idx = 0; idx < SETTINGS_MAX_FAVORITES; idx++) {
        char id[SETTINGS_FAVORITE_LEN];
        if (!json_util_get_array_string(json, "favorites", idx,
                                        id, sizeof(id)))
            break;
        if (!id_valid(id))
            continue;
        {
            int dup = 0;
            for (int k = 0; k < st->favorite_count; k++)
                if (strcmp(st->favorites[k], id) == 0)
                    dup = 1;
            if (!dup)
                snprintf(st->favorites[st->favorite_count++],
                         SETTINGS_FAVORITE_LEN, "%s", id);
        }
    }
    return 0;
}

static int
parse_system_fields(const char *json, struct shell_settings *st)
{
    char tmp[32];

    if (json_util_get_string(json, "hdmi_mode", tmp, sizeof(tmp)) &&
        (strcmp(tmp, "mirror") == 0 || strcmp(tmp, "external") == 0))
        snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "%.*s", (int)sizeof(st->hdmi_mode) - 1, tmp);

    /* Sprint 49: an unknown id is ignored so the default (UTC) applies, and
     * the UI then shows UTC — never a silent half-shift. */
    {
        char zone[40];
        if (json_util_get_string(json, "time_zone", zone, sizeof(zone)) &&
            tz_valid(zone))
            snprintf(st->time_zone, sizeof(st->time_zone), "%s", zone);
    }
    {
        int n;
        if (json_util_get_int(json, "brightness", &n) && n >= 0 && n <= 100)
            st->brightness = n;
        if (json_util_get_int(json, "volume", &n) && n >= 0 && n <= 100)
            st->volume = n;
    }
    return 0;
}

static int
parse_profile_fields(const char *json, struct shell_settings *st)
{
    char tmp[32];

    if (json_util_get_string(json, "theme", tmp, sizeof(tmp)) &&
        in_list(tmp, k_themes, sizeof(k_themes) / sizeof(k_themes[0])))
        snprintf(st->theme, sizeof(st->theme), "%.*s", (int)sizeof(st->theme) - 1, tmp);

    if (json_util_get_string(json, "accent", tmp, sizeof(tmp)) &&
        in_list(tmp, k_accents, sizeof(k_accents) / sizeof(k_accents[0])))
        snprintf(st->accent, sizeof(st->accent), "%.*s", (int)sizeof(st->accent) - 1, tmp);

    if (json_util_get_string(json, "font", tmp, sizeof(tmp)) &&
        shell_font_valid(tmp))
        snprintf(st->font, sizeof(st->font), "%.*s", (int)sizeof(st->font) - 1, tmp);

    if (json_util_get_string(json, "language", tmp, sizeof(tmp)) &&
        shell_strings_lang_valid(tmp))
        snprintf(st->language, sizeof(st->language), "%.*s",
                 (int)sizeof(st->language) - 1, tmp);

    if (json_util_get_string(json, "icon_pack", tmp, sizeof(tmp)) &&
        (strcmp(tmp, "playos") == 0 || strcmp(tmp, "lucide") == 0))
        snprintf(st->icon_pack, sizeof(st->icon_pack), "%.*s",
                 (int)sizeof(st->icon_pack) - 1, tmp);

    if (json_util_get_string(json, "status_bar", tmp, sizeof(tmp)) &&
        (strcmp(tmp, "full") == 0 || strcmp(tmp, "compact") == 0 ||
         strcmp(tmp, "off") == 0))
        snprintf(st->status_bar, sizeof(st->status_bar), "%.*s", (int)sizeof(st->status_bar) - 1, tmp);

    {
        int b = 0;
        if (json_util_get_bool(json, "screenshot", &b))
            st->screenshot = b != 0;
        if (json_util_get_bool(json, "reduce_motion", &b))
            st->reduce_motion = b != 0;
        if (json_util_get_bool(json, "ui_sounds", &b))
            st->ui_sounds = b != 0;
        if (json_util_get_bool(json, "status_time", &b))
            st->status_time = b != 0;
        if (json_util_get_bool(json, "status_wifi", &b))
            st->status_wifi = b != 0;
        if (json_util_get_bool(json, "status_battery", &b))
            st->status_battery = b != 0;
        if (json_util_get_bool(json, "status_profile", &b))
            st->status_profile = b != 0;
        if (json_util_get_bool(json, "status_hz", &b))
            st->status_hz = b != 0;
        if (json_util_get_bool(json, "waves_stars", &b))
            st->waves_stars = b != 0;
    }
    {
        int ts = 0;
        if (json_util_get_int(json, "text_scale", &ts)) {
            if (ts < 100) ts = 100;
            if (ts > 120) ts = 120;
            st->text_scale = ts;
        }
    }

    return settings_parse_favorites(json, st);
}

/* ── Legacy migration ─────────────────────────────────────────────────── */

static int
read_line_file(const struct shell_settings_ctx *c, const char *name,
               char *out, size_t out_sz)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", c->dir, name);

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
read_bool_file(const struct shell_settings_ctx *c, const char *name, bool *out)
{
    char buf[8];
    if (read_line_file(c, name, buf, sizeof(buf)) != 0)
        return -1;
    if (buf[0] == '1') { *out = true;  return 0; }
    if (buf[0] == '0') { *out = false; return 0; }
    return -1;
}

static int
migrate_legacy(const struct shell_settings_ctx *c, struct shell_settings *st)
{
    char buf[64];
    int found = 0;

    if (read_line_file(c, "theme", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_themes, sizeof(k_themes) / sizeof(k_themes[0]))) {
        snprintf(st->theme, sizeof(st->theme), "%.*s", (int)sizeof(st->theme) - 1, buf);
        found = 1;
    }

    if (read_line_file(c, "accent", buf, sizeof(buf)) == 0 &&
        in_list(buf, k_accents, sizeof(k_accents) / sizeof(k_accents[0]))) {
        snprintf(st->accent, sizeof(st->accent), "%.*s", (int)sizeof(st->accent) - 1, buf);
        found = 1;
    }

    if (read_line_file(c, "status-bar", buf, sizeof(buf)) == 0) {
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

    if (read_bool_file(c, "screenshot", &st->screenshot) == 0)
        found = 1;
    if (read_bool_file(c, "reduce-motion", &st->reduce_motion) == 0)
        found = 1;
    if (read_bool_file(c, "ui-sounds", &st->ui_sounds) == 0)
        found = 1;

    char path[320];
    snprintf(path, sizeof(path), "%s/favorites", c->dir);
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
                         SETTINGS_FAVORITE_LEN, "%.127s", line);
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
        "{\"v\":%d,\"theme\":\"%s\",\"accent\":\"%s\",\"font\":\"%s\","
        "\"language\":\"%s\",\"icon_pack\":\"%s\",\"status_bar\":\"%s\",\"screenshot\":%s,"
        "\"reduce_motion\":%s,\"ui_sounds\":%s,\"text_scale\":%d,"
        "\"status_time\":%s,\"status_wifi\":%s,"
        "\"status_battery\":%s,\"status_profile\":%s,"
        "\"status_hz\":%s,\"waves_stars\":%s,\"favorites\":[",
        SETTINGS_VERSION, st->theme, st->accent, st->font, st->language,
        st->icon_pack, st->status_bar, st->screenshot ? "true" : "false",
        st->reduce_motion ? "true" : "false",
        st->ui_sounds ? "true" : "false", st->text_scale,
        st->status_time ? "true" : "false",
        st->status_wifi ? "true" : "false",
        st->status_battery ? "true" : "false",
        st->status_profile ? "true" : "false",
        st->status_hz ? "true" : "false",
        st->waves_stars ? "true" : "false");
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

static void
settings_store_log(void *uc, const char *line)
{
    (void)uc;
    PLAYOS_LOG_W("store", "%s", line ? line : "");
}

static int
save_json(const char *path, const char *json,
          int (*verify)(const char *, struct shell_settings *),
          const struct shell_settings *st)
{
    struct shell_settings check;
    struct playos_store store;
    int rc;

    set_defaults(&check);
    if (!settings_version_ok(json) || verify(json, &check) != 0)
        return -1;
    if (playos_store_init(&store, path, 0644, SETTINGS_MAX_BYTES) !=
        PLAYOS_STORE_OK)
        return -1;
    playos_store_set_logger(&store, settings_store_log, NULL);
    store.lock_timeout_ms = 250;
    rc = playos_store_save(&store, json, strlen(json));
    if (rc != PLAYOS_STORE_OK)
        PLAYOS_LOG_W("settings", "store save %s failed rc=%d len=%zu", path, rc, strlen(json));
    (void)st;
    return rc == PLAYOS_STORE_OK ? 0 : -1;
}

static int
save_system_store(const struct shell_settings_ctx *c,
                  const struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    if (build_system_json(json, sizeof(json), st) != 0)
        return -1;
    return save_json(c->sys_path, json, parse_system_fields, st);
}

static int
save_profile_store(const struct shell_settings_ctx *c,
                   const struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];
    if (build_profile_json(json, sizeof(json), st) != 0)
        return -1;
    return save_json(c->profile_path, json, parse_profile_fields, st);
}

/* Load one JSON store. Returns 0 ok, 1 missing, -1 corrupt/unreadable. */
static int
load_json(const char *path, char *json, size_t json_sz,
          int (*parse)(const char *, struct shell_settings *),
          struct shell_settings *st)
{
    struct playos_store store;
    size_t len = 0;
    char detail[128] = {0};
    int rc;

    if (playos_store_init(&store, path, 0644, SETTINGS_MAX_BYTES) !=
        PLAYOS_STORE_OK)
        return -1;
    playos_store_set_logger(&store, settings_store_log, NULL);
    rc = playos_store_load(&store, json, json_sz, &len, detail, sizeof(detail));
    if (rc == PLAYOS_STORE_MISSING)
        return 1;
    if (rc != PLAYOS_STORE_OK && rc != PLAYOS_STORE_RECOVERED_BAK &&
        rc != PLAYOS_STORE_RECOVERED_PREV) {
        PLAYOS_LOG_W("settings", "%s unreadable (%s)", path,
                     detail[0] ? detail : "error");
        return -1;
    }
    if (!settings_version_ok(json) || parse(json, st) != 0) {
        PLAYOS_LOG_W("settings", "%s payload invalid", path);
        return -1;
    }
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

static void load_hw_policy(struct playos_shell *s);

static void
apply_to_shell(struct playos_shell *s, const struct shell_settings *st)
{
    shell_theme_apply(st->theme);
    shell_accent_apply(st->accent);
    shell_font_apply(shell_font_valid(st->font) ? st->font : "default");
    if (shell_strings_set_locale(st->language) != 0)
        PLAYOS_LOG_W("settings", "invalid language '%s', using en",
                     st->language);
    else
        PLAYOS_LOG_I("settings", "language: %s", shell_strings_locale());
    icon_registry_set_pack(strcmp(st->icon_pack, "playos") == 0
                           ? SHELL_ICON_PACK_PLAYOS
                           : SHELL_ICON_PACK_LUCIDE);
    s->status_bar_mode = status_mode_from(st->status_bar);
    s->status_time = st->status_time;
    s->status_wifi = st->status_wifi;
    s->status_battery = st->status_battery;
    s->status_profile = st->status_profile;
    s->status_hz = st->status_hz;
    s->waves_stars = st->waves_stars;
    snprintf(s->hdmi_mode, sizeof(s->hdmi_mode), "%s", st->hdmi_mode);
    (void)settings_write_hdmi_mode(s, s->hdmi_mode);
    s->screenshot_enabled = st->screenshot;
    s->reduce_motion = st->reduce_motion;

    /* Sprint 49: one TZ for the whole process, applied here (load and change)
     * and never from a draw path — localtime_r is used everywhere after this. */
    setenv("TZ", st->time_zone[0] ? st->time_zone : "UTC", 1);
    tzset();
    PLAYOS_LOG_I("settings", "time zone: %s", st->time_zone);
    s->ui_sounds = st->ui_sounds;
    s->text_scale = (st->text_scale >= 100 && st->text_scale <= 120)
                        ? st->text_scale : default_text_scale();
    ui_metrics_set_text_scale((float)s->text_scale / 100.0f);
    PLAYOS_LOG_I("settings", "text scale: %d%%", s->text_scale);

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
    struct shell_settings_ctx *c = &s->settings_ctx;
    struct shell_settings st;
    char json[SETTINGS_MAX_BYTES];
    int sys_rc;
    int prof_rc;

    set_defaults(&st);

    /* System store: combined legacy files still carry these keys too. */
    sys_rc = load_json(c->sys_path, json, sizeof(json), parse_system_fields,
                       &st);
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
            load_json(c->sys_path, sys_json, sizeof(sys_json),
                      parse_system_fields, &combined) == 0;

        prof_rc = load_json(c->profile_path, json, sizeof(json),
                            parse_profile_fields, &st);
        if (prof_rc != 0 && strcmp(c->profile_id, "default") == 0) {
            int migrated = 0;
            if (have_sys_json && strstr(sys_json, "\"theme\"") != NULL &&
                settings_version_ok(sys_json)) {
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
                (void)save_system_store(c, &st);
            }
            if (!migrated) {
                (void)migrate_legacy(c, &st);
            }
            if (save_profile_store(c, &st) != 0)
                PLAYOS_LOG_W("settings", "profile store save failed");
        } else if (prof_rc < 0) {
            PLAYOS_LOG_W("settings", "profile store unusable; defaults applied");
        }
    }

    if (sys_rc == 1)
        (void)save_system_store(c, &st);

    apply_to_shell(s, &st);
    load_hw_policy(s);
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
    snprintf(st->theme, sizeof(st->theme), "%s", shell_theme_id());
    snprintf(st->accent, sizeof(st->accent), "%s", shell_accent_id());
    snprintf(st->font, sizeof(st->font), "%s", shell_font_id());
    snprintf(st->language, sizeof(st->language), "%s",
             shell_strings_locale());
    snprintf(st->icon_pack, sizeof(st->icon_pack), "%s",
             icon_registry_pack() == SHELL_ICON_PACK_PLAYOS
             ? "playos" : "lucide");
    status_mode_to(s->status_bar_mode, st->status_bar, sizeof(st->status_bar));
    st->status_time = s->status_time;
    st->status_wifi = s->status_wifi;
    st->status_battery = s->status_battery;
    st->status_profile = s->status_profile;
    st->status_hz = s->status_hz;
    st->waves_stars = s->waves_stars;
    snprintf(st->hdmi_mode, sizeof(st->hdmi_mode), "%s", s->hdmi_mode);
    st->screenshot = s->screenshot_enabled;
    st->reduce_motion = s->reduce_motion;
    st->ui_sounds = s->ui_sounds;
    st->text_scale = (s->text_scale >= 100 && s->text_scale <= 120)
                         ? s->text_scale : default_text_scale();
    st->brightness = s->display_brightness_valid ? s->display_brightness : -1;
    st->volume = (s->audio_volume_percent >= 0 && s->audio_volume_percent <= 100)
                     ? s->audio_volume_percent : -1;
    /* Sprint 49: the zone is not part of the shell's UI state, so carry it
     * over explicitly — otherwise a theme switch would reset it to UTC. */
    snprintf(st->time_zone, sizeof(st->time_zone), "%s", settings_time_zone(s));
    st->favorite_count = s->favorite_count;
    for (int i = 0; i < s->favorite_count && i < SETTINGS_MAX_FAVORITES; i++)
        snprintf(st->favorites[i], SETTINGS_FAVORITE_LEN, "%s",
                 s->favorite_ids[i]);
}

int
settings_write_hdmi_mode(const struct playos_shell *s, const char *mode)
{
    char path[340], tmp[340];

    if (!s)
        return -1;
    if (!mode || !mode[0])
        mode = "mirror";
    if (strcmp(mode, "external") != 0)
        mode = "mirror";

    snprintf(path, sizeof(path), "%s/hdmi-mode", s->settings_ctx.dir);
    snprintf(tmp, sizeof(tmp), "%s/hdmi-mode.tmp", s->settings_ctx.dir);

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

int
settings_write_plain_file(const struct playos_shell *s, const char *name,
                          const char *value)
{
    char path[340], tmp[340];
    const char *dir;
    FILE *f;
    int ok;

    if (!s)
        return -1;
    dir = s->settings_ctx.dir;
    if (!name || !name[0] || strchr(name, '/') != NULL || !value)
        return -1;
    if (snprintf(path, sizeof(path), "%s/%s", dir, name) >=
            (int)sizeof(path) ||
        snprintf(tmp, sizeof(tmp), "%s/%s.tmp", dir, name) >=
            (int)sizeof(tmp))
        return -1;
    f = fopen(tmp, "w");
    if (!f)
        return -1;
    ok = fprintf(f, "%s\n", value) > 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    fsync_parent(path);
    return 0;
}

static int
read_plain_line(const struct shell_settings_ctx *c, const char *name,
                char *out, size_t out_sz)
{
    char path[340];
    FILE *f;
    size_t n;

    if (!name || !out || out_sz == 0)
        return -1;
    if (snprintf(path, sizeof(path), "%s/%s", c->dir, name) >=
        (int)sizeof(path))
        return -1;
    f = fopen(path, "r");
    if (!f)
        return -1;
    if (!fgets(out, (int)out_sz, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                     out[n - 1] == ' ' || out[n - 1] == '\t'))
        out[--n] = '\0';
    return out[0] ? 0 : -1;
}

/* Sprint 98: hardware policy files are plain one-value files so init can
 * apply them at boot before the shell runs. Missing/malformed → defaults. */
static void
load_hw_policy(struct playos_shell *s)
{
    char buf[32];

    s->hw_battery_limit = 100;
    if (read_plain_line(&s->settings_ctx, "battery-limit", buf, sizeof(buf)) == 0) {
        int v = atoi(buf);
        if (v == 60 || v == 80 || v == 100)
            s->hw_battery_limit = v;
        else
            PLAYOS_LOG_W("settings", "invalid battery-limit '%s' - using 100",
                         buf);
    }

    snprintf(s->hw_tdp_preset, sizeof(s->hw_tdp_preset), "auto");
    if (read_plain_line(&s->settings_ctx, "tdp-preset", buf, sizeof(buf)) == 0) {
        if (strcmp(buf, "auto") == 0 || strcmp(buf, "low") == 0 ||
            strcmp(buf, "balanced") == 0 || strcmp(buf, "performance") == 0)
            snprintf(s->hw_tdp_preset, sizeof(s->hw_tdp_preset), "%.15s", buf);
        else
            PLAYOS_LOG_W("settings", "invalid tdp-preset '%s' - using auto",
                         buf);
    }

    s->hw_panel_overdrive = 0;
    if (read_plain_line(&s->settings_ctx, "panel-overdrive", buf, sizeof(buf)) == 0) {
        if (strcmp(buf, "0") == 0 || strcmp(buf, "1") == 0)
            s->hw_panel_overdrive = atoi(buf);
        else
            PLAYOS_LOG_W("settings", "invalid panel-overdrive '%s' - using 0",
                         buf);
    }
}

int
settings_cycle_battery_limit(int current, int left)
{
    static const int opts[3] = { 100, 80, 60 };
    int idx = 0;

    for (int i = 0; i < 3; i++)
        if (opts[i] == current)
            idx = i;
    return opts[(idx + (left ? 2 : 1)) % 3];
}

const char *
settings_cycle_tdp_preset(const char *current, int left)
{
    static const char *const opts[4] = {
        "auto", "low", "balanced", "performance"
    };
    int idx = 0;

    for (int i = 0; i < 4; i++)
        if (current && strcmp(opts[i], current) == 0)
            idx = i;
    return opts[(idx + (left ? 3 : 1)) % 4];
}

const char *
settings_tdp_preset_label(const char *preset)
{
    if (!preset)
        return "Auto";
    if (strcmp(preset, "low") == 0)
        return "Low";
    if (strcmp(preset, "balanced") == 0)
        return "Balanced";
    if (strcmp(preset, "performance") == 0)
        return "Performance";
    return "Auto";
}

int
settings_perf_row_count(int battery_supported, int tdp_supported)
{
    return 1 + (battery_supported ? 1 : 0) + (tdp_supported ? 1 : 0);
}

int
settings_perf_row_kind(int row, int battery_supported, int tdp_supported)
{
    int idx = 1;

    if (row == 0)
        return 0;   /* Performance profile */
    if (battery_supported) {
        if (row == idx)
            return 1;   /* Battery limit */
        idx++;
    }
    if (tdp_supported) {
        if (row == idx)
            return 2;   /* TDP preset */
        idx++;
    }
    return -1;
}

void
settings_mark_dirty(struct playos_shell *s)
{
    if (s)
        s->settings_ctx.dirty = true;
}

/* ── Sprint 47: clock display offset ──────────────────────────────────── */

static void
load_system_raw(const struct shell_settings_ctx *c, struct shell_settings *st)
{
    char json[SETTINGS_MAX_BYTES];

    set_defaults(st);
    if (load_json(c->sys_path, json, sizeof(json), parse_system_fields, st) < 0)
        set_defaults(st);
}

const char *
settings_time_zone(struct playos_shell *s)
{
    struct shell_settings st;

    if (!s)
        return "";
    load_system_raw(&s->settings_ctx, &st);
    snprintf(s->settings_ctx.time_zone, sizeof(s->settings_ctx.time_zone),
             "%s", st.time_zone);
    return s->settings_ctx.time_zone;
}

int
settings_set_time_zone(const struct playos_shell *s, const char *tz)
{
    struct shell_settings st;

    if (!s || !tz_valid(tz))
        return -1;
    load_system_raw(&s->settings_ctx, &st);
    snprintf(st.time_zone, sizeof(st.time_zone), "%s", tz);
    return save_system_store(&s->settings_ctx, &st);
}

void
settings_flush(struct playos_shell *s)
{
    struct shell_settings_ctx *c;
    struct shell_settings st;

    if (!s)
        return;
    c = &s->settings_ctx;
    if (!c->dirty || s->elapsed_time < c->next_flush)
        return;

    capture_store(s, &st);
    if (save_system_store(c, &st) != 0)
        PLAYOS_LOG_W("settings", "system save failed");
    if (save_profile_store(c, &st) != 0)
        PLAYOS_LOG_W("settings", "profile save failed");
    c->dirty = false;
    c->next_flush = s->elapsed_time + 1.0;
}

void
settings_flush_now(struct playos_shell *s)
{
    struct shell_settings_ctx *c;
    struct shell_settings st;

    if (!s)
        return;
    c = &s->settings_ctx;
    if (!c->dirty)
        return;
    capture_store(s, &st);
    (void)save_system_store(c, &st);
    (void)save_profile_store(c, &st);
    c->dirty = false;
}

void
settings_init(struct playos_shell *s, const char *dir)
{
    struct shell_settings_ctx *c;

    if (!s)
        return;
    c = &s->settings_ctx;
    memset(c, 0, sizeof(*c));
    if (dir && dir[0])
        snprintf(c->dir, sizeof(c->dir), "%s", dir);
    snprintf(c->profile_id, sizeof(c->profile_id), "default");
    make_paths(c);
    c->dirty = false;
    c->next_flush = 0.0;
}

void
settings_set_profiles_root(struct playos_shell *s, const char *root)
{
    if (!s)
        return;
    if (root && root[0])
        snprintf(s->settings_ctx.profiles_root,
                 sizeof(s->settings_ctx.profiles_root), "%s", root);
    make_paths(&s->settings_ctx);
}

int
settings_set_profile(struct playos_shell *s, const char *profile_id)
{
    if (!s || !profile_id_valid(profile_id))
        return -1;
    snprintf(s->settings_ctx.profile_id,
             sizeof(s->settings_ctx.profile_id), "%s", profile_id);
    make_paths(&s->settings_ctx);
    return 0;
}

const char *
settings_canonical_profile_id(struct playos_shell *s, const char *requested)
{
    if (settings_set_profile(s, requested) != 0)
        (void)settings_set_profile(s, "default");
    return settings_profile_id(s);
}

/**
 * screen_time.c — Date & Time (Sprint 47, ADR-0017)
 *
 * Reached from the Media Bar System column. init owns the clock; this screen
 * asks it for the status, requests a sync, and picks the display time zone
 * (Sprint 49 / ADR-0019) — the system clock always stays UTC. Manual set exists
 * for the case NTP cannot reach anything, e.g. a network that drops UDP/123,
 * and is entered in the selected zone's local time.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar.h"
#include "media_bar_theme.h"
#include "settings.h"
#include "timezone.h"
#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum time_row {
    TIME_ROW_SYNC = 0,
    TIME_ROW_ZONE,
    TIME_ROW_MANUAL,
    TIME_ROW_COUNT
};

enum edit_field {
    EDIT_DAY = 0,
    EDIT_MONTH,
    EDIT_YEAR,
    EDIT_HOUR,
    EDIT_MINUTE,
    EDIT_FIELD_COUNT
};

static struct {
    int  sel;
    int  synced;
    char source[16];
    char status[96];      /* "Synced 2 min ago" / "Not set" / "No network" */
    char zone[40];        /* IANA id currently selected */
    int  busy;
    double poll_next;     /* next status poll while a sync is in flight */
    int  polls;           /* polls left before giving up */

    int     editing;      /* manual editor open */
    int     field;        /* enum edit_field */
    struct tm edit;

    int     picking;      /* time-zone list open */
    int     pick_sel;
    int     pick_top;
} g;

/* ── JSON field readers (flat object, same style as the update code) ──── */

static int
json_str(const char *json, const char *key, char *out, size_t out_sz)
{
    char pat[48];
    const char *p;

    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p)
        return -1;
    p = strchr(p + strlen(pat), ':');
    if (!p)
        return -1;
    p = strchr(p, '"');
    if (!p)
        return -1;
    {
        const char *end = strchr(p + 1, '"');
        size_t len;
        if (!end)
            return -1;
        len = (size_t)(end - (p + 1));
        if (len >= out_sz)
            len = out_sz - 1;
        memcpy(out, p + 1, len);
        out[len] = '\0';
    }
    return 0;
}

static int
json_bool_field(const char *json, const char *key)
{
    char pat[48];
    const char *p;

    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p)
        return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p)
        return 0;
    return strncmp(p + 1, "true", 4) == 0;
}

static long long
json_ll(const char *json, const char *key)
{
    char pat[48];
    const char *p;

    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p)
        return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p)
        return 0;
    return strtoll(p + 1, NULL, 10);
}

/* ── Status ───────────────────────────────────────────────────────────── */

static void
format_age(time_t then, char *out, size_t out_sz)
{
    long long age;

    if (then <= 0) {
        snprintf(out, out_sz, "never");
        return;
    }
    age = (long long)time(NULL) - (long long)then;
    if (age < 0)
        age = 0;
    if (age < 90)
        snprintf(out, out_sz, "%lld s ago", age);
    else if (age < 5400)
        snprintf(out, out_sz, "%lld min ago", age / 60);
    else
        snprintf(out, out_sz, "%lld h ago", age / 3600);
}

static void
time_refresh(void)
{
    char buf[512];
    char age[32];
    long long last_sync;
    int pending = 0;

    g.source[0] = '\0';
    g.synced = 0;

#ifdef PLAYOS_TRUSTED_IPC
    if (playos_trusted_time_status(-1, buf, sizeof(buf)) != 0) {
        snprintf(g.status, sizeof(g.status), "Clock service unavailable");
        return;
    }
#else
    snprintf(g.status, sizeof(g.status), "Trusted IPC not built in");
    return;
#endif

    g.synced = json_bool_field(buf, "synced");
    pending = json_bool_field(buf, "pending");
    (void)json_str(buf, "source", g.source, sizeof(g.source));
    last_sync = json_ll(buf, "last_sync");
    format_age((time_t)last_sync, age, sizeof(age));

    if (pending)
        snprintf(g.status, sizeof(g.status), "Syncing...");
    else if (g.synced)
        snprintf(g.status, sizeof(g.status), "Synced %s", age);
    else if (strcmp(g.source, "manual") == 0)
        snprintf(g.status, sizeof(g.status), "Set manually (not verified)");
    else if (strcmp(g.source, "floor") == 0)
        snprintf(g.status, sizeof(g.status), "Restored from last known time");
    else if (strcmp(g.source, "firmware") == 0)
        snprintf(g.status, sizeof(g.status), "Firmware time, not synced");
    else
        snprintf(g.status, sizeof(g.status), "Time not set");
}

/* ── Screen ───────────────────────────────────────────────────────────── */

void
screen_time_enter(struct playos_shell *s)
{
    (void)s;

    g.sel = TIME_ROW_SYNC;
    g.busy = 0;
    g.polls = 0;
    g.editing = 0;
    g.picking = 0;
    snprintf(g.zone, sizeof(g.zone), "%s", settings_time_zone());
    time_refresh();
}

static int
zone_index(const char *id)
{
    for (int i = 0; i < tz_count(); i++)
        if (strcmp(tz_id(i), id) == 0)
            return i;
    return 0;   /* UTC */
}

static void
open_zone_list(void)
{
    g.picking = 1;
    g.pick_sel = zone_index(g.zone);
    g.pick_top = 0;
}

static void
choose_zone(struct playos_shell *s, int index)
{
    const char *id = tz_id(index);
    char msg[96];

    g.picking = 0;
    if (settings_set_time_zone(id) != 0) {
        shell_set_toast(s, "Could not save the time zone");
        return;
    }

    snprintf(g.zone, sizeof(g.zone), "%s", id);
    /* One TZ for the process, exactly as settings_apply does it. */
    setenv("TZ", g.zone, 1);
    tzset();

    {
        char city[32], off[16];
        tz_city_label(id, city, sizeof(city));
        tz_offset_label(id, off, sizeof(off));
        snprintf(msg, sizeof(msg), "Time zone: %s (%s)", city, off);
    }
    shell_set_toast(s, msg);
    PLAYOS_LOG_I("shell", "clock: time zone set to '%s'", id);
}

static void
begin_manual_edit(void)
{
    time_t now = time(NULL);
    struct tm tm;

    /* Local fields: the editor reads and writes the selected zone's time. */
    if (!localtime_r(&now, &tm))
        memset(&tm, 0, sizeof(tm));
    g.edit = tm;
    g.editing = 1;
    g.field = EDIT_DAY;
}

static void
commit_manual_edit(struct playos_shell *s)
{
    struct tm tm = g.edit;
    time_t epoch;

    /* The fields are local to the selected zone, so mktime() is the only
     * correct conversion: it applies the zone and the DST rule for that date.
     * tm_isdst = -1 lets the library decide, including on a transition day. */
    tm.tm_isdst = -1;
    tm.tm_sec = 0;
    epoch = mktime(&tm);
    if (epoch <= 0) {
        shell_set_toast(s, "That date is not valid");
        return;
    }

#ifdef PLAYOS_TRUSTED_IPC
    {
        char buf[512];
        if (playos_trusted_set_clock(-1, (long long)epoch, buf, sizeof(buf)) == 0) {
            shell_set_toast(s, "Clock set manually");
            g.editing = 0;
            time_refresh();
        } else {
            shell_set_toast(s, "Could not set the clock");
        }
    }
#else
    (void)epoch;
    shell_set_toast(s, "Trusted IPC not available");
#endif
}

void
screen_time_update(struct playos_shell *s)
{
    if (s->is_suspended)
        return;

    if (g.busy && s->elapsed_time >= g.poll_next) {
        time_refresh();
        if (g.synced || --g.polls <= 0) {
            g.busy = 0;
            shell_set_toast(s, g.synced ? "Clock synced" : "Sync failed");
        } else {
            g.poll_next = s->elapsed_time + 0.5;
        }
    }

    if (g.editing) {
        int days_in_month;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.editing = 0;
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            commit_manual_edit(s);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) && g.field > 0)
            g.field--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) &&
            g.field < EDIT_FIELD_COUNT - 1)
            g.field++;

        days_in_month = 31;
        if (g.edit.tm_mon == 1)
            days_in_month = 29;
        else if (g.edit.tm_mon == 3 || g.edit.tm_mon == 5 ||
                 g.edit.tm_mon == 8 || g.edit.tm_mon == 10)
            days_in_month = 30;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            int step = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ? 1 : -1;

            switch (g.field) {
            case EDIT_DAY:
                g.edit.tm_mday += step;
                if (g.edit.tm_mday < 1)
                    g.edit.tm_mday = days_in_month;
                if (g.edit.tm_mday > days_in_month)
                    g.edit.tm_mday = 1;
                break;
            case EDIT_MONTH:
                g.edit.tm_mon = (g.edit.tm_mon + step + 12) % 12;
                break;
            case EDIT_YEAR:
                g.edit.tm_year += step;
                if (g.edit.tm_year < 124) /* 2024 */
                    g.edit.tm_year = 124;
                if (g.edit.tm_year > 200)
                    g.edit.tm_year = 200;
                break;
            case EDIT_HOUR:
                g.edit.tm_hour = (g.edit.tm_hour + step + 24) % 24;
                break;
            case EDIT_MINUTE:
                g.edit.tm_min = (g.edit.tm_min + step + 60) % 60;
                break;
            default:
                break;
            }
        }
        return;
    }

    if (g.picking) {
        int vis = 8;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            g.picking = 0;
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            choose_zone(s, g.pick_sel);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && g.pick_sel > 0)
            g.pick_sel--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
            g.pick_sel < tz_count() - 1)
            g.pick_sel++;

        /* Keep the cursor inside the window the draw will show. */
        if (g.pick_sel < g.pick_top)
            g.pick_top = g.pick_sel;
        if (g.pick_sel >= g.pick_top + vis)
            g.pick_top = g.pick_sel - vis + 1;
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && g.sel > 0)
        g.sel--;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
        g.sel < TIME_ROW_COUNT - 1)
        g.sel++;

    if (g.sel == TIME_ROW_ZONE &&
        shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        open_zone_list();
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        if (g.sel == TIME_ROW_SYNC) {
#ifdef PLAYOS_TRUSTED_IPC
            char buf[512];
            (void)playos_trusted_sync_clock(-1, 1, buf, sizeof(buf));
            time_refresh();
            /* The exchange takes seconds and init must not block on it, so
             * poll the status from the update loop instead of claiming a
             * result we do not have yet. */
            g.busy = 1;
            g.polls = 20;
            g.poll_next = s->elapsed_time + 0.5;
#else
            shell_set_toast(s, "Trusted IPC not available");
#endif
        } else if (g.sel == TIME_ROW_MANUAL) {
            begin_manual_edit();
        }
    }
}

/* ── Drawing ──────────────────────────────────────────────────────────── */

static void
draw_row(struct playos_shell *s, int row, const char *label, const char *value,
         float y, float scale, float row_h)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    float x = (float)s->output_width * 0.12f;
    float w = (float)s->output_width * 0.76f;

    if (g.sel == row) {
        render_draw_rect(x - row_h * 0.4f, y - row_h * 0.25f, w + row_h * 0.8f,
                         row_h, t->focus_r, t->focus_g, t->focus_b, 0.22f);
    }
    render_draw_text(label, x, y, scale, t->text_r, t->text_g, t->text_b, 1.0f);

    if (value && value[0]) {
        float vw = render_text_width(value, scale);
        render_draw_text(value, x + w - vw, y, scale, t->dim_r, t->dim_g,
                         t->dim_b, 1.0f);
    }
}

void
screen_time_draw(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    float y = (float)h * 0.30f;
    float step = base * 5.0f;
    float scale = base * 0.55f;
    static const char *const k_months_short[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    static const char *const k_fields[EDIT_FIELD_COUNT] = {
        "Day", "Month", "Year", "Hour", "Minute"
    };

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    media_bar_background_draw(s);

    render_draw_text_bold("Date & Time", (float)w * 0.12f, (float)h * 0.16f,
                          base * 0.85f, t->text_r, t->text_g, t->text_b, 1.0f);
    {
        float ar, ag, ab;
        media_bar_accent_rgb(MEDIA_BAR_SYSTEM, &ar, &ag, &ab);
        render_draw_rect((float)w * 0.12f, (float)h * 0.21f,
                         (float)w * 0.76f, base * 0.12f, ar, ag, ab, 0.7f);
    }

    if (g.editing) {
        char day[8], mon[8], year[16], hour[8], minute[8];
        char line[64];

        snprintf(day, sizeof(day), "%02d", g.edit.tm_mday);
        snprintf(mon, sizeof(mon), "%s", k_months_short[g.edit.tm_mon % 12]);
        snprintf(year, sizeof(year), "%d", g.edit.tm_year + 1900);
        snprintf(hour, sizeof(hour), "%02d", g.edit.tm_hour);
        snprintf(minute, sizeof(minute), "%02d", g.edit.tm_min);
        snprintf(line, sizeof(line), "%s %s %s   %s:%s", day, mon, year, hour,
                 minute);

        {
            char city[32], title[64];

            tz_city_label(g.zone, city, sizeof(city));
            snprintf(title, sizeof(title), "Set date and time (%s)", city);
            render_draw_text(title, (float)w * 0.12f, y, scale,
                             t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }
        render_draw_text_bold(line, (float)w * 0.12f, y + step, base * 0.9f,
                              t->text_r, t->text_g, t->text_b, 1.0f);
        snprintf(line, sizeof(line), "Editing: %s", k_fields[g.field]);
        render_draw_text(line, (float)w * 0.12f, y + step * 2.0f, scale,
                         t->accent_r, t->accent_g, t->accent_b, 1.0f);
        render_draw_text("Up/Down: change   Left/Right: field",
                         (float)w * 0.12f, (float)h * 0.80f, base * 0.48f,
                         t->dim_r, t->dim_g, t->dim_b, 1.0f);
        render_draw_text("A: Apply   B: Cancel", (float)w * 0.12f,
                         (float)h * 0.86f, base * 0.48f, t->dim_r, t->dim_g,
                         t->dim_b, 1.0f);
        return;
    }

    /* Time-zone list (PS Vita style): city on the left, the offset that
     * applies right now on the right. */
    if (g.picking) {
        int vis = 8;
        int end = g.pick_top + vis;

        if (end > tz_count())
            end = tz_count();

        render_draw_text_bold("Time zone", (float)w * 0.12f, (float)h * 0.28f,
                              base * 0.75f, t->text_r, t->text_g, t->text_b,
                              1.0f);

        for (int i = g.pick_top; i < end; i++) {
            char city[32], line[64];
            float ry = (float)h * 0.36f + (float)(i - g.pick_top) * step;

            tz_city_label(tz_id(i), city, sizeof(city));
            tz_offset_label(tz_id(i), line, sizeof(line));

            if (i == g.pick_sel)
                render_draw_rect((float)w * 0.12f - step * 0.12f,
                                 ry - step * 0.22f, (float)w * 0.76f,
                                 step * 1.05f, t->focus_r, t->focus_g,
                                 t->focus_b, 0.22f);

            render_draw_text(city, (float)w * 0.12f, ry, scale,
                             t->text_r, t->text_g, t->text_b, 1.0f);
            render_draw_text(line,
                             (float)w * 0.12f + (float)w * 0.76f -
                                 render_text_width(line, scale),
                             ry, scale, t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }

        render_draw_text("A: Select   B: Cancel", (float)w * 0.12f,
                         (float)h * 0.86f, base * 0.48f, t->dim_r, t->dim_g,
                         t->dim_b, 1.0f);
        return;
    }

    render_draw_text(g.status, (float)w * 0.12f, y - step * 0.85f, scale,
                     g.synced ? t->accent_r : t->dim_r,
                     g.synced ? t->accent_g : t->dim_g,
                     g.synced ? t->accent_b : t->dim_b, 1.0f);

    draw_row(s, TIME_ROW_SYNC, "Sync now", g.busy ? "working..." : "", y, scale,
             base * 2.2f);

    {
        char city[32], off[16], value[64];

        tz_city_label(g.zone, city, sizeof(city));
        tz_offset_label(g.zone, off, sizeof(off));
        snprintf(value, sizeof(value), "%s  %s", city, off);
        draw_row(s, TIME_ROW_ZONE, "Time zone", value, y + step, scale,
                 base * 2.2f);
    }

    draw_row(s, TIME_ROW_MANUAL, "Set manually", "", y + step * 2.0f, scale,
             base * 2.2f);

    render_draw_text("The zone changes the displayed time only; the system clock stays UTC.",
                     (float)w * 0.12f, (float)h * 0.78f, base * 0.46f,
                     t->dim_r, t->dim_g, t->dim_b, 0.9f);
    render_draw_text("B: Back", (float)w * 0.12f, (float)h * 0.86f,
                     base * 0.48f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

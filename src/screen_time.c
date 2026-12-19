/**
 * screen_time.c — Date & Time (Sprint 47, ADR-0017)
 *
 * Reached from the System screen. init owns the clock; this screen
 * asks it for the status, requests a sync, and picks the display time zone
 * (Sprint 49 / ADR-0019) — the system clock always stays UTC. Manual set exists
 * for the case NTP cannot reach anything, e.s->time. a network that drops UDP/123,
 * and is entered in the selected zone's local time.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"
#include "settings.h"
#include "timezone.h"
#include "playos/playos_logging.h"
#include "json_util.h"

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
time_refresh(struct playos_shell *s)
{
    char buf[512];
    char age[32];
    long long last_sync;
    int pending = 0;

    s->time.source[0] = '\0';
    s->time.synced = 0;

#ifdef PLAYOS_TRUSTED_IPC
    if (playos_trusted_time_status(-1, buf, sizeof(buf)) != 0) {
        snprintf(s->time.status, sizeof(s->time.status), "Clock service unavailable");
        return;
    }
#else
    snprintf(s->time.status, sizeof(s->time.status), "Trusted IPC not built in");
    return;
#endif

    {
        int v = 0;
        (void)json_util_get_bool(buf, "synced", &v);
        s->time.synced = v;
        v = 0;
        (void)json_util_get_bool(buf, "pending", &v);
        pending = v;
    }
    (void)json_util_get_string(buf, "source", s->time.source, sizeof(s->time.source));
    last_sync = 0;
    (void)json_util_get_ll(buf, "last_sync", &last_sync);
    format_age((time_t)last_sync, age, sizeof(age));

    if (pending)
        snprintf(s->time.status, sizeof(s->time.status), "Syncing...");
    else if (s->time.synced)
        snprintf(s->time.status, sizeof(s->time.status), "Synced %s", age);
    else if (strcmp(s->time.source, "manual") == 0)
        snprintf(s->time.status, sizeof(s->time.status), "Set manually (not verified)");
    else if (strcmp(s->time.source, "floor") == 0)
        snprintf(s->time.status, sizeof(s->time.status), "Restored from last known time");
    else if (strcmp(s->time.source, "firmware") == 0)
        snprintf(s->time.status, sizeof(s->time.status), "Firmware time, not synced");
    else
        snprintf(s->time.status, sizeof(s->time.status), "Time not set");
}

/* ── Screen ───────────────────────────────────────────────────────────── */

void
screen_time_enter(struct playos_shell *s)
{
    s->time.sel = TIME_ROW_SYNC;
    s->time.busy = 0;
    s->time.polls = 0;
    s->time.editing = 0;
    s->time.picking = 0;
    snprintf(s->time.zone, sizeof(s->time.zone), "%s", settings_time_zone());
    time_refresh(s);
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
open_zone_list(struct playos_shell *s)
{
    s->time.picking = 1;
    s->time.pick_sel = zone_index(s->time.zone);
    s->time.pick_top = 0;
}

static void
choose_zone(struct playos_shell *s, int index)
{
    const char *id = tz_id(index);
    char msg[96];

    s->time.picking = 0;
    if (settings_set_time_zone(id) != 0) {
        shell_set_toast(s, "Could not save the time zone");
        return;
    }

    snprintf(s->time.zone, sizeof(s->time.zone), "%s", id);
    /* One TZ for the process, exactly as settings_apply does it. */
    setenv("TZ", s->time.zone, 1);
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
begin_manual_edit(struct playos_shell *s)
{
    time_t now = time(NULL);
    struct tm tm;

    /* Local fields: the editor reads and writes the selected zone's time. */
    if (!localtime_r(&now, &tm))
        memset(&tm, 0, sizeof(tm));
    s->time.edit = tm;
    s->time.editing = 1;
    s->time.field = EDIT_DAY;
}

static void
commit_manual_edit(struct playos_shell *s)
{
    struct tm tm = s->time.edit;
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
            s->time.editing = 0;
            time_refresh(s);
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

    if (s->time.busy && s->elapsed_time >= s->time.poll_next) {
        time_refresh(s);
        if (s->time.synced || --s->time.polls <= 0) {
            s->time.busy = 0;
            shell_set_toast(s, s->time.synced ? "Clock synced" : "Sync failed");
        } else {
            s->time.poll_next = s->elapsed_time + 0.5;
        }
    }

    if (s->time.editing) {
        int days_in_month;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->time.editing = 0;
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            commit_manual_edit(s);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) && s->time.field > 0)
            s->time.field--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) &&
            s->time.field < EDIT_FIELD_COUNT - 1)
            s->time.field++;

        days_in_month = 31;
        if (s->time.edit.tm_mon == 1)
            days_in_month = 29;
        else if (s->time.edit.tm_mon == 3 || s->time.edit.tm_mon == 5 ||
                 s->time.edit.tm_mon == 8 || s->time.edit.tm_mon == 10)
            days_in_month = 30;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
            shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            int step = shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ? 1 : -1;

            switch (s->time.field) {
            case EDIT_DAY:
                s->time.edit.tm_mday += step;
                if (s->time.edit.tm_mday < 1)
                    s->time.edit.tm_mday = days_in_month;
                if (s->time.edit.tm_mday > days_in_month)
                    s->time.edit.tm_mday = 1;
                break;
            case EDIT_MONTH:
                s->time.edit.tm_mon = (s->time.edit.tm_mon + step + 12) % 12;
                break;
            case EDIT_YEAR:
                s->time.edit.tm_year += step;
                if (s->time.edit.tm_year < 124) /* 2024 */
                    s->time.edit.tm_year = 124;
                if (s->time.edit.tm_year > 200)
                    s->time.edit.tm_year = 200;
                break;
            case EDIT_HOUR:
                s->time.edit.tm_hour = (s->time.edit.tm_hour + step + 24) % 24;
                break;
            case EDIT_MINUTE:
                s->time.edit.tm_min = (s->time.edit.tm_min + step + 60) % 60;
                break;
            default:
                break;
            }
        }
        return;
    }

    if (s->time.picking) {
        int vis = 8;

        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->time.picking = 0;
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            choose_zone(s, s->time.pick_sel);
            return;
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && s->time.pick_sel > 0)
            s->time.pick_sel--;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
            s->time.pick_sel < tz_count() - 1)
            s->time.pick_sel++;

        /* Keep the cursor inside the window the draw will show. */
        if (s->time.pick_sel < s->time.pick_top)
            s->time.pick_top = s->time.pick_sel;
        if (s->time.pick_sel >= s->time.pick_top + vis)
            s->time.pick_top = s->time.pick_sel - vis + 1;
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) && s->time.sel > 0)
        s->time.sel--;
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) &&
        s->time.sel < TIME_ROW_COUNT - 1)
        s->time.sel++;

    if (s->time.sel == TIME_ROW_ZONE &&
        shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        open_zone_list(s);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
        if (s->time.sel == TIME_ROW_SYNC) {
#ifdef PLAYOS_TRUSTED_IPC
            char buf[512];
            (void)playos_trusted_sync_clock(-1, 1, buf, sizeof(buf));
            time_refresh(s);
            /* The exchange takes seconds and init must not block on it, so
             * poll the status from the update loop instead of claiming a
             * result we do not have yet. */
            s->time.busy = 1;
            s->time.polls = 20;
            s->time.poll_next = s->elapsed_time + 0.5;
#else
            shell_set_toast(s, "Trusted IPC not available");
#endif
        } else if (s->time.sel == TIME_ROW_MANUAL) {
            begin_manual_edit(s);
        }
    }
}

/* ── Drawing ──────────────────────────────────────────────────────────── */

static void
draw_row(struct playos_shell *s, int row, const char *label, const char *value,
         float y, float scale, float row_h)
{
    const struct shell_theme *t = shell_theme_get();
    float x = (float)s->output_width * 0.12f;
    float w = (float)s->output_width * 0.76f;

    if (s->time.sel == row) {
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
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float body = ui_font_scale((float)h, UI_FONT_BODY_FRAC);
    float meta = ui_font_scale((float)h, UI_FONT_META_FRAC);
    float display = ui_font_scale((float)h, UI_FONT_DISPLAY_FRAC);
    float body_px = (float)render_font_size(body);
    float y = (float)h * 0.30f;
    float step = body_px * 1.55f;
    float scale = body;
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
    shell_background_draw(s);

    ui_header_draw(s, "Date & Time", "Clock status, time zone and manual set");
    ui_glass_panel((float)w * 0.08f, (float)h * 0.21f,
                   (float)w * 0.84f, (float)h * 0.69f,
                   (float)h * UI_CARD_RADIUS_FRAC, false, 0.72f);

    if (s->time.editing) {
        char day[8], mon[8], year[16], hour[8], minute[8];
        char line[64];

        snprintf(day, sizeof(day), "%02d", s->time.edit.tm_mday);
        snprintf(mon, sizeof(mon), "%s", k_months_short[s->time.edit.tm_mon % 12]);
        snprintf(year, sizeof(year), "%d", s->time.edit.tm_year + 1900);
        snprintf(hour, sizeof(hour), "%02d", s->time.edit.tm_hour);
        snprintf(minute, sizeof(minute), "%02d", s->time.edit.tm_min);
        snprintf(line, sizeof(line), "%s %s %s   %s:%s", day, mon, year, hour,
                 minute);

        {
            char city[32], title[64];

            tz_city_label(s->time.zone, city, sizeof(city));
            snprintf(title, sizeof(title), "Set date and time (%s)", city);
            render_draw_text(title, (float)w * 0.12f, y, scale,
                             t->dim_r, t->dim_g, t->dim_b, 1.0f);
        }
        render_draw_text_bold(line, (float)w * 0.12f, y + step, display,
                              t->text_r, t->text_g, t->text_b, 1.0f);
        snprintf(line, sizeof(line), "Editing: %s", k_fields[s->time.field]);
        render_draw_text(line, (float)w * 0.12f, y + step * 2.0f, scale,
                         t->accent_r, t->accent_g, t->accent_b, 1.0f);
        {
            struct ui_hint hints[4] = {
                { "D-PAD", "Change" }, { "L/R", "Field" },
                { "A", "Apply" }, { "B", "Cancel" }
            };
            ui_hint_bar_draw(s, hints, 4);
        }
        return;
    }

    /* Time-zone list (PS Vita style): city on the left, the offset that
     * applies right now on the right. */
    if (s->time.picking) {
        int vis = 8;
        int end = s->time.pick_top + vis;

        if (end > tz_count())
            end = tz_count();

        render_draw_text_bold("Time zone", (float)w * 0.13f,
                              (float)h * 0.26f,
                              ui_font_scale((float)h, UI_FONT_HEADER_FRAC),
                              t->text_r, t->text_g, t->text_b, 1.0f);

        for (int i = s->time.pick_top; i < end; i++) {
            char city[32], line[64];
            float ry = (float)h * 0.36f + (float)(i - s->time.pick_top) * step;

            tz_city_label(tz_id(i), city, sizeof(city));
            tz_offset_label(tz_id(i), line, sizeof(line));

            if (i == s->time.pick_sel)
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

        {
            struct ui_hint hints[3] = {
                { "A", "Select" }, { "B", "Cancel" }
            };
            ui_hint_bar_draw(s, hints, 2);
        }
        return;
    }

    render_draw_text(s->time.status, (float)w * 0.12f, y - step * 0.85f, scale,
                     s->time.synced ? t->accent_r : t->dim_r,
                     s->time.synced ? t->accent_g : t->dim_g,
                     s->time.synced ? t->accent_b : t->dim_b, 1.0f);

    draw_row(s, TIME_ROW_SYNC, "Sync now", s->time.busy ? "working..." : "", y, scale,
             body_px * 1.7f);

    {
        char city[32], off[16], value[64];

        tz_city_label(s->time.zone, city, sizeof(city));
        tz_offset_label(s->time.zone, off, sizeof(off));
        snprintf(value, sizeof(value), "%s  %s", city, off);
        draw_row(s, TIME_ROW_ZONE, "Time zone", value, y + step, scale,
                 body_px * 1.7f);
    }

    draw_row(s, TIME_ROW_MANUAL, "Set manually", "", y + step * 2.0f, scale,
             body_px * 1.7f);

    render_draw_text("The zone changes the displayed time only; the system clock stays UTC.",
                     (float)w * 0.12f, (float)h * 0.78f, meta,
                     t->dim_r, t->dim_g, t->dim_b, 0.9f);
    {
        struct ui_hint hints[3] = {
            { "A", "Select" }, { "B", "Back" }
        };
        ui_hint_bar_draw(s, hints, 2);
    }
}

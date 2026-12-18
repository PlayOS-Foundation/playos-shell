/**
 * main.c — PlayOS Shell entry point
 *
 * Owns shell state, controller input (direct evdev), lifecycle polling, and
 * the screen update/draw loop. Wayland/EGL surface management is delegated to
 * the Raylib 6.0 PlayOS platform backend
 * (external/raylib/src/platforms/rcore_playos.c).
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 199309L
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>

#include "raylib.h"

static int cmp_double_asc(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
#include "shell.h"
#include "playos-v1-client-protocol.h"
#include "playos/playos_system.h"
#include "playos/playos_logging.h"
#include "playos/playos_lifecycle.h"
#include "playos/playos_power.h"
#include "playos/playos_audio.h"
#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
/* S14.5-T4: minimal readers for event payloads. Until now the shell could only
 * see an event's type (playos_trusted_shell_poll discards the body), which is why
 * the update gauge had no number to show; the install stages need step, name,
 * percent and reason, so we read them out of the raw JSON. */
static int
json_int_field(const char *json, const char *key, int fallback)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    return p ? atoi(p + strlen(pat)) : fallback;
}

static long long
json_ll_field(const char *json, const char *key, long long fallback)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    return p ? strtoll(p + strlen(pat), NULL, 10) : fallback;
}

static void
json_str_field(const char *json, const char *key, char *out, size_t outsz)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    out[0] = '\0';
    const char *p = strstr(json, pat);
    if (!p)
        return;
    p += strlen(pat);
    const char *e = strchr(p, '"');
    if (!e)
        return;
    size_t n = (size_t)(e - p);
    if (n >= outsz)
        n = outsz - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

/* /data/updates/<version>.playosb -> <version> (S23.4 offline offer). */
static void
bundle_version_from_path(const char *path, char *out, size_t outsz)
{
    const char *base = strrchr(path, '/');
    size_t len;

    base = base ? base + 1 : path;
    len = strlen(base);
    if (len > 8 && strcmp(base + len - 8, ".playosb") == 0)
        len -= 8;
    if (len >= outsz)
        len = outsz - 1;
    memcpy(out, base, len);
    out[len] = '\0';
}


#endif

/* ── Global (for signal handler) ─────────────────────────────────────── */
static struct playos_shell *g_shell = NULL;

/* SIGUSR1 is a dev-only remote screenshot trigger (SSH: kill -USR1). */
static volatile sig_atomic_t g_screenshot_request = 0;

/* ── UI sounds (Sprint 8, polished in Sprint 32) ────────────────────────
 * Procedurally generated short tones; unavailable (and gracefully skipped)
 * when no audio device exists, e.g. under QEMU/CI. Each tone is enveloped to
 * avoid clicks and kept at a low peak so navigation stays unobtrusive. */
static Sound g_nav_sound     = { 0 };
static Sound g_confirm_sound = { 0 };
static Sound g_back_sound    = { 0 };
static Sound g_error_sound   = { 0 };
static bool  g_audio_ready   = false;

/* Newest capture preview (Sprint 32). Loaded on a successful capture and
 * unloaded when its toast window expires or on exit. */
static Texture2D g_shot_thumb = { 0 };
static bool      g_shot_thumb_loaded = false;

/* ADR-0007: audio has one foreground owner. A game owns the playback PCM while
 * it is foreground, so the shell must close its own device when a game starts —
 * otherwise the shell keeps hw:1,0 open for its UI tones and the game's ALSA
 * "default" (dmix) fails with "unable to open slave", leaving the game silent.
 * The shell re-acquires the device as soon as the game is gone. */
static bool   g_game_foreground  = false;
static double g_audio_next_retry = 0.0;

#define SHELL_TAU 6.283185307179586f

static Sound
shell_make_tone(float freq, float seconds, float peak)
{
    const int sample_rate = 44100;
    const int frames = (int)(sample_rate * seconds);
    const int edge = sample_rate / 500;   /* 2 ms attack/release */

    Wave wave = { 0 };
    wave.frameCount = (unsigned int)frames;
    wave.sampleRate = (unsigned int)sample_rate;
    wave.sampleSize = 16;
    wave.channels = 1;
    wave.data = MemAlloc((size_t)frames * sizeof(int16_t));
    if (!wave.data)
        return (Sound){ 0 };

    int16_t *samples = (int16_t *)wave.data;
    for (int i = 0; i < frames; i++) {
        const float t = (float)i / (float)sample_rate;
        float env = 1.0f;
        if (i < edge)
            env = (float)i / (float)edge;
        else if (i > frames - edge)
            env = (float)(frames - i) / (float)edge;
        if (env < 0.0f)
            env = 0.0f;
        samples[i] = (int16_t)(peak * env * sinf(SHELL_TAU * freq * t));
    }

    Sound sound = LoadSoundFromWave(wave);
    UnloadWave(wave);
    return sound;
}

void
shell_ui_tone_play(struct playos_shell *s, enum shell_ui_tone tone)
{
    if (!s || !s->ui_sounds || !g_audio_ready)
        return;

    Sound sound = (Sound){ 0 };
    switch (tone) {
    case SHELL_TONE_MOVE:    sound = g_nav_sound;     break;
    case SHELL_TONE_CONFIRM: sound = g_confirm_sound; break;
    case SHELL_TONE_BACK:    sound = g_back_sound;    break;
    case SHELL_TONE_ERROR:   sound = g_error_sound;   break;
    }

    if (IsSoundValid(sound))
        PlaySound(sound);
}

static void
shell_audio_init(void)
{
    /* Playback-device init is deferred to shell_audio_bootstrap(): the Ally's
     * Realtek ALC294 + CS35L41 card (card 1) registers a few seconds after
     * boot, after this one-shot init runs, so opening the device here would
     * reliably lose the race on a cold boot and leave UI sounds disabled for
     * the whole process lifetime. */
    g_audio_ready = false;
}

/* One-time audio bootstrap (Sprint 9 follow-up): the Ally's Realtek codec
 * powers up with the speaker pin muted and volume at minimum, and its card
 * registers a few seconds after boot. The overlay's first-frame bootstrap can
 * be skipped while it is hidden, so the shell (always foreground) retries here
 * every frame until the mixer is available and the defaults have been set.
 * playos_audio_set_*() itself is cheap while the mixer is not yet open
 * (2s cooldown), so calling this per frame is harmless. */
static bool g_audio_defaults_applied = false;

static void
shell_audio_apply_defaults(void)
{
    float vol;

    if (g_audio_defaults_applied)
        return;

    vol = g_shell ? (float)g_shell->audio_volume_percent / 100.0f : 0.70f;
    if (vol < 0.0f)
        vol = 0.0f;
    if (vol > 1.0f)
        vol = 1.0f;

    if (playos_audio_set_master_volume(vol) == 0 &&
        playos_audio_set_muted(0) == 0) {
        g_audio_defaults_applied = true;
        PLAYOS_LOG_I("shell", "audio defaults applied (volume=%.2f, unmuted)",
                     (double)vol);
    }
}

/* Per-frame playback-device bootstrap (see shell_audio_init()). Retry
 * InitAudioDevice() on a cooldown until the late-registering audio card
 * appears, then build the UI tones and play the startup chime. Repeated
 * InitAudioDevice() is safe: every failure path in raudio.c uninitializes the
 * half-built context/device and leaves isReady=false. */
static void
shell_audio_bootstrap(void)
{
    if (g_audio_ready)
        return;

    /* UI sounds disabled: do not hold the playback device at all. */
    if (g_shell && !g_shell->ui_sounds)
        return;

    /* A foreground game owns the playback device (ADR-0007); do not steal it
     * back until that game is gone. */
    if (g_game_foreground)
        return;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
    if (now < g_audio_next_retry)
        return;
    g_audio_next_retry = now + 1.0;   /* at most once per second */

    InitAudioDevice();
    g_audio_ready = IsAudioDeviceReady();
    if (!g_audio_ready) {
        static int warned = 0;
        if (!warned) {
            PLAYOS_LOG_W("shell", "audio device not ready yet — will retry");
            warned = 1;
        }
        return;
    }

    /* Low peaks (-16..-20 dBFS) keep navigation unobtrusive. */
    g_nav_sound     = shell_make_tone(880.0f,  0.045f, 3277.0f);
    g_confirm_sound = shell_make_tone(1320.0f, 0.090f, 4125.0f);
    g_back_sound    = shell_make_tone(660.0f,  0.055f, 3277.0f);
    g_error_sound   = shell_make_tone(220.0f,  0.140f, 5193.0f);

    if (IsSoundValid(g_confirm_sound))
        PlaySound(g_confirm_sound);   /* startup chime */

    PLAYOS_LOG_I("shell", "audio device ready — UI sounds enabled");
}

static void
shell_audio_shutdown(void)
{
    if (g_audio_ready) {
        if (IsSoundValid(g_nav_sound))
            UnloadSound(g_nav_sound);
        if (IsSoundValid(g_confirm_sound))
            UnloadSound(g_confirm_sound);
        if (IsSoundValid(g_back_sound))
            UnloadSound(g_back_sound);
        if (IsSoundValid(g_error_sound))
            UnloadSound(g_error_sound);

        CloseAudioDevice();
    }

    /* Safe to call repeatedly; afterwards the bootstrap re-acquires the device
     * (rebuilding the tones) as soon as it is allowed to. */
    g_nav_sound = (Sound){ 0 };
    g_confirm_sound = (Sound){ 0 };
    g_back_sound = (Sound){ 0 };
    g_error_sound = (Sound){ 0 };
    g_audio_ready = false;
    g_audio_next_retry = 0.0;
}

void
shell_ui_sounds_set_enabled(struct playos_shell *s, bool enabled)
{
    if (!s)
        return;
    s->ui_sounds = enabled;
    if (!enabled) {
        shell_audio_shutdown();
    } else {
        g_audio_next_retry = 0.0;   /* bootstrap on the next frame */
    }
}

/* Hand the playback PCM to a game that is about to render (ADR-0007). */
static void
shell_audio_release_for_game(void)
{
    if (!g_game_foreground)
        PLAYOS_LOG_I("shell", "audio: releasing playback device for the game");
    g_game_foreground = true;
    shell_audio_shutdown();
}

/* Take it back once the game has exited or crashed. */
static void
shell_audio_reacquire(void)
{
    if (g_game_foreground)
        PLAYOS_LOG_I("shell", "audio: game gone - re-acquiring playback device");
    g_game_foreground = false;
    g_audio_next_retry = 0.0;     /* re-open on the next frame */
}

/* ── Analog sticks/triggers (Sprint 12 responsiveness fix) ─────────────
 * Sticks and triggers are decoded directly from evdev in
 * shell_input_poll() (src/input.c), on the same fresh frame as the face
 * buttons. Reading them through Raylib here introduced a one-frame lag,
 * because Raylib refreshes its gamepad snapshot in EndDrawing() — after the
 * shell has already polled this frame. Keeping the whole shell on the
 * trusted evdev path also removes the 5%/10% deadzone split: evdev uses the
 * same fixed 5% deadzone as the platform API (see SHELL_STICK_DEADZONE in
 * src/input.c). */

/* ── Signal handler ──────────────────────────────────────────────────── */

static void
handle_signal(int sig)
{
    (void)sig;
    PLAYOS_LOG_I("shell", "received signal %d, exiting", sig);
    if (g_shell)
        g_shell->running = false;
}

static void
handle_screenshot_signal(int sig)
{
    (void)sig;
    g_screenshot_request = 1;
}

/* ── Power / thermal status bar (Sprint 9) ─────────────────────────────── */

static const char *
shell_perf_profile_name(int profile)
{
    switch (profile) {
    case PLAYOS_PERF_POWER_SAVE:  return "Power Save";
    case PLAYOS_PERF_PERFORMANCE: return "Performance";
    case PLAYOS_PERF_BALANCED:
    default:                      return "Balanced";
    }
}

static const char *
shell_thermal_state_name(int state)
{
    switch (state) {
    case PLAYOS_THERMAL_WARM:     return "Warm";
    case PLAYOS_THERMAL_HOT:      return "Hot";
    case PLAYOS_THERMAL_CRITICAL: return "Critical";
    case PLAYOS_THERMAL_NORMAL:
    default:                      return "Normal";
    }
}

static void
shell_status_refresh(struct playos_shell *s)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    if (s->power_info_valid) {
        double elapsed = (double)(now.tv_sec - s->last_status_refresh.tv_sec)
                       + (double)(now.tv_nsec - s->last_status_refresh.tv_nsec)
                         / 1e9;
        if (elapsed < 30.0)
            return;
    }

    if (playos_power_get_info(&s->power_info) == 0) {
        s->power_info_valid = true;
        s->last_status_refresh = now;
    }
}

static const char *const k_weekdays[7] =
    { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const k_months[12] =
    { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

/* Sprint 47: is the running clock only approximate (restored floor file or a
 * manual set)? Read from init's status file, throttled — the status bar is
 * redrawn far more often than this can change. */
static int
shell_clock_is_approximate(void)
{
    static long long last_check_ms = -60000;
    static int approximate = 0;
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        long long now_ms = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
        if (now_ms - last_check_ms < 60000)
            return approximate;
        last_check_ms = now_ms;
    }

    {
        char buf[400];
        FILE *f = fopen("/run/playos/time/status", "r");
        if (f) {
            size_t n = fread(buf, 1, sizeof(buf) - 1, f);
            fclose(f);
            buf[n] = '\0';
            /* Anything init has not verified is approximate — including a
             * plausible-looking firmware clock, which is exactly the case that
             * used to show 2025 on a 2026 device. A missing file (older init)
             * must not be trusted either. */
            approximate = strstr(buf, "\"synced\":true") == NULL;
        } else {
            approximate = 1;
        }
    }
    return approximate;
}

/* HH:MM plus a weekday/date, or 0 when the clock is not set (before 2024).
 *
 * The system clock is UTC (ADR-0017): the display offset is applied here, from
 * the settings store, rather than through TZ strings — POSIX offsets are
 * inverted and there is no tzdata in the image. */
static int
shell_clock_text(char *time_out, size_t time_sz,
                 char *stamp_out, size_t stamp_sz)
{
    time_t now = time(NULL);
    struct tm tm;

    /* Sprint 49: the zone is set once by settings_apply, so localtime_r gives
     * the civil time — including DST — with no arithmetic here. */
    if (!localtime_r(&now, &tm) || tm.tm_year + 1900 < 2024)
        return 0;

    snprintf(time_out, time_sz, "%s%02d:%02d",
             shell_clock_is_approximate() ? "~" : "", tm.tm_hour, tm.tm_min);
    snprintf(stamp_out, stamp_sz, "%s %d %s  %s",
             k_weekdays[tm.tm_wday % 7], tm.tm_mday,
             k_months[tm.tm_mon % 12], time_out);
    return 1;
}

/* Small battery glyph; returns the horizontal space it consumes. */
static float
shell_battery_glyph(float x, float y, float scale, int pct, int charging)
{
    float bw = scale * 9.0f;
    float bh = scale * 4.6f;
    Color outline = Fade(WHITE, 0.75f);

    DrawRectangleLinesEx((Rectangle){ x, y, bw, bh }, 1.0f, outline);
    DrawRectangle((int)(x + bw), (int)(y + bh * 0.25f),
                  (int)(scale * 1.4f), (int)(bh * 0.5f), outline);

    if (pct > 0) {
        Color fill = (pct <= 15) ? (Color){ 235, 80, 60, 255 }
                   : (pct <= 30) ? (Color){ 235, 190, 70, 255 }
                                 : (Color){ 90, 210, 120, 255 };
        DrawRectangle((int)(x + 1), (int)(y + 1),
                      (int)((bw - 2) * pct / 100.0f), (int)(bh - 2), fill);
    }

    if (charging) {
        float cx = x + bw * 0.45f;
        Color bolt = (Color){ 250, 230, 120, 255 };
        DrawTriangle((Vector2){ cx + scale * 1.8f, y + bh * 0.10f },
                     (Vector2){ cx - scale * 0.9f, y + bh * 0.55f },
                     (Vector2){ cx + scale * 0.7f, y + bh * 0.55f }, bolt);
        DrawTriangle((Vector2){ cx + scale * 1.8f, y + bh * 0.10f },
                     (Vector2){ cx + scale * 0.7f, y + bh * 0.55f },
                     (Vector2){ cx - scale * 0.2f, y + bh * 0.95f }, bolt);
    }

    return bw + scale * 3.0f;
}

static void
shell_status_bar_draw(struct playos_shell *s)
{
    if (s->status_bar_mode == SHELL_STATUS_BAR_OFF)
        return;

    const bool compact = (s->status_bar_mode == SHELL_STATUS_BAR_COMPACT);
    const bool valid = s->power_info_valid;
    int w = s->output_width;
    int h = s->output_height;
    float bar_h = (float)h * 0.06f;
    if (bar_h < 24.0f)
        bar_h = 24.0f;
    float scale = bar_h / 24.0f * s->dpi_scale + 0.5f;
    float y = (float)h - bar_h;
    float text_y = y + (bar_h - scale * 8.0f) * 0.5f;
    if (text_y < y)
        text_y = y + scale;
    float edge = (float)w * 0.03f;
    float gap = scale * 8.0f;

    render_draw_rect(0.0f, y, (float)w, bar_h, 0.0f, 0.0f, 0.0f, 0.55f);

    /* ── Left: battery glyph + text ── */
    int pct = valid ? s->power_info.battery_percent : -1;
    int charging = valid &&
        s->power_info.power_state == PLAYOS_POWER_STATE_CHARGING;
    float x = edge;

    x += shell_battery_glyph(x, y + (bar_h - scale * 4.6f) * 0.5f,
                             scale, pct, charging);

    char batt[64];
    if (pct >= 0)
        snprintf(batt, sizeof(batt), "%d%%", pct);
    else
        snprintf(batt, sizeof(batt), "--");
    render_draw_text(batt, x, text_y, scale, 0.85f, 0.85f, 0.9f, 1.0f);
    x += render_text_width(batt, scale) + gap;

    /* ── Right: thermal chip, then profile and Wi-Fi when they fit ── */
    const char *thermal = valid
        ? shell_thermal_state_name(s->power_info.thermal_state) : "Unknown";
    char thermal_text[64];
    snprintf(thermal_text, sizeof(thermal_text), "%s", thermal);

    float tr, tg, tb;
    if (!valid) {
        tr = tg = tb = 0.6f;
    } else if (s->power_info.thermal_state == PLAYOS_THERMAL_WARM) {
        tr = 1.00f; tg = 0.85f; tb = 0.30f;
    } else if (s->power_info.thermal_state == PLAYOS_THERMAL_HOT) {
        tr = 1.00f; tg = 0.55f; tb = 0.20f;
    } else if (s->power_info.thermal_state == PLAYOS_THERMAL_CRITICAL) {
        tr = 1.00f; tg = 0.25f; tb = 0.25f;
    } else {
        tr = 0.30f; tg = 0.85f; tb = 0.40f;
    }

    float thermal_w = render_text_width(thermal_text, scale);
    float right_x = (float)w - edge - thermal_w;
    render_draw_text(thermal_text, right_x, text_y, scale, tr, tg, tb, 1.0f);

    if (!compact) {
        const char *profile = valid
            ? shell_perf_profile_name(s->power_info.active_profile) : "--";
        char profile_text[80];
        snprintf(profile_text, sizeof(profile_text), "%s", profile);

        char user_text[80] = {0};
        if (s->profile_signed_in && s->profile_name[0])
            snprintf(user_text, sizeof(user_text), "%s", s->profile_name);

        const char *st = net_state();
        const char *ssid = net_ssid();
        char wifi[80] = {0};
        if (st && strcmp(st, "connected") == 0 && ssid && ssid[0])
            snprintf(wifi, sizeof(wifi), "%.40s", ssid);

        char time_text[16] = {0};
        char stamp[64] = {0};
        int have_clock = shell_clock_text(time_text, sizeof(time_text),
                                          stamp, sizeof(stamp));

        char temp[96] = {0};
        if (valid && s->power_info.cpu_temp_c >= 0 &&
            s->power_info.gpu_temp_c >= 0) {
            snprintf(temp, sizeof(temp), "CPU: %dC   GPU: %dC",
                     s->power_info.cpu_temp_c, s->power_info.gpu_temp_c);
        } else if (valid && s->power_info.cpu_temp_c >= 0) {
            snprintf(temp, sizeof(temp), "CPU: %dC",
                     s->power_info.cpu_temp_c);
        } else if (valid && s->power_info.gpu_temp_c >= 0) {
            snprintf(temp, sizeof(temp), "GPU: %dC",
                     s->power_info.gpu_temp_c);
        }

        /* Fit in the spec's drop order: date, clock, Wi-Fi, temperatures,
         * profile. Widths include their trailing gap. */
        float avail = right_x - x - gap;
        float w_stamp = have_clock ? render_text_width(stamp, scale) + gap : 0.0f;
        float w_time  = have_clock ? render_text_width(time_text, scale) + gap : 0.0f;
        float w_temp  = temp[0] ? render_text_width(temp, scale) + gap : 0.0f;
        float w_wifi  = wifi[0] ? render_text_width(wifi, scale) + gap : 0.0f;
        float w_prof  = render_text_width(profile_text, scale) + gap;
        float w_user  = user_text[0]
            ? render_text_width(user_text, scale) + gap + scale * 7.0f : 0.0f;

        int use_clock = have_clock;
        float w_clock = w_stamp;
        if (w_clock + w_temp + w_wifi + w_prof + w_user > avail) {
            w_clock = w_time;
            if (w_clock + w_temp + w_wifi + w_prof + w_user > avail) {
                use_clock = 0;
                w_clock = 0.0f;
            }
        }
        int use_wifi = wifi[0] != '\0';
        if (w_clock + w_temp + w_wifi + w_prof + w_user > avail)
            use_wifi = 0;
        int use_temp = temp[0] != '\0';
        if (w_clock + (use_wifi ? w_wifi : 0.0f) + w_temp + w_prof +
            w_user > avail)
            use_temp = 0;
        int use_prof = 1;
        if (w_clock + (use_wifi ? w_wifi : 0.0f) +
            (use_temp ? w_temp : 0.0f) + w_prof + w_user > avail)
            use_prof = 0;
        int use_user = user_text[0] != '\0';
        if (w_clock + (use_wifi ? w_wifi : 0.0f) +
            (use_temp ? w_temp : 0.0f) +
            (use_prof ? w_prof : 0.0f) + w_user > avail)
            use_user = 0;

        /* Draw right-to-left in the visual order: user, profile, Wi-Fi,
         * temps, clock. */
        float right = right_x;
        if (use_user) {
            float ur, ug, ub;
            shell_profile_color_rgb(s->profile_color, &ur, &ug, &ub);
            float chip = scale * 5.0f;
            float tx = right - render_text_width(user_text, scale);
            render_draw_rect(tx - chip - gap * 0.5f,
                             text_y + (scale * 8.0f - chip) * 0.5f,
                             chip, chip, ur, ug, ub, 1.0f);
            render_draw_text(user_text, tx, text_y, scale,
                             ur, ug, ub, 1.0f);
            right -= w_user;
        }
        if (use_prof) {
            render_draw_text(profile_text, right - render_text_width(profile_text, scale),
                             text_y, scale, 0.6f, 0.6f, 0.7f, 1.0f);
            right -= w_prof;
        }
        if (use_wifi) {
            render_draw_text(wifi, right - render_text_width(wifi, scale),
                             text_y, scale, 0.55f, 0.75f, 0.95f, 1.0f);
            right -= w_wifi;
        }
        if (use_temp) {
            render_draw_text(temp, right - render_text_width(temp, scale),
                             text_y, scale, 0.75f, 0.78f, 0.85f, 1.0f);
            right -= w_temp;
        }
        if (use_clock) {
            const char *show = (w_clock == w_stamp) ? stamp : time_text;
            render_draw_text(show, x, text_y, scale,
                             0.82f, 0.86f, 0.95f, 1.0f);
        }
    }
}

/* ── Screenshot capture (COMMAND reserved button) ─────────────────────────
 * Preferred path: capture the composited output through the compositor's
 * wlr-screencopy manager (screencopy.c) so the PNG contains a running game
 * and/or the pause overlay. Fallback: grab the shell's own surface, which is
 * only meaningful while the shell is the foreground client. */
static void
shell_take_screenshot(struct playos_shell *s)
{
    char dir[360];
    char path[440];
    struct timespec ts;

    if (shell_profile_subdir(s, "screenshots", dir, sizeof(dir)) != 0)
        snprintf(dir, sizeof(dir), "/data/screenshots");
    mkdir(dir, 0755);   /* best-effort; /data persists on USB */

    clock_gettime(CLOCK_REALTIME, &ts);
    snprintf(path, sizeof(path), "%s/playos-%ld.%03ld.png", dir,
             (long)ts.tv_sec, (long)(ts.tv_nsec / 1000000));

    if (shell_capture_output(path)) {
        s->screenshot_ok = true;
    } else if (!s->is_suspended) {
        Image img = LoadImageFromScreen();
        if (img.data != NULL) {
            s->screenshot_ok = ExportImage(img, path);
            UnloadImage(img);
        } else {
            s->screenshot_ok = false;
        }
    } else {
        s->screenshot_ok = false;
    }

    if (s->screenshot_ok) {
        if (g_shot_thumb_loaded) {
            UnloadTexture(g_shot_thumb);
            g_shot_thumb_loaded = false;
        }
        Image thumb = LoadImage(path);
        if (thumb.data != NULL) {
            if (thumb.width > 640) {
                int th = thumb.height * 640 / thumb.width;
                ImageResize(&thumb, 640, th > 0 ? th : 360);
            }
            g_shot_thumb = LoadTextureFromImage(thumb);
            g_shot_thumb_loaded = IsTextureValid(g_shot_thumb);
            UnloadImage(thumb);
        }
        shell_toast_push(s, "Screenshot saved", 3.0);
    } else {
        shell_toast_push(s, "Screenshot failed", 3.0);
    }

    s->screenshot_flash_until = s->elapsed_time + 3.0;
    PLAYOS_LOG_I("shell", "screenshot -> %s (ok=%d)", path,
                 (int)s->screenshot_ok);
}

void
shell_screenshot_setting_save(const struct playos_shell *s)
{
    settings_mark_dirty((struct playos_shell *)s);
}

/* ── Status bar preference (persisted on /data) ──────────────────────────
 * Defaults to ON; Appearance can hide the battery/temperature/profile bar
 * for a cleaner picture. */
const char *
shell_status_bar_mode_label(int mode)
{
    switch (mode) {
    case SHELL_STATUS_BAR_COMPACT: return "Compact";
    case SHELL_STATUS_BAR_OFF:     return "Off";
    case SHELL_STATUS_BAR_FULL:
    default:                       return "Full";
    }
}

void
shell_status_bar_setting_save(const struct playos_shell *s)
{
    settings_mark_dirty((struct playos_shell *)s);
}

/* ── Playtime (Sprint 33) ────────────────────────────────────────────────
 * The shell owns usage accounting: GameStarted arms a monotonic timer,
 * GameExited/Crashed adds the delta to /data/playtime/<id> ("total last").
 * Ids are validated before they are turned into a path. */

static int
playtime_id_ok(const char *id)
{
    if (!id || !id[0] || strlen(id) >= 128)
        return 0;
    for (const char *p = id; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '.' || *p == '_' ||
              *p == '-'))
            return 0;
    }
    return 1;
}

static void
playtime_path(const char *id, char *out, size_t out_sz)
{
    snprintf(out, out_sz, "/data/playtime/%s", id);
}

void
shell_playtime_get(const char *id, long *total_seconds, long *last_epoch)
{
    *total_seconds = 0;
    *last_epoch = 0;
    if (!playtime_id_ok(id))
        return;

    char path[256];
    playtime_path(id, path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    long total = 0, last = 0;
    if (fscanf(f, "%ld %ld", &total, &last) >= 1)
        *total_seconds = total;
    if (last > 0)
        *last_epoch = last;
    fclose(f);
}

static void
playtime_write(const char *id, long total_seconds, long last_epoch)
{
    if (!playtime_id_ok(id))
        return;

    mkdir("/data/playtime", 0755);
    char path[256], tmp[272];
    playtime_path(id, path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    FILE *f = fopen(tmp, "w");
    if (!f) {
        PLAYOS_LOG_W("shell", "playtime: cannot write %s", tmp);
        return;
    }
    fprintf(f, "%ld %ld\n", total_seconds, last_epoch);
    if (fclose(f) != 0 || rename(tmp, path) != 0)
        PLAYOS_LOG_W("shell", "playtime: save failed for %s", id);
}

void
shell_playtime_format_played(long seconds, char *out, size_t out_sz)
{
    if (seconds <= 0)
        snprintf(out, out_sz, "Not played");
    else if (seconds < 60)
        snprintf(out, out_sz, "Less than a minute");
    else if (seconds < 3600)
        snprintf(out, out_sz, "%ldm", seconds / 60);
    else if (seconds < 86400)
        snprintf(out, out_sz, "%ldh %02ldm",
                 seconds / 3600, (seconds % 3600) / 60);
    else
        snprintf(out, out_sz, "%ldd %ldh",
                 seconds / 86400, (seconds % 86400) / 3600);
}

void
shell_playtime_format_last(long last_epoch, char *out, size_t out_sz)
{
    if (last_epoch <= 0) {
        snprintf(out, out_sz, "Never");
        return;
    }
    long delta = (long)time(NULL) - last_epoch;
    if (delta < 0) delta = 0;
    if (delta < 60)
        snprintf(out, out_sz, "Just now");
    else if (delta < 3600)
        snprintf(out, out_sz, "%ldm ago", delta / 60);
    else if (delta < 86400)
        snprintf(out, out_sz, "%ldh ago", delta / 3600);
    else
        snprintf(out, out_sz, "%ldd ago", delta / 86400);
}

static void
playtime_start(struct playos_shell *s, const char *id)
{
    if (!playtime_id_ok(id))
        return;
    snprintf(s->game_started_id, sizeof(s->game_started_id), "%s", id);
    s->game_started_at = s->elapsed_time;
    PLAYOS_LOG_I("shell", "playtime: start %s", id);
}

static void
playtime_stop(struct playos_shell *s, const char *id)
{
    if (!s->game_started_id[0])
        return;
    if (id && id[0] && strcmp(id, s->game_started_id) != 0)
        return;

    double delta = s->elapsed_time - s->game_started_at;
    if (delta < 0)
        delta = 0;
    if (delta > 24.0 * 3600.0)
        delta = 24.0 * 3600.0;

    long total = 0, last = 0;
    shell_playtime_get(s->game_started_id, &total, &last);
    total += (long)delta;
    playtime_write(s->game_started_id, total, (long)time(NULL));
    PLAYOS_LOG_I("shell", "playtime: %s += %lds (total %lds)",
                 s->game_started_id, (long)delta, total);
    s->game_started_id[0] = '\0';
}

void
shell_reduce_motion_setting_save(const struct playos_shell *s)
{
    settings_mark_dirty((struct playos_shell *)s);
}

void
shell_ui_sounds_setting_save(const struct playos_shell *s)
{
    settings_mark_dirty((struct playos_shell *)s);
}

/* ── Transient toast + boot-slot reader (Sprint 11) ──────────────────────
 * A generic short-lived message bar, plus a best-effort reader for
 * /EFI/playos/boot.json so the Settings screen can show the active A/B slot
 * and the shell can learn which slot/version a pending update targets. */

void
shell_toast_push(struct playos_shell *s, const char *msg, double seconds)
{
    if (!s || !msg)
        return;
    snprintf(s->toast_msg, sizeof(s->toast_msg), "%s", msg);
    s->toast_until = s->elapsed_time + seconds;
}

void
shell_set_toast(struct playos_shell *s, const char *msg)
{
    shell_toast_push(s, msg, 4.0);
}

static void
shell_toast_draw(struct playos_shell *s)
{
    if (!s->toast_msg[0])
        return;

    float scale = (float)s->output_height / 240.0f * s->dpi_scale * 0.7f;
    float w = render_text_width(s->toast_msg, scale);
    float x = ((float)s->output_width - w) * 0.5f;
    /* Top-centre, clear of the screen heading at 0.12h and the wordmark. */
    float y = (float)s->output_height * 0.035f;

    render_draw_rect(x - scale * 2.0f, y - scale, w + scale * 4.0f,
                     scale * 9.0f, 0.0f, 0.0f, 0.0f, 0.75f);
    render_draw_text(s->toast_msg, x, y, scale, 1.0f, 1.0f, 1.0f, 1.0f);
}

void
shell_draw_empty_state(struct playos_shell *s, const char *title,
                       const char *detail, const char *hint)
{
    if (!s || s->output_width <= 0 || s->output_height <= 0)
        return;

    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float base = h / 240.0f * s->dpi_scale;

    if (title && title[0]) {
        float sc = base * 0.78f;
        render_draw_text_bold(title,
                              (w - render_text_width_bold(title, sc)) * 0.5f,
                              h * 0.42f, sc, 0.85f, 0.88f, 0.95f, 1.0f);
    }
    if (detail && detail[0]) {
        float sc = base * 0.50f;
        render_draw_text(detail, (w - render_text_width(detail, sc)) * 0.5f,
                         h * 0.50f, sc, 0.55f, 0.58f, 0.66f, 1.0f);
    }
    if (hint && hint[0]) {
        float sc = base * 0.42f;
        render_draw_text(hint, (w - render_text_width(hint, sc)) * 0.5f,
                         h * 0.58f, sc, 0.45f, 0.48f, 0.55f, 1.0f);
    }
}

static void
shell_screenshot_thumb_draw(struct playos_shell *s)
{
    if (!g_shot_thumb_loaded || s->output_height <= 0)
        return;

    float bar_h = s->status_bar_mode != SHELL_STATUS_BAR_OFF
                      ? (float)s->output_height * 0.06f : 0.0f;
    float hh = (float)s->output_height * 0.18f;
    float ww = hh * (float)g_shot_thumb.width / (float)g_shot_thumb.height;
    float margin = (float)s->output_height * 0.03f;
    float x = (float)s->output_width - ww - margin;
    float y = (float)s->output_height - bar_h - margin - hh;

    DrawRectangle((int)(x - 2.0f), (int)(y - 2.0f),
                  (int)ww + 4, (int)hh + 4, Fade(BLACK, 0.55f));
    DrawTexturePro(g_shot_thumb,
                   (Rectangle){ 0.0f, 0.0f,
                                (float)g_shot_thumb.width,
                                (float)g_shot_thumb.height },
                   (Rectangle){ x, y, ww, hh },
                   (Vector2){ 0.0f, 0.0f }, 0.0f, WHITE);
    DrawRectangleLinesEx((Rectangle){ x - 2.0f, y - 2.0f,
                                      ww + 4.0f, hh + 4.0f },
                         2.0f, Fade(WHITE, 0.65f));
}

/* Minimal hand-rolled JSON string extractor — mirrors playos-init's
 * boot_slot.c so the shell stays dependency-free. */
static void
shell_parse_boot_json_string(const char *json, const char *key,
                             char *out, size_t outsz)
{
    if (!json || !key || !out || outsz == 0)
        return;
    out[0] = '\0';

    char needle[64];
    int n = snprintf(needle, sizeof(needle), "\"%s\"", key);
    if (n < 0 || (size_t)n >= sizeof(needle))
        return;

    const char *p = strstr(json, needle);
    if (!p)
        return;
    p = strchr(p, ':');
    if (!p)
        return;
    p = strchr(p + 1, '"');
    if (!p)
        return;
    p++;

    const char *end = strchr(p, '"');
    if (!end)
        return;

    size_t len = (size_t)(end - p);
    if (len >= outsz)
        len = outsz - 1;
    memcpy(out, p, len);
    out[len] = '\0';
}

void
shell_refresh_boot_slot(struct playos_shell *s)
{
    if (!s)
        return;

    snprintf(s->boot_slot, sizeof(s->boot_slot), "unknown");
    snprintf(s->boot_slot_health, sizeof(s->boot_slot_health), "unknown");
    snprintf(s->boot_slot_version, sizeof(s->boot_slot_version), "unknown");

    FILE *f = fopen("/EFI/playos/boot.json", "rb");
    if (!f)
        return;

    char buf[2048];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0)
        return;
    buf[n] = '\0';

    char active[16];
    shell_parse_boot_json_string(buf, "active_slot", active, sizeof(active));
    if (active[0] != 'a' && active[0] != 'b')
        return;
    snprintf(s->boot_slot, sizeof(s->boot_slot), "%s", active);

    /* Extract the active slot's { ... } object and read health + version. */
    const char *slot_name = (active[0] == 'b') ? "slot_b" : "slot_a";
    char slot_needle[64];
    snprintf(slot_needle, sizeof(slot_needle), "\"%s\"", slot_name);

    const char *p = strstr(buf, slot_needle);
    if (!p)
        return;
    p = strchr(p, '{');
    if (!p)
        return;

    const char *end = p;
    int depth = 0;
    while (*end) {
        if (*end == '{')
            depth++;
        else if (*end == '}') {
            depth--;
            if (depth == 0)
                break;
        }
        end++;
    }
    if (depth != 0 || *end != '}')
        return;

    size_t len = (size_t)(end - p) + 1;
    if (len >= 256)
        return;
    char slot_buf[256];
    memcpy(slot_buf, p, len);
    slot_buf[len] = '\0';

    shell_parse_boot_json_string(slot_buf, "health",
                                 s->boot_slot_health,
                                 sizeof(s->boot_slot_health));
    shell_parse_boot_json_string(slot_buf, "version",
                                 s->boot_slot_version,
                                 sizeof(s->boot_slot_version));
}

/* ── Screen navigation helpers ───────────────────────────────────────── */

void
shell_switch_screen(struct playos_shell *s, enum playos_screen screen)
{
    s->previous_screen = s->current_screen;
    s->current_screen = screen;

    switch (screen) {
    case SCREEN_HOME:        screen_home_enter(s);        break;
    case SCREEN_GAME_DETAIL: screen_game_detail_enter(s); break;
    case SCREEN_SETTINGS:    screen_settings_enter(s);    break;
    case SCREEN_ABOUT:       screen_about_enter(s);       break;
    case SCREEN_TIME:        screen_time_enter(s);        break;
    case SCREEN_GALLERY:     screen_gallery_enter(s);     break;
    case SCREEN_RECOVERY:    screen_recovery_enter(s);    break;
    case SCREEN_INSTALLER:   screen_installer_enter(s);   break;
    case SCREEN_USERS:       screen_users_enter(s);       break;
    }
}

/* Case-insensitive substring check for the DPI detection below. Only the
 * lowercase needles we pass are used, so matching the uppercase counterpart
 * is sufficient. */
static int
shell_str_contains_nocase(const char *haystack, const char *needle)
{
    if (!haystack || !needle)
        return 0;

    size_t nlen = strlen(needle);
    if (nlen == 0)
        return 1;

    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            char c = p[i];
            char n = needle[i];
            if (c != n && c != n - ('a' - 'A'))
                break;
            i++;
        }
        if (i == nlen)
            return 1;
    }

    return 0;
}

/* Detect a coarse UI scale from the device model. The custom Wayland backend
 * cannot report physical monitor size, so we special-case the ROG Ally's
 * 7" 1080p (~314 PPI) panel: without a DPI correction every screen's
 * height-derived text scale is physically tiny. */
static float
shell_detect_dpi_scale(void)
{
    const char *model = playos_system_device_model();
    if (!model || !model[0])
        return 1.0f;

    if (shell_str_contains_nocase(model, "rog") ||
        shell_str_contains_nocase(model, "ally"))
        return 2.0f;

    return 1.0f;
}

/* Dev-only: start on a named screen so a screenshot run can cover panels
 * without controller input. Set PLAYOS_DEBUG_SCREEN, or write the name to
 * /data/config/shell-debug-screen (absent on production units).
 * Values: home, settings, display, audio, power, input, appearance,
 *         network, system, recovery, installer. */
static void
shell_debug_screen_override(struct playos_shell *s)
{
    const char *wanted = getenv("PLAYOS_DEBUG_SCREEN");
    char value[32];
    value[0] = '\0';

    if (!wanted || !wanted[0]) {
        FILE *f = fopen("/data/config/shell-debug-screen", "r");
        if (!f)
            return;
        if (!fgets(value, sizeof(value), f)) {
            fclose(f);
            return;
        }
        fclose(f);
        size_t n = strlen(value);
        while (n > 0 && (value[n - 1] == '\n' || value[n - 1] == '\r'))
            value[--n] = '\0';
        wanted = value;
    }
    if (!wanted || !wanted[0])
        return;

    if (strcmp(wanted, "home") == 0) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
    if (strcmp(wanted, "users") == 0) {
        s->users_from_switch = 0;
        shell_switch_screen(s, SCREEN_USERS);
        return;
    }

    if (strcmp(wanted, "network") == 0 ||
        strcmp(wanted, "system") == 0) {
        /* Enter HOME first: screen_home_enter() calls media_bar_enter(-1),
         * which resets an uninitialised Media Bar to the Games column.
         * Selecting the category afterwards keeps the debug screen. */
        shell_switch_screen(s, SCREEN_HOME);
        media_bar_enter(s, (strcmp(wanted, "network") == 0)
                            ? MEDIA_BAR_NETWORK : MEDIA_BAR_SYSTEM);
    } else if (strcmp(wanted, "recovery") == 0) {
        s->recovery_mode = 1;
        shell_switch_screen(s, SCREEN_RECOVERY);
    } else if (strcmp(wanted, "installer") == 0) {
        shell_switch_screen(s, SCREEN_INSTALLER);
    } else if (strcmp(wanted, "about") == 0) {
        shell_switch_screen(s, SCREEN_ABOUT);
    } else if (strcmp(wanted, "gallery") == 0) {
        shell_switch_screen(s, SCREEN_GALLERY);
    } else if (strcmp(wanted, "detail") == 0 ||
               strcmp(wanted, "game_detail") == 0) {
        screen_library_load(s, false);
        s->selected_game_index = 0;
        shell_switch_screen(s, SCREEN_GAME_DETAIL);
    } else if (strcmp(wanted, "games_search") == 0 ||
               strcmp(wanted, "games_nomatch") == 0) {
        screen_library_load(s, false);
        snprintf(s->library.filter, sizeof(s->library.filter), "%s",
                 strcmp(wanted, "games_search") == 0 ? "aud" : "zzzz");
        s->library_filter_on = 1;
        library_view_rebuild(s);
        shell_switch_screen(s, SCREEN_HOME);
    } else if (strcmp(wanted, "installer_confirm") == 0) {
        shell_switch_screen(s, SCREEN_INSTALLER);
        s->installer_count = 1;
        s->installer_cursor = 0;
        snprintf(s->installer_path[0], sizeof(s->installer_path[0]),
                 "/dev/nvme0n1");
        snprintf(s->installer_label[0], sizeof(s->installer_label[0]),
                 "Test internal disk");
        s->installer_confirm = true;
        s->installer_hold_start = 0.0;
    } else if (strcmp(wanted, "recovery_logs") == 0) {
        s->recovery_mode = 1;
        shell_switch_screen(s, SCREEN_RECOVERY);
        recovery_log_load(s);
        s->recovery_log_view = 1;
    } else if (strcmp(wanted, "recovery_confirm") == 0) {
        s->recovery_mode = 1;
        shell_switch_screen(s, SCREEN_RECOVERY);
        s->recovery_confirm = 1;
        s->recovery_hold_item = 0;
        s->recovery_hold_start = 0.0;
    } else {
        int tab = SHELL_TAB_DISPLAY;
        if (strcmp(wanted, "audio") == 0)           tab = SHELL_TAB_AUDIO;
        else if (strcmp(wanted, "power") == 0)      tab = SHELL_TAB_POWER;
        else if (strcmp(wanted, "input") == 0)      tab = SHELL_TAB_INPUT;
        else if (strcmp(wanted, "appearance") == 0) tab = SHELL_TAB_APPEARANCE;
        s->settings_pending_tab = tab;
        shell_switch_screen(s, SCREEN_SETTINGS);
    }

    PLAYOS_LOG_I("shell", "debug screen override: %s", wanted);
}

/* ── Main ────────────────────────────────────────────────────────────── */

int
main(int argc, char *argv[])
{
    (void)argc; (void)argv;

    struct playos_shell shell_state;
    memset(&shell_state, 0, sizeof(shell_state));
    struct playos_shell *s = &shell_state;
    s->settings_pending_tab = -1;
    shell_update_flow_init(&s->update_flow);
    g_shell = s;

    clock_gettime(CLOCK_MONOTONIC, &s->start_time);
    s->running = true;
    s->current_screen = SCREEN_HOME;
    if (getenv("PLAYOS_RECOVERY")) {
        s->recovery_mode = 1;
        s->current_screen = SCREEN_RECOVERY;
        screen_recovery_enter(s);
    }

    /* S37: one versioned store, loaded before the first screen switch. */
    settings_init("/data/config");
    settings_load(s);

    s->output_width = 1920;
    s->output_height = 1080;
    s->dpi_scale = shell_detect_dpi_scale();
    s->evdev_fd = -1;
    s->reserved_fd_count = 0;

    /* Persistent async-event listener (Sprint 7). Opened by
     * playos_trusted_register_shell() once trusted IPC is up; polled in
     * the main loop for GameStarted/GameExited/GameCrashed events. */
#ifdef PLAYOS_TRUSTED_IPC
    int shell_listener_fd = -1;
#endif

    /* ── Banner ── */
    PLAYOS_LOG_I("shell", "PlayOS Shell v0.1.0 starting");
    PLAYOS_LOG_I("shell", "Raylib %s via rcore_playos.c backend", RAYLIB_VERSION);
    PLAYOS_LOG_I("shell", "Device: %s", playos_system_device_model());
    PLAYOS_LOG_I("shell", "OS: %s", playos_system_os_version());
    PLAYOS_LOG_I("shell", "CPU: %s", playos_system_cpu_description());

    /* ── Input (evdev, trusted) ── */
    if (shell_input_init(s) != 0) {
        PLAYOS_LOG_W("shell", "no gamepad found — continuing without input");
    }

    /* ── Initialize the Raylib window/backend ──
     * The custom backend (rcore_playos.c) connects to Wayland, creates the
     * fullscreen xdg_toplevel + wl_egl_window, and makes an EGL/GLES2
     * context current. */
    InitWindow(s->output_width, s->output_height, "PlayOS Shell");
    if (!IsWindowReady()) {
        PLAYOS_LOG_E("shell", "failed to initialize raylib window/backend");
        return EXIT_FAILURE;
    }

    /* Adopt the compositor-assigned (fullscreen) size. */
    s->output_width = GetScreenWidth();
    s->output_height = GetScreenHeight();
    s->configured = true;
    PLAYOS_LOG_I("shell", "window ready: %dx%d",
                 s->output_width, s->output_height);

    /* Cap the render loop at 60 FPS. raylib's EndDrawing() already performs
     * the frame-time wait via CORE.Time.target, so this gives the shell a
     * stable, consistent cadence instead of spinning unthrottled. */
    SetTargetFPS(60);

    /* ── UI font (Sprint 9) ── */
    render_font_init();

    /* ── UI sounds (Sprint 8) ── */
    shell_audio_init();

    /* ── Register as trusted shell ── */
    struct playos_manager_v1 *mgr = platform_get_playos_manager();
    if (mgr) {
        playos_manager_v1_register_shell(mgr);
        PLAYOS_LOG_I("shell", "registered as trusted shell");

        /* Notify init that the shell is ready (Sprint 5).
         * QueryStatus opens its own connection (connect→send→recv→close);
         * do NOT pre-open a second connection via playos_trusted_connect()
         * — the single-connection IPC server would block reading the unused
         * fd and never serve the real request, deadlocking the shell. */
#ifdef PLAYOS_TRUSTED_IPC
        {
            char status_buf[256];
            if (playos_trusted_query_status(-1, status_buf,
                                            sizeof(status_buf)) == 0) {
                PLAYOS_LOG_I("shell", "shell ready notification sent");
            } else {
                PLAYOS_LOG_W("shell", "shell ready notification failed");
            }
        }

        /* Register a PERSISTENT listener so playos-init can stream
         * GameStarted/GameExited/GameCrashed events to us (S7-T7). */
        shell_listener_fd = playos_trusted_register_shell();
        if (shell_listener_fd >= 0)
            PLAYOS_LOG_I("shell", "async event listener registered (fd %d)",
                         shell_listener_fd);
        else
            PLAYOS_LOG_W("shell", "failed to register async event listener");
#endif
    } else {
        PLAYOS_LOG_W("shell", "playos_manager_v1 not available — "
                     "running without trusted status");
    }

    /* ── Enter initial screen (user picker, or recovery when requested) ── */
    if (s->recovery_mode) {
        shell_switch_screen(s, SCREEN_RECOVERY);
    } else {
        s->users_from_switch = 0;
        shell_switch_screen(s, SCREEN_USERS);
    }

    shell_debug_screen_override(s);

    /* ── Signal handlers ── */
    signal(SIGTERM, handle_signal);
    signal(SIGINT,  handle_signal);
    signal(SIGUSR1, handle_screenshot_signal);

    PLAYOS_LOG_I("shell", "entering main loop");

    /* ── Main loop ── */
    int    frame_count = 0;
    double frame_samples[600];
    int    frame_sample_n = 0;
    struct timespec last_fps_time = s->start_time;

    while (s->running && !WindowShouldClose()) {
        struct timespec frame_start;
        clock_gettime(CLOCK_MONOTONIC, &frame_start);

        /* Input — direct evdev, buttons AND analog axes decoded in
         * shell_input_poll() on one fresh frame (no Raylib one-frame lag). */
        shell_input_poll(s);

        /* Reserved-button gestures (Sprint 14).
         *
         *   COMMAND (Command Center):  tap = screenshot, in game or on the UI
         *   ARMOURY CRATE (SYSTEM):    tap = in-game menu (pause overlay)
         *
         * Two buttons rather than tap-vs-hold on one, because the Ally's
         * Command Center and Armoury Crate buttons are momentary "taps":
         * hid-asus emits KEY_F16 / KEY_PROG1 press+release within the same poll
         * (verified on hardware), so no sustained state exists and a hold
         * gesture is impossible to detect. shell_input_button_pressed() is
         * edge-based and also catches a press+release landing inside one poll.
         *
         * Captures run regardless of is_suspended: wlr-screencopy does not need
         * the shell surface to be visible, so this works mid-game. */
        {
            if (s->screenshot_enabled &&
                s->elapsed_time >= s->screenshot_debounce_until &&
                shell_input_button_pressed(s, PLAYOS_BUTTON_QUICK_MENU)) {
                PLAYOS_LOG_I("shell", "screenshot requested (COMMAND)");
                s->screenshot_debounce_until = s->elapsed_time + 0.4;
                s->screenshot_pending = true;
            }

            /* No game -> nothing to overlay; the shell UI is already visible. */
            if (s->game_running &&
                shell_input_button_pressed(s, PLAYOS_BUTTON_SYSTEM)) {
                PLAYOS_LOG_I("shell", "ARMOURY CRATE tap - showing overlay");
                if (playos_trusted_show_overlay(-1) != 0)
                    PLAYOS_LOG_W("shell", "ShowOverlay failed");
            }

            if (g_screenshot_request) {
                g_screenshot_request = 0;
                PLAYOS_LOG_I("shell", "screenshot requested (SIGUSR1)");
                s->screenshot_pending = true;
            }

            if (s->screenshot_pending) {
                shell_take_screenshot(s);
                s->screenshot_pending = false;
            }
        }

        /* Audio bootstrap: (1) open the playback device once the late-
         * registering card appears, (2) apply unmute + default volume once the
         * mixer is available. */
        shell_audio_bootstrap();
        shell_audio_apply_defaults();
        settings_flush(s);

        /* UI sounds: confirm on A, back on B, move on d-pad / shoulders. */
        if (!s->is_suspended) {
            if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST))
                shell_ui_tone_play(s, SHELL_TONE_BACK);
            else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP) ||
                     shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN) ||
                     shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_LEFT) ||
                     shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_RIGHT) ||
                     shell_input_button_pressed(s, PLAYOS_BUTTON_L1) ||
                     shell_input_button_pressed(s, PLAYOS_BUTTON_R1))
                shell_ui_tone_play(s, SHELL_TONE_MOVE);
        }

        /* Lifecycle events from playos-init */
        {
            PlayOSLifecycleEvent ev;
            int ret = playos_lifecycle_poll(&ev);
            if (ret == 1) {
                if (ev == PLAYOS_LIFECYCLE_TERMINATE) {
                    PLAYOS_LOG_I("shell", "lifecycle: terminate received");
                    s->running = false;
                    break;
                } else if (ev == PLAYOS_LIFECYCLE_BACKGROUND ||
                           ev == PLAYOS_LIFECYCLE_SUSPEND) {
                    PLAYOS_LOG_I("shell", "lifecycle: suspend/background (%d)", ev);
                    s->is_suspended = true;
                } else if (ev == PLAYOS_LIFECYCLE_FOREGROUND ||
                           ev == PLAYOS_LIFECYCLE_RESUME) {
                    PLAYOS_LOG_I("shell", "lifecycle: resume/foreground (%d)", ev);
                    s->is_suspended = false;
                }
            }
        }

#ifdef PLAYOS_TRUSTED_IPC
        /* Async game events streamed by playos-init (S7-T7). */
        if (shell_listener_fd >= 0) {
            char ev_type[64] = {0};
            char ev_json[512] = {0};
            int r = playos_trusted_shell_poll_json(shell_listener_fd, ev_type,
                                                   sizeof(ev_type),
                                                   ev_json, sizeof(ev_json));
            if (r == 1) {
                if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_GAME_CRASHED) == 0) {
                    PLAYOS_LOG_W("shell", "async: game crashed");
                    char gid[128] = {0};
                    json_str_field(ev_json, "game_id", gid, sizeof(gid));
                    playtime_stop(s, gid);
                    s->session_game_id[0] = '\0';
                    s->is_suspended = false;
                    s->game_running = false;
                    /* Even a crash must hand the playback device back. */
                    shell_audio_reacquire();
                } else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_GAME_EXITED) == 0) {
                    PLAYOS_LOG_I("shell", "async: game exited");
                    char gid[128] = {0};
                    json_str_field(ev_json, "game_id", gid, sizeof(gid));
                    playtime_stop(s, gid);
                    s->session_game_id[0] = '\0';
                    s->is_suspended = false;
                    s->game_running = false;
                    shell_audio_reacquire();
                } else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_GAME_STARTED) == 0) {
                    PLAYOS_LOG_I("shell", "async: game started");
                    char gid[128] = {0};
                    json_str_field(ev_json, "game_id", gid, sizeof(gid));
                    if (!gid[0])
                        snprintf(gid, sizeof(gid), "%s", s->session_game_id);
                    playtime_start(s, gid);
                    if (gid[0])
                        snprintf(s->session_game_id,
                                 sizeof(s->session_game_id), "%s", gid);
                    s->game_running = true;
                    /* A foreground game occludes the shell surface. Suspend
                     * drawing so the main loop keeps polling evdev at full
                     * cadence instead of blocking on Wayland frame callbacks
                     * for an invisible window (the cause of in-game volume
                     * keys not being drained until the game exits). */
                    s->is_suspended = true;
                    /* The game owns the playback PCM from here (ADR-0007). */
                    shell_audio_release_for_game();
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_COMPOSITOR_STATE_CHANGED) == 0)
                    PLAYOS_LOG_I("shell", "async: compositor state changed");
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_THERMAL_STATE_CHANGED) == 0) {
                    PLAYOS_LOG_I("shell", "async: thermal state changed");
                    s->last_status_refresh.tv_sec = 0;
                    s->last_status_refresh.tv_nsec = 0;
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_PERF_PROFILE_CHANGED) == 0) {
                    PLAYOS_LOG_I("shell", "async: performance profile changed");
                    s->power_info.active_profile =
                        (PlayOSPerfProfile)json_int_field(
                            ev_json, "profile", s->power_info.active_profile);
                    s->power_info_valid = true;
                    s->last_status_refresh.tv_sec = 0;
                    s->last_status_refresh.tv_nsec = 0;
                    settings_mark_dirty(s);
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_INSTALL_PROGRESS) == 0) {
                    /* S14.5-T4: the worker's progress, relayed by init. */
                    s->install_stage_since = s->elapsed_time;
                    s->install_stage = SHELL_INSTALL_PROGRESS;
                    s->install_step = json_int_field(ev_json, "step", s->install_step);
                    s->install_percent = json_int_field(ev_json, "percent",
                                                        s->install_percent);
                    if (s->install_count <= 0)
                        s->install_count = 8;
                    json_str_field(ev_json, "step_name", s->install_step_name,
                                   sizeof(s->install_step_name));
                    PLAYOS_LOG_I("shell", "install progress: step %d (%d%%) %s",
                                 s->install_step, s->install_percent,
                                 s->install_step_name);
                } else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_INSTALL_COMPLETE) == 0) {
                    s->install_stage = SHELL_INSTALL_COMPLETE;
                    s->install_stage_since = s->elapsed_time;
                    s->install_percent = 100;
                    PLAYOS_LOG_I("shell", "install complete - showing the success card");
                } else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_INSTALL_ERROR) == 0) {
                    s->install_stage = SHELL_INSTALL_ERROR;
                    s->install_stage_since = s->elapsed_time;
                    json_str_field(ev_json, "reason", s->install_error,
                                   sizeof(s->install_error));
                    if (!s->install_error[0])
                        snprintf(s->install_error, sizeof(s->install_error),
                                 "Install failed");
                    PLAYOS_LOG_W("shell", "install error: %s", s->install_error);
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_UPDATE_CHECK_RESULT) == 0) {
                    char status[32] = {0};
                    char version[64] = {0};
                    char reason[64] = {0};
                    long long size = 0;

                    json_str_field(ev_json, "status", status, sizeof(status));
                    json_str_field(ev_json, "version", version, sizeof(version));
                    json_str_field(ev_json, "reason", reason, sizeof(reason));
                    size = json_ll_field(ev_json, "size", 0);

                    if (strcmp(status, "error") == 0 &&
                        strcmp(reason, "no_network") == 0 &&
                        s->update_bundle_found) {
                        /* Offline bundle first: keep the USB offer usable. */
                        char local_version[64] = {0};
                        bundle_version_from_path(s->update_bundle_path,
                                                 local_version,
                                                 sizeof(local_version));
                        shell_update_check_result(&s->update_flow, "staged",
                                                  local_version, 0, NULL);
                    } else {
                        shell_update_check_result(&s->update_flow, status,
                                                  version, size, reason);
                        if (strcmp(status, "up_to_date") == 0) {
                            shell_set_toast(s, "PlayOS is up to date");
                        } else if (strcmp(status, "update_available") == 0) {
                            /* A newer release invalidates an older local
                             * bundle; the user must download this one. */
                            s->update_bundle_found = false;
                            s->update_bundle_path[0] = '\0';
                            shell_set_toast(s, "Update available");
                        } else if (strcmp(status, "staged") == 0) {
                            settings_scan_update_bundle(s);
                            shell_set_toast(s, "Update already downloaded");
                        }
                    }
                    PLAYOS_LOG_I("shell", "update check: %s %s", status, reason);
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_UPDATE_PROGRESS) == 0) {
                    char step[32] = {0};
                    json_str_field(ev_json, "step", step, sizeof(step));
                    shell_update_progress(&s->update_flow, step,
                                          json_int_field(ev_json,
                                                         "percent", -1));
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_DOWNLOAD_COMPLETE) == 0) {
                    char path[512] = {0};
                    char version[64] = {0};
                    long long size = 0;

                    json_str_field(ev_json, "path", path, sizeof(path));
                    json_str_field(ev_json, "version", version, sizeof(version));
                    size = json_ll_field(ev_json, "size", 0);
                    if (strncmp(path, "/data/updates/", 14) == 0) {
                        snprintf(s->update_bundle_path,
                                 sizeof(s->update_bundle_path), "%s", path);
                        s->update_bundle_found = true;
                    }
                    shell_update_download_complete(&s->update_flow,
                                                   version, size);
                    shell_set_toast(s, "Update downloaded - ready to apply");
                    PLAYOS_LOG_I("shell", "update downloaded: %s", path);
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_UPDATE_COMPLETE) == 0) {
                    shell_update_apply_complete(&s->update_flow);
                    shell_refresh_boot_slot(s);
                    shell_set_toast(s, "Update ready - restart to apply");
                    PLAYOS_LOG_I("shell", "async: update applied");
                }
                else if (strcmp(ev_type, PLAYOS_TRUSTED_EVENT_UPDATE_ERROR) == 0) {
                    char reason[64] = {0};
                    char toast[192];

                    json_str_field(ev_json, "reason", reason, sizeof(reason));
                    shell_update_error(&s->update_flow,
                                       reason[0] ? reason : "internal");
                    snprintf(toast, sizeof(toast), "Update failed: %.150s",
                             s->update_flow.error);
                    shell_toast_push(s, toast, 5.0);
                    PLAYOS_LOG_W("shell", "async: update error (%s)",
                                 reason[0] ? reason : "unknown");
                }
            } else if (r < 0) {
                PLAYOS_LOG_W("shell", "async listener closed by init");
                playos_trusted_disconnect(shell_listener_fd);
                shell_listener_fd = -1;
            }
        }
#endif

        /* Update the current screen — but never while a game owns the screen.
         *
         * The shell stays suspended (not drawing) while a game is foreground,
         * yet these update handlers kept running and reacting to gamepad input.
         * The game-detail screen's B handler ("back to library") terminates a
         * running game, so pressing B during gameplay killed the game and
         * dropped the user back to the shell — it looked like the game quitting
         * on B. While suspended the shell's UI must be inert; only the
         * reserved-button gestures above and the volume keys may act. */
        if (!s->is_suspended) {
            switch (s->current_screen) {
            case SCREEN_HOME:        screen_home_update(s);        break;
            case SCREEN_GAME_DETAIL: screen_game_detail_update(s); break;
            case SCREEN_SETTINGS:    screen_settings_update(s);    break;
            case SCREEN_ABOUT:       screen_about_update(s);       break;
            case SCREEN_TIME:        screen_time_update(s);        break;
            case SCREEN_GALLERY:     screen_gallery_update(s);     break;
            case SCREEN_RECOVERY:    screen_recovery_update(s);    break;
            case SCREEN_INSTALLER:   screen_installer_update(s);   break;
            case SCREEN_USERS:       screen_users_update(s);       break;
            }
        }

        /* Draw current screen — skip while suspended/backgrounded.
         *
         * S14 P4: redraw only when something can have changed; idle, settle at
         * PLAYOS_IDLE_FPS. Input polling above is untouched, so latency does not
         * change. Modal/confirm flows, toasts and the installer hold all force
         * full rate. */
        if (!s->is_suspended) {
            if (s->prev_screen != s->current_screen) {
                s->prev_screen = s->current_screen;
                s->screen_change_until =
                    s->elapsed_time + PLAYOS_SCREEN_CHANGE_FULL_RATE_S;
            }

            bool busy =
                (s->elapsed_time - s->last_input_activity) < PLAYOS_INPUT_ACTIVE_S ||
                s->elapsed_time < s->screen_change_until ||
                s->elapsed_time < s->toast_until ||
                s->elapsed_time < s->screenshot_flash_until ||
                shell_update_busy(&s->update_flow) ||
                s->power_confirm ||
                s->update_restart_confirm ||
                s->recovery_confirm ||
                s->recovery_log_view ||
                s->installer_confirm ||
                s->installer_hold_start > 0.0 ||
                media_bar_busy(s) ||
                screen_users_busy(s) ||
                /* Diagnostics that must update live (stick/trigger readouts) */
                (s->current_screen == SCREEN_SETTINGS &&
                 screen_settings_wants_full_rate(s));

            if (!busy &&
                (s->elapsed_time - s->last_draw_time) < PLAYOS_IDLE_FRAME_INTERVAL) {
                /* Nothing changed and the idle interval has not elapsed: skip
                 * the frame. Sleep briefly rather than spinning - raylib's frame
                 * pacing happens inside EndDrawing(), so a skipped frame would
                 * otherwise leave the loop to burn a core. 4 ms keeps a button
                 * press (polled by shell_input_poll above) at single-digit ms
                 * latency while the redraw itself waits for the idle interval. */
                usleep(4000);
            } else {
                s->last_draw_time = s->elapsed_time;
                shell_status_refresh(s);

                switch (s->current_screen) {
                case SCREEN_HOME:        screen_home_draw(s);        break;
                case SCREEN_GAME_DETAIL: screen_game_detail_draw(s); break;
                case SCREEN_SETTINGS:    screen_settings_draw(s);    break;
                case SCREEN_ABOUT:       screen_about_draw(s);       break;
                case SCREEN_TIME:        screen_time_draw(s);         break;
                case SCREEN_GALLERY:     screen_gallery_draw(s);     break;
                case SCREEN_RECOVERY:    screen_recovery_draw(s);    break;
                case SCREEN_INSTALLER:   screen_installer_draw(s);     break;
                case SCREEN_USERS:       screen_users_draw(s);       break;
                }
                net_link_tick();
                if (s->status_bar_mode != SHELL_STATUS_BAR_OFF)
                    shell_status_bar_draw(s);

                /* Captures are taken in the input section (they must also
                 * work while the shell is suspended in game), so only the
                 * preview and toast are drawn here. */
                if (s->elapsed_time < s->screenshot_flash_until) {
                    shell_screenshot_thumb_draw(s);
                } else if (g_shot_thumb_loaded) {
                    UnloadTexture(g_shot_thumb);
                    g_shot_thumb_loaded = false;
                }

                if (s->elapsed_time < s->toast_until)
                    shell_toast_draw(s);

                render_end_frame(s);   /* EndDrawing() + swap via backend */
                frame_count++;
            }
        }

        /* ── Timing ── */
        struct timespec frame_end;
        clock_gettime(CLOCK_MONOTONIC, &frame_end);
        s->frame_time = (frame_end.tv_sec - frame_start.tv_sec) +
                        (frame_end.tv_nsec - frame_start.tv_nsec) / 1e9;
        s->elapsed_time = (frame_end.tv_sec - s->start_time.tv_sec) +
                          (frame_end.tv_nsec - s->start_time.tv_nsec) / 1e9;

        if (frame_sample_n < (int)(sizeof(frame_samples) / sizeof(frame_samples[0])))
            frame_samples[frame_sample_n++] = s->frame_time * 1000.0;

        /* FPS counter every 5 seconds (frame-time percentiles for devd perf) */
        double fps_elapsed = (frame_end.tv_sec - last_fps_time.tv_sec) +
                             (frame_end.tv_nsec - last_fps_time.tv_nsec) / 1e9;
        if (fps_elapsed >= 5.0) {
            double fps = frame_count / fps_elapsed;
            double p50 = 0.0, p95 = 0.0, fmax = 0.0;
            if (frame_sample_n > 0) {
                double sorted[600];
                memcpy(sorted, frame_samples, sizeof(double) * (size_t)frame_sample_n);
                qsort(sorted, (size_t)frame_sample_n, sizeof(double), cmp_double_asc);
                p50 = sorted[(frame_sample_n - 1) / 2];
                int i95 = (int)(frame_sample_n * 0.95);
                if (i95 >= frame_sample_n) i95 = frame_sample_n - 1;
                p95 = sorted[i95];
                fmax = sorted[frame_sample_n - 1];
            }
            PLAYOS_LOG_I("shell",
                         "%.1f fps (%d frames, %.1fms/frame p50=%.1f p95=%.1f max=%.1f)",
                         fps, frame_count, s->frame_time * 1000.0,
                         p50, p95, fmax);
            frame_count = 0;
            frame_sample_n = 0;
            last_fps_time = frame_end;
        }
    }

    /* ── Cleanup ── */
    PLAYOS_LOG_I("shell", "shutting down");

    settings_flush_now(s);
    shell_audio_shutdown();
    if (g_shot_thumb_loaded) {
        UnloadTexture(g_shot_thumb);
        g_shot_thumb_loaded = false;
    }

    /* Closes the raylib window: destroys EGL surface/context, the
     * wl_egl_window, xdg surfaces, and disconnects from Wayland. */
    CloseWindow();

    if (s->evdev_fd >= 0)
        close(s->evdev_fd);
    for (int i = 0; i < s->reserved_fd_count; i++) {
        if (s->reserved_fds[i].fd >= 0)
            close(s->reserved_fds[i].fd);
    }

#ifdef PLAYOS_TRUSTED_IPC
    if (shell_listener_fd >= 0)
        playos_trusted_disconnect(shell_listener_fd);
#endif

    return EXIT_SUCCESS;
}

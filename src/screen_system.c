/**
 * screen_system.c — System/Power actions, labels/values and confirm overlays (S29/S71)
 *
 * The System and Power items are rendered by screen_system_view.c; this module
 * owns their actions and the power/update confirms.
 * Sprint 23.4 moved the update flow into a reducer (update_flow.c) so the
 * check/download/stage/apply transitions are testable off-device.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"

#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <stdio.h>
#include <string.h>

static bool
update_in_flight(const struct playos_shell *s)
{
    return s->update_flow.phase == SHELL_UPDATE_CHECKING ||
           s->update_flow.phase == SHELL_UPDATE_DOWNLOADING ||
           s->update_flow.phase == SHELL_UPDATE_APPLYING;
}

static void
system_send_check(struct playos_shell *s)
{
#ifdef PLAYOS_TRUSTED_IPC
    if (playos_trusted_check_update(-1, NULL) != 0) {
        shell_update_error(&s->update_flow, "internal");
        shell_set_toast(s, "Update check failed");
    }
#else
    shell_update_error(&s->update_flow, "internal");
    shell_set_toast(s, "Update check unavailable");
#endif
}

static void
system_check_update(struct playos_shell *s)
{
    if (s->update_flow.phase == SHELL_UPDATE_APPLIED) {
        shell_set_toast(s, "Restart to finish the update");
        return;
    }
    if (update_in_flight(s))
        return;

    /* Keep the offline/USB bundle usable even when the network is down. */
    (void)shell_probe_request_update_bundle(s);
    shell_update_begin_check(&s->update_flow);
    system_send_check(s);
}

static void
system_begin_download(struct playos_shell *s)
{
    if (s->update_flow.version[0] == '\0') {
        shell_update_error(&s->update_flow, "invalid_bundle");
        return;
    }

    shell_update_begin_download(&s->update_flow);
    {
        char subtitle[128];
        snprintf(subtitle, sizeof(subtitle), "Version %s",
                 s->update_flow.version);
        (void)shell_downloads_begin(&s->downloads, "update", "update",
                                    "System Update", subtitle,
                                    s->update_flow.size, s->elapsed_time);
    }
#ifdef PLAYOS_TRUSTED_IPC
    if (playos_trusted_start_download(-1, s->update_flow.version) != 0) {
        shell_update_error(&s->update_flow, "internal");
        shell_downloads_fail(&s->downloads, "update",
                             shell_update_reason_text("internal"),
                             s->elapsed_time);
    }
#else
    shell_update_error(&s->update_flow, "internal");
    shell_downloads_fail(&s->downloads, "update",
                         shell_update_reason_text("internal"),
                         s->elapsed_time);
#endif
}

static void
system_apply_update(struct playos_shell *s)
{
    if (s->update_flow.phase == SHELL_UPDATE_APPLYING)
        return;
    if (s->update_flow.phase == SHELL_UPDATE_APPLIED) {
        shell_set_toast(s, "Already applied - restart to finish");
        return;
    }

    if (!s->update_bundle_found || s->update_bundle_path[0] == '\0') {
        shell_set_toast(s, "No update ready to apply");
        return;
    }

    shell_update_begin_apply(&s->update_flow);
#ifdef PLAYOS_TRUSTED_IPC
    char reason[64] = {0};

    if (playos_trusted_apply_update_ex(s->update_bundle_path, reason,
                                       sizeof(reason)) != 0) {
        char toast[192];

        shell_update_error(&s->update_flow,
                           reason[0] ? reason : "internal");
        snprintf(toast, sizeof(toast), "Update failed: %s",
                 s->update_flow.error);
        shell_toast_push(s, toast, 5.0);
    }
#else
    shell_update_error(&s->update_flow, "internal");
#endif
}

static void
system_retry_update(struct playos_shell *s)
{
    switch (s->update_flow.last_action) {
    case SHELL_UPDATE_ACTION_DOWNLOAD:
        system_begin_download(s);
        break;
    case SHELL_UPDATE_ACTION_APPLY:
        system_apply_update(s);
        break;
    case SHELL_UPDATE_ACTION_CHECK:
    default:
        system_check_update(s);
        break;
    }
}

static const char *const k_system_labels[11] = {
    "Check for Update", "Apply Update", "Restart to Apply",
    "Install PlayOS", "Screenshot", "About",
    "Date & Time", "Trophies", "Account", "Switch User", "Log Out"
};

static const char *const k_power_labels[3] = {
    "Sleep", "Restart", "Power Off"
};

int
screen_system_item_count(void)
{
    return 11 + (screen_developer_available() ? 1 : 0);
}

const char *
screen_system_item_label(int item)
{
    if (item < 0 || item >= screen_system_item_count())
        return "";
    if (item == 11)
        return "Developer";
    return k_system_labels[item];
}

void
screen_system_item_value(const struct playos_shell *s, int item,
                         char *out, size_t outsz)
{
    const struct shell_update_flow *f;

    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (!s || item < 0 || item >= screen_system_item_count())
        return;
    f = &s->update_flow;

    if (s->session_mode && item >= 0 && item <= 3) {
        /* S135: updates/installer are device-only in a desktop session. */
        snprintf(out, outsz, "%s", "unavailable");
        return;
    }
    if (item == 11) {
        snprintf(out, outsz, "%s", "Open");
    } else if (item == 0) {
        switch (f->phase) {
        case SHELL_UPDATE_CHECKING:
            snprintf(out, outsz, "checking");
            break;
        case SHELL_UPDATE_AVAILABLE:
            snprintf(out, outsz, "%s", f->version);
            break;
        case SHELL_UPDATE_DOWNLOADING:
            snprintf(out, outsz, "%d%%", f->percent);
            break;
        case SHELL_UPDATE_STAGED:
            snprintf(out, outsz, "%s",
                     f->version[0] ? f->version : "ready");
            break;
        case SHELL_UPDATE_APPLYING:
            snprintf(out, outsz, "applying");
            break;
        case SHELL_UPDATE_APPLIED:
            snprintf(out, outsz, "applied");
            break;
        case SHELL_UPDATE_ERROR:
            snprintf(out, outsz, "%s", f->error);
            break;
        case SHELL_UPDATE_IDLE:
        default:
            snprintf(out, outsz, "%s",
                     s->update_bundle_scanning ? "scanning"
                         : (s->update_bundle_found ? "found" : "--"));
            break;
        }
    } else if (item == 1) {
        if (f->phase == SHELL_UPDATE_APPLYING)
            snprintf(out, outsz, "applying");
        else if (f->phase == SHELL_UPDATE_APPLIED)
            snprintf(out, outsz, "ready");
        else if (f->phase == SHELL_UPDATE_STAGED)
            snprintf(out, outsz, "ready");
        else if (f->phase == SHELL_UPDATE_ERROR)
            snprintf(out, outsz, "%s", f->error);
        else
            snprintf(out, outsz, "%s",
                     s->update_bundle_scanning ? "scanning"
                         : (s->update_bundle_found ? "ready" : "--"));
    } else if (item == 2) {
        snprintf(out, outsz, "%s", f->applied ? "ready" : "--");
    } else if (item == 3) {
        snprintf(out, outsz, "%s",
                 s->install_payload_checking ? "checking"
                     : (s->install_payload_present ? "USB" : "--"));
    } else if (item == 4) {
        snprintf(out, outsz, "%s", s->screenshot_enabled ? "On" : "Off");
    } else if (item == 8) {
        if (s->account_ui.phase == SHELL_ACCOUNT_PHASE_LINKED ||
            s->account_ui.phase == SHELL_ACCOUNT_PHASE_REAUTH) {
            snprintf(out, outsz, "%s",
                     s->account_ui.account_name[0]
                         ? s->account_ui.account_name
                         : (s->account_ui.phase == SHELL_ACCOUNT_PHASE_REAUTH
                                ? "Sign in again" : "Linked"));
        } else {
            snprintf(out, outsz, "Not linked");
        }
    } else if (item == 9 || item == 10) {
        snprintf(out, outsz, "%s",
                 s->profile_signed_in && s->profile_name[0]
                     ? s->profile_name : "Sign in");
    }
}

int
screen_power_item_count(void)
{
    return 3;
}

const char *
screen_power_item_label(int item)
{
    if (item < 0 || item >= 3)
        return "";
    return k_power_labels[item];
}

void
screen_power_item_value(const struct playos_shell *s, int item,
                        char *out, size_t outsz)
{
    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (!s || item < 0 || item > 2)
        return;
    if (item == 0 && s->power_info.battery_percent >= 0)
        snprintf(out, outsz, "%d%%", s->power_info.battery_percent);
}

void
screen_system_activate(struct playos_shell *s, int item)
{
    if (s->session_mode && item >= 0 && item <= 3) {
        shell_set_toast(s, "Not available in desktop session");
        return;
    }
    switch (item) {
    case 0: /* Check for Update */
        system_check_update(s);
        break;
    case 1: /* Apply Update */
        system_apply_update(s);
        break;
    case 2: /* Restart to Apply */
        if (s->update_flow.applied) {
            s->update_restart_confirm = true;
            shell_hold_confirm_reset(&s->power_hold);
        } else
            shell_set_toast(s, "No update ready to apply");
        break;
    case 3: /* Install PlayOS */
        if (s->install_payload_present) {
            shell_switch_screen(s, SCREEN_INSTALLER);
        } else {
            s->install_payload_nav_pending = true;
            if (!s->install_payload_checking &&
                !shell_probe_request_install_payload(s)) {
                s->install_payload_nav_pending = false;
                shell_set_toast(s, "No install payload found");
            } else {
                shell_set_toast(s, "Checking for install payload...");
            }
        }
        break;
    case 4: /* Screenshot toggle */
        s->screenshot_enabled = !s->screenshot_enabled;
        shell_screenshot_setting_save(s);
        PLAYOS_LOG_I("shell", "system: screenshot capture %s",
                     s->screenshot_enabled ? "enabled" : "disabled");
        break;
    case 5: /* About */
        shell_switch_screen(s, SCREEN_ABOUT);
        break;
    case 6: /* Date & Time (Sprint 47) */
        shell_switch_screen(s, SCREEN_TIME);
        break;
    case 7: /* Trophies (Sprint 113) */
        shell_switch_screen(s, SCREEN_TROPHIES);
        break;
    case 8: /* Account (Sprint 25) */
        shell_switch_screen(s, SCREEN_ACCOUNT);
        break;
    case 9: /* Switch User (Sprint 21) */
        s->users_from_switch = 1;
        shell_switch_screen(s, SCREEN_USERS);
        break;
    case 10: /* Log Out (S21 follow-up): flush + clear session, force picker */
        settings_flush_now(s);
        s->profile_signed_in = false;
        s->profile_id[0] = '\0';
        s->profile_name[0] = '\0';
        s->profile_color[0] = '\0';
        s->users_from_switch = 0;
        shell_switch_screen(s, SCREEN_USERS);
        break;
    case 11: /* Developer Companion (S114, dev images only) */
        shell_switch_screen(s, SCREEN_DEVELOPER);
        break;

    default:
        break;
    }
}

void
screen_system_update_modal(struct playos_shell *s)
{
    if (s->update_restart_confirm) {
        if (shell_hold_confirm_update(&s->power_hold,
                shell_input_button_held(s, PLAYOS_BUTTON_SOUTH),
                s->elapsed_time, SHELL_HOLD_CONFIRM_DEFAULT_S)) {
            s->update_restart_confirm = false;
            shell_hold_confirm_reset(&s->power_hold);
#ifdef PLAYOS_TRUSTED_IPC
            PLAYOS_LOG_I("shell", "system: restart to apply confirmed");
            playos_trusted_reboot(-1);
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->update_restart_confirm = false;
            shell_hold_confirm_reset(&s->power_hold);
        }
        return;
    }

    if (shell_update_modal_visible(&s->update_flow)) {
        bool confirm = shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH);
        bool back = shell_input_button_pressed(s, PLAYOS_BUTTON_EAST);

        switch (s->update_flow.phase) {
        case SHELL_UPDATE_CHECKING:
            if (back)
                shell_update_dismiss(&s->update_flow);
            break;
        case SHELL_UPDATE_AVAILABLE:
            if (confirm)
                system_begin_download(s);
            else if (back)
                shell_update_dismiss(&s->update_flow);
            break;
        case SHELL_UPDATE_DOWNLOADING:
            if (back)
                shell_update_dismiss(&s->update_flow);
            break;
        case SHELL_UPDATE_STAGED:
            if (confirm)
                system_apply_update(s);
            else if (back)
                shell_update_dismiss(&s->update_flow);
            break;
        case SHELL_UPDATE_APPLYING:
            break;
        case SHELL_UPDATE_ERROR:
            if (confirm)
                system_retry_update(s);
            else if (back)
                shell_update_dismiss(&s->update_flow);
            break;
        default:
            break;
        }
        return;
    }

    if (s->power_confirm) {
        if (shell_hold_confirm_update(&s->power_hold,
                shell_input_button_held(s, PLAYOS_BUTTON_SOUTH),
                s->elapsed_time, SHELL_HOLD_CONFIRM_DEFAULT_S)) {
            int cursor = s->settings_power_cursor;
            s->power_confirm = false;
            shell_hold_confirm_reset(&s->power_hold);
#ifdef PLAYOS_TRUSTED_IPC
            if (cursor == 1) {
                PLAYOS_LOG_I("shell", "power: reboot confirmed");
                playos_trusted_reboot(-1);
            } else {
                PLAYOS_LOG_I("shell", "power: power-off confirmed");
                playos_trusted_shutdown(-1);
            }
#else
            (void)cursor;
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->power_confirm = false;
            shell_hold_confirm_reset(&s->power_hold);
        }
    }
}

/* Sprint 47: the Power column owns the three shutdown-ish actions, split out
 * of System so update/install/time work reads as system maintenance and these
 * read as power. The confirm modal is shared with screen_settings.c. */
void
screen_power_activate(struct playos_shell *s, int item)
{
    switch (item) {
    case 0: /* Sleep */
#ifdef PLAYOS_TRUSTED_IPC
        PLAYOS_LOG_I("shell", "power: sleep requested");
        (void)playos_trusted_suspend(-1);
#else
        shell_set_toast(s, "Suspend unavailable");
#endif
        break;
    case 1: /* Restart */
        s->settings_power_cursor = 1;
        s->power_confirm = true;
        shell_hold_confirm_reset(&s->power_hold);
        break;
    case 2: /* Power Off */
        s->settings_power_cursor = 2;
        s->power_confirm = true;
        shell_hold_confirm_reset(&s->power_hold);
        break;
    default:
        break;
    }
}

static void
update_modal_text(const struct shell_update_flow *f, char *title, size_t tsz,
                  char *body, size_t bsz)
{
    title[0] = '\0';
    body[0] = '\0';

    switch (f->phase) {
    case SHELL_UPDATE_CHECKING:
        snprintf(title, tsz, "Checking for updates");
        snprintf(body, bsz, "Contacting the update server...");
        break;
    case SHELL_UPDATE_AVAILABLE:
        snprintf(title, tsz, "Update available");
        if (f->size > 0)
            snprintf(body, bsz, "Version %s  -  %.1f MB",
                     f->version, (double)f->size / (1024.0 * 1024.0));
        else
            snprintf(body, bsz, "Version %s", f->version);
        break;
    case SHELL_UPDATE_DOWNLOADING:
        snprintf(title, tsz, "Downloading update");
        snprintf(body, bsz, "%s  %d%%",
                 f->step[0] ? f->step : "download", f->percent);
        break;
    case SHELL_UPDATE_STAGED:
        snprintf(title, tsz, "Update ready");
        if (f->version[0])
            snprintf(body, bsz, "Version %s is downloaded", f->version);
        else
            snprintf(body, bsz, "The update bundle is downloaded");
        break;
    case SHELL_UPDATE_APPLYING:
        snprintf(title, tsz, "Applying update");
        snprintf(body, bsz, "Writing the inactive slot...");
        break;
    case SHELL_UPDATE_ERROR:
        snprintf(title, tsz, "Update failed");
        snprintf(body, bsz, "%s", f->error[0] ? f->error : "Update failed");
        break;
    default:
        break;
    }
}

static void
draw_progress_bar(float x, float y, float w, float h, int percent,
                  const struct shell_theme *t)
{
    float frac = (float)percent / 100.0f;

    render_draw_rect(x, y, w, h,
                     t->text_r, t->text_g, t->text_b, 0.10f);
    if (frac <= 0.0f)
        frac = 0.04f; /* keep the bar visible while the percent is unknown */
    if (frac > 1.0f)
        frac = 1.0f;
    render_draw_rect(x, y, w * frac, h,
                     t->accent_r, t->accent_g, t->accent_b, 0.95f);
}

static void
draw_hold_bar(float x, float y, float w, float h, float frac,
              const struct shell_theme *t)
{
    if (frac < 0.0f)
        frac = 0.0f;
    if (frac > 1.0f)
        frac = 1.0f;
    render_draw_rect(x, y, w, h, t->text_r, t->text_g, t->text_b, 0.10f);
    if (frac > 0.0f)
        render_draw_rect(x, y, w * frac, h, t->accent_r, t->accent_g,
                         t->accent_b, 0.95f);
}

static float
modal_action_width(const char *key, const char *label, float scale)
{
    char buf[96];
    float px = (float)render_font_size(scale);

    snprintf(buf, sizeof(buf), "%s  %s", key, label);
    return render_text_width_bold(buf, scale) + px * 1.6f;
}

static void
draw_modal_action(float x, float y, float w, float h, float scale,
                  const char *key, const char *label, bool primary,
                  const struct shell_theme *t)
{
    char buf[96];
    float px = (float)render_font_size(scale);
    float tw;
    float rad = h * 0.5f;

    snprintf(buf, sizeof(buf), "%s  %s", key, label);
    tw = render_text_width_bold(buf, scale);
    if (primary) {
        render_draw_rect_rounded(x, y, w, h, rad,
                                 t->accent_r, t->accent_g, t->accent_b,
                                 0.95f);
        render_draw_text_bold(buf, x + (w - tw) * 0.5f,
                              y + (h - px) * 0.5f, scale,
                              t->bg_r * 0.7f, t->bg_g * 0.7f,
                              t->bg_b * 0.7f, 1.0f);
    } else {
        render_draw_rect_rounded(x, y, w, h, rad,
                                 t->text_r, t->text_g, t->text_b, 0.08f);
        render_draw_rect_rounded_lines(x, y, w, h, rad, 1.0f,
                                       t->text_r, t->text_g, t->text_b,
                                       0.45f);
        render_draw_text_bold(buf, x + (w - tw) * 0.5f,
                              y + (h - px) * 0.5f, scale,
                              t->text_r, t->text_g, t->text_b, 0.95f);
    }
}

void
screen_system_draw_modal(struct playos_shell *s)
{
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float fh = (float)h;
    const char *title;
    char update_title[64] = {0};
    char update_body[160] = {0};
    bool update_modal = shell_update_modal_visible(&s->update_flow);

    if (!s->power_confirm && !s->update_restart_confirm && !update_modal)
        return;

    if (s->update_restart_confirm) {
        title = "Restart to apply update?";
    } else if (update_modal) {
        update_modal_text(&s->update_flow, update_title, sizeof(update_title),
                          update_body, sizeof(update_body));
        title = update_title;
    } else if (s->settings_power_cursor == 1) {
        title = "Restart PlayOS?";
    } else {
        title = "Power off PlayOS?";
    }

    ui_glass_modal_backdrop((float)w, fh);
    float bw = (float)w * 0.52f;
    float bh = fh * (update_modal ? 0.30f : 0.24f);
    float bx = ((float)w - bw) * 0.5f;
    float by = (fh - bh) * 0.5f;
    float pad = fh * UI_SIDE_MARGIN_FRAC;
    float title_scale = ui_font_scale(fh, UI_FONT_DISPLAY_FRAC);
    float body_scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);

    ui_glass_panel(bx, by, bw, bh, fh * UI_CARD_RADIUS_FRAC * 1.8f,
                   true, 1.0f);
    render_draw_text_bold(title, bx + pad, by + pad,
                          title_scale, t->text_r, t->text_g, t->text_b, 1.0f);

    if (update_modal) {
        render_draw_text(update_body, bx + pad, by + fh * 0.085f,
                         body_scale, t->text_r, t->text_g, t->text_b, 1.0f);
        if (s->update_flow.phase == SHELL_UPDATE_DOWNLOADING ||
            s->update_flow.phase == SHELL_UPDATE_APPLYING) {
            draw_progress_bar(bx + pad, by + bh * 0.58f,
                              bw - pad * 2.0f, fh * 0.012f,
                              s->update_flow.percent, t);
        }
    }

    if (s->power_confirm || s->update_restart_confirm) {
        draw_hold_bar(bx + pad, by + bh * 0.52f, bw - pad * 2.0f,
                      fh * 0.012f,
                      shell_hold_confirm_progress(&s->power_hold,
                                                  s->elapsed_time), t);
    }

    /* Explicit controller actions so each modal state shows how to proceed. */
    {
        const char *k1 = NULL, *l1 = NULL;
        const char *k2 = NULL, *l2 = NULL;
        bool p1 = true;
        float action_scale = body_scale * 0.92f;
        float gap = fh * 0.016f;
        float btn_h = fh * 0.048f;
        float y;

        if (s->update_restart_confirm) {
            k1 = "HOLD A"; l1 = "Restart";
            k2 = "B"; l2 = "Cancel";
        } else if (update_modal) {
            switch (s->update_flow.phase) {
            case SHELL_UPDATE_CHECKING:
                k1 = "B"; l1 = "Cancel"; p1 = false;
                break;
            case SHELL_UPDATE_AVAILABLE:
                k1 = "A"; l1 = "Download";
                k2 = "B"; l2 = "Not now";
                break;
            case SHELL_UPDATE_DOWNLOADING:
                k1 = "B"; l1 = "Hide"; p1 = false;
                break;
            case SHELL_UPDATE_STAGED:
                k1 = "A"; l1 = "Apply update";
                k2 = "B"; l2 = "Later";
                break;
            case SHELL_UPDATE_ERROR:
                k1 = "A"; l1 = "Retry";
                k2 = "B"; l2 = "Close";
                break;
            default:
                break;
            }
        } else if (s->power_confirm) {
            k1 = "HOLD A"; l1 = "Confirm";
            k2 = "B"; l2 = "Cancel";
        }

        if (k1) {
            float w1 = modal_action_width(k1, l1, action_scale);
            float w2 = k2 ? modal_action_width(k2, l2, action_scale) : 0.0f;
            float total = w1 + (k2 ? gap + w2 : 0.0f);
            float x = bx + (bw - total) * 0.5f;

            y = by + bh - pad * 0.75f - btn_h;
            draw_modal_action(x, y, w1, btn_h, action_scale, k1, l1,
                              p1, t);
            if (k2)
                draw_modal_action(x + w1 + gap, y, w2, btn_h, action_scale,
                                  k2, l2, false, t);
        }
    }
}

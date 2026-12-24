/**
 * screen_account.c — PlayOSUniverse account panel (Sprint 25)
 *
 * Rail-less System → Account panel: link with a device code or on-device
 * email/password (masked OSK), show link state, re-auth and unlink.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_background.h"
#include "shell_theme.h"
#include "shell_tokens.h"
#include "ui_chrome.h"
#include "layout_math.h"

#include "playos/playos_account.h"
#include "playos/playos_input.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define ACK_OSK_EMAIL    1
#define ACK_OSK_PASSWORD 2

static const char *profile_id(const struct playos_shell *s)
{
    return (s && s->profile_id[0]) ? s->profile_id : "default";
}

static const char *error_text(int rc)
{
    switch (rc) {
    case -ENOTSUP: return "Account service unavailable";
    case -EACCES: return "Sign-in failed";
    case -EAGAIN: return "Too many attempts; try again shortly";
    case -EEXIST: return "This profile is linked to another account";
    case -EBUSY: return "Another sign-in is already in progress";
    case -ENETUNREACH: return "Offline - check the network";
    case -ETIMEDOUT: return "The account service timed out";
    case -EINVAL: return "Invalid request";
    default: return "Could not complete the request";
    }
}

static void account_message(struct playos_shell *s, const char *msg, int error)
{
    struct shell_account_state *a = &s->account_ui;
    snprintf(a->message, sizeof(a->message), "%s", msg ? msg : "");
    a->message_error = error;
    a->message_until = s->elapsed_time + 6.0;
}

static void account_refresh(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    int st = PLAYOS_ACCOUNT_STATE_UNLINKED;
    char name[96] = {0};
    int rc;

    if (!s->profile_signed_in || strcmp(profile_id(s), "guest") == 0) {
        a->phase = SHELL_ACCOUNT_PHASE_ERROR;
        a->error_code = -EACCES;
        snprintf(a->account_name, sizeof(a->account_name), "%s", "");
        account_message(s, "Sign in as a local user to link an account", 1);
        return;
    }
    rc = playos_account_link_state(profile_id(s), &st, name, sizeof(name));
    if (rc != 0) {
        a->phase = SHELL_ACCOUNT_PHASE_ERROR;
        a->error_code = rc;
        account_message(s, error_text(rc), 1);
        return;
    }
    snprintf(a->account_name, sizeof(a->account_name), "%s", name);
    if (st == PLAYOS_ACCOUNT_STATE_LINKED)
        a->phase = SHELL_ACCOUNT_PHASE_LINKED;
    else if (st == PLAYOS_ACCOUNT_STATE_REAUTH_REQUIRED)
        a->phase = SHELL_ACCOUNT_PHASE_REAUTH;
    else
        a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
    a->error_code = 0;
    a->next_state = s->elapsed_time + 5.0;
}

static void account_open_osk(struct playos_shell *s, int purpose)
{
    struct shell_account_state *a = &s->account_ui;
    PlayOSTextRequest req;

    if (!playos_input_text_supported()) {
        account_message(s, "On-screen keyboard unavailable", 1);
        return;
    }
    if (purpose == ACK_OSK_EMAIL) {
        a->email[0] = '\0';
        req.prompt = "PlayOSUniverse email";
        req.max_len = sizeof(a->email) - 1;
        req.masked = 0;
    } else {
        volatile char *vp = a->password;
        for (size_t i = 0; i < sizeof(a->password); i++) vp[i] = 0;
        req.prompt = "Password";
        req.max_len = sizeof(a->password) - 1;
        req.masked = 1;
    }
    a->osk_purpose = purpose;
    if (playos_input_request_text(&req) != 0) {
        a->osk_purpose = 0;
        account_message(s, "On-screen keyboard unavailable", 1);
        return;
    }
    a->osk_open = 1;
}

static void account_handle_osk(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            if (a->osk_purpose == ACK_OSK_EMAIL)
                snprintf(a->email, sizeof(a->email), "%.127s", ev.text);
            else if (a->osk_purpose == ACK_OSK_PASSWORD)
                snprintf(a->password, sizeof(a->password), "%.127s", ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            int purpose = a->osk_purpose;
            if (purpose == ACK_OSK_EMAIL) {
                snprintf(a->email, sizeof(a->email), "%.127s", ev.text);
                a->osk_open = 0;
                a->osk_purpose = 0;
                if (a->email[0])
                    account_open_osk(s, ACK_OSK_PASSWORD);
                else
                    account_message(s, "Enter an email address", 1);
            } else if (purpose == ACK_OSK_PASSWORD) {
                snprintf(a->password, sizeof(a->password), "%.127s", ev.text);
                a->osk_open = 0;
                a->osk_purpose = 0;
                if (!a->email[0]) {
                    account_message(s, "Enter an email address first", 1);
                } else {
                    int rc = playos_account_link_password(profile_id(s),
                                                          a->email, a->password);
                    volatile char *vp = a->password;
                    for (size_t i = 0; i < sizeof(a->password); i++) vp[i] = 0;
                    if (rc == 0) {
                        account_refresh(s);
                        account_message(s, "Account linked", 0);
                    } else {
                        account_message(s, error_text(rc), 1);
                        if (rc != -EACCES && rc != -EAGAIN)
                            a->phase = SHELL_ACCOUNT_PHASE_ERROR;
                    }
                }
            }
        } else {
            if (a->osk_purpose == ACK_OSK_PASSWORD) {
                volatile char *vp = a->password;
                for (size_t i = 0; i < sizeof(a->password); i++) vp[i] = 0;
            }
            a->osk_open = 0;
            a->osk_purpose = 0;
        }
    }
}

void
screen_account_enter(struct playos_shell *s)
{
    shell_account_state_reset(&s->account_ui);
    s->account_ui.phase = SHELL_ACCOUNT_PHASE_CHECKING;
    account_refresh(s);
}

void
screen_account_update(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;

    if (s->is_suspended)
        return;
    if (a->osk_open) {
        account_handle_osk(s);
        return;
    }
    if (a->confirm_unlink) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            int rc = playos_account_unlink(profile_id(s));
            a->confirm_unlink = 0;
            if (rc == 0) {
                account_refresh(s);
                account_message(s, "Account unlinked", 0);
            } else {
                account_message(s, error_text(rc), 1);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            a->confirm_unlink = 0;
        }
        return;
    }

    switch (a->phase) {
    case SHELL_ACCOUNT_PHASE_CODE:
        if (s->elapsed_time >= a->next_poll) {
            int linked = 0;
            int rc = playos_account_link_poll(&linked);
            a->next_poll = s->elapsed_time + 1.0;
            if (rc == 0 && linked) {
                account_refresh(s);
                account_message(s, "Account linked", 0);
            } else if (rc != 0) {
                int st = PLAYOS_ACCOUNT_STATE_UNLINKED;
                (void)playos_account_link_state(profile_id(s), &st, NULL, 0);
                if (st == PLAYOS_ACCOUNT_STATE_LINKED) {
                    account_refresh(s);
                } else {
                    a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
                    a->code[0] = '\0';
                    a->url[0] = '\0';
                    account_message(s, "Link expired or was cancelled", 1);
                }
            }
        }
        if (s->elapsed_time >= a->deadline &&
            a->phase == SHELL_ACCOUNT_PHASE_CODE) {
            (void)playos_account_cancel();
            a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
            a->code[0] = '\0';
            a->url[0] = '\0';
            account_message(s, "Link code expired", 1);
        }
        break;
    case SHELL_ACCOUNT_PHASE_LINKED:
    case SHELL_ACCOUNT_PHASE_REAUTH:
        if (s->elapsed_time >= a->next_state) {
            account_refresh(s);
        }
        break;
    default:
        break;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        if (a->phase == SHELL_ACCOUNT_PHASE_CODE) {
            (void)playos_account_cancel();
            a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
            a->code[0] = '\0';
            a->url[0] = '\0';
        } else {
            shell_switch_screen(s, SCREEN_SYSTEM);
        }
        return;
    }

    if (a->phase == SHELL_ACCOUNT_PHASE_UNLINKED ||
        a->phase == SHELL_ACCOUNT_PHASE_REAUTH ||
        a->phase == SHELL_ACCOUNT_PHASE_ERROR) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            char code[16] = {0}, url[256] = {0};
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            if (a->phase == SHELL_ACCOUNT_PHASE_ERROR)
                account_refresh(s);
            if (a->phase == SHELL_ACCOUNT_PHASE_ERROR)
                return;
            if (a->phase == SHELL_ACCOUNT_PHASE_LINKED ||
                a->phase == SHELL_ACCOUNT_PHASE_REAUTH)
                return;
            int rc = playos_account_link_start(profile_id(s), code,
                                               sizeof(code), url, sizeof(url));
            if (rc == 0) {
                snprintf(a->code, sizeof(a->code), "%s", code);
                snprintf(a->url, sizeof(a->url), "%s", url);
                a->phase = SHELL_ACCOUNT_PHASE_CODE;
                a->deadline = s->elapsed_time + 600.0;
                a->next_poll = s->elapsed_time + 1.0;
                account_message(s, "", 0);
            } else {
                account_message(s, error_text(rc), 1);
                if (rc == -ENOTSUP || rc == -ENETUNREACH ||
                    rc == -ETIMEDOUT)
                    a->phase = SHELL_ACCOUNT_PHASE_ERROR;
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            account_open_osk(s, ACK_OSK_EMAIL);
        }
    }
    if (a->phase == SHELL_ACCOUNT_PHASE_LINKED ||
        a->phase == SHELL_ACCOUNT_PHASE_REAUTH) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            a->confirm_unlink = 1;
        }
    }
}

static void
account_row(struct playos_shell *s, const char *label, const char *value,
            float x, float value_x, float y, float scale, float max_w)
{
    const struct shell_theme *t = shell_theme_get();
    (void)s;
    render_draw_text_clipped(label, x, y, scale, value_x - x - 16.0f,
                             t->dim_r, t->dim_g, t->dim_b, 0.95f);
    render_draw_text_clipped(value ? value : "", value_x, y, scale, max_w,
                             t->text_r, t->text_g, t->text_b, 1.0f);
}

void
screen_account_draw(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    const struct shell_theme *t = shell_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float fw = (float)w;
    float fh = (float)h;
    float scale = ui_font_scale(fh, UI_FONT_BODY_FRAC);
    ui_rect safe;
    float panel_y, panel_h, row_x, value_x, max_w, row_y, step;
    const char *state_text = "Checking";
    struct ui_hint hints[4];
    int nh = 0;

    if (w <= 0 || h <= 0)
        return;

    render_begin_frame(t->bg_r, t->bg_g, t->bg_b, 1.0f);
    shell_background_draw(s);
    ui_header_draw(s, "Account", "PlayOSUniverse account for this profile");

    layout_safe_area(fw, fh, s->status_bar_mode, &safe);
    panel_y = safe.y;
    panel_h = safe.h;
    ui_glass_panel(safe.x + fw * 0.04f, panel_y,
                   safe.w - fw * 0.08f, panel_h,
                   fh * UI_CARD_RADIUS_FRAC, false, 0.82f);

    row_x = safe.x + fw * 0.09f;
    value_x = safe.x + safe.w * 0.34f;
    max_w = safe.x + safe.w - value_x - fw * 0.07f;
    row_y = panel_y + panel_h * 0.12f;
    step = panel_h * 0.76f / 6.0f;

    switch (a->phase) {
    case SHELL_ACCOUNT_PHASE_LINKED: state_text = "Linked"; break;
    case SHELL_ACCOUNT_PHASE_REAUTH: state_text = "Sign in again"; break;
    case SHELL_ACCOUNT_PHASE_CODE:   state_text = "Waiting for code"; break;
    case SHELL_ACCOUNT_PHASE_UNLINKED: state_text = "Not linked"; break;
    case SHELL_ACCOUNT_PHASE_ERROR:  state_text = "Unavailable"; break;
    default: state_text = "Checking"; break;
    }

    account_row(s, "Profile",
                s->profile_name[0] ? s->profile_name : "Guest",
                row_x, value_x, row_y, scale, max_w);
    account_row(s, "State", state_text, row_x, value_x, row_y + step,
                scale, max_w);
    account_row(s, "Account",
                a->account_name[0] ? a->account_name : "-",
                row_x, value_x, row_y + step * 2.0f, scale, max_w);

    if (a->phase == SHELL_ACCOUNT_PHASE_CODE) {
        account_row(s, "Code", a->code, row_x, value_x, row_y + step * 3.0f,
                    scale * 1.3f, max_w);
        account_row(s, "Activate at", a->url, row_x, value_x,
                    row_y + step * 4.0f, scale * 0.85f, max_w);
        int left = (int)(a->deadline - s->elapsed_time);
        char cd[64];
        if (left < 0) left = 0;
        snprintf(cd, sizeof(cd), "%d s remaining", left);
        account_row(s, "Expires", cd, row_x, value_x,
                    row_y + step * 5.0f, scale, max_w);
    } else if (a->phase == SHELL_ACCOUNT_PHASE_REAUTH) {
        account_row(s, "Action", "Sign in again to refresh this link",
                    row_x, value_x, row_y + step * 3.0f, scale, max_w);
    } else if (a->phase == SHELL_ACCOUNT_PHASE_UNLINKED) {
        account_row(s, "Action", "Link with a code or sign in on device",
                    row_x, value_x, row_y + step * 3.0f, scale, max_w);
    }

    if (a->message[0] && s->elapsed_time < a->message_until) {
        account_row(s, a->message_error ? "!" : "Info", a->message,
                    row_x, value_x, row_y + step * 6.0f, scale * 0.9f, max_w);
    }

    if (a->confirm_unlink) {
        account_row(s, "Unlink?", "This removes the account from this profile",
                    row_x, value_x, row_y + step * 3.0f, scale, max_w);
        hints[nh++] = (struct ui_hint){ "A", "Confirm" };
        hints[nh++] = (struct ui_hint){ "B", "Cancel" };
    } else if (a->osk_open) {
        /* The overlay owns the keyboard and its hints. */
    } else {
        switch (a->phase) {
        case SHELL_ACCOUNT_PHASE_UNLINKED:
        case SHELL_ACCOUNT_PHASE_ERROR:
            hints[nh++] = (struct ui_hint){ "A", "Link" };
            hints[nh++] = (struct ui_hint){ "Y", "Sign in" };
            hints[nh++] = (struct ui_hint){ "B", "Back" };
            break;
        case SHELL_ACCOUNT_PHASE_CODE:
            hints[nh++] = (struct ui_hint){ "B", "Cancel" };
            break;
        case SHELL_ACCOUNT_PHASE_LINKED:
            hints[nh++] = (struct ui_hint){ "X", "Unlink" };
            hints[nh++] = (struct ui_hint){ "B", "Back" };
            break;
        case SHELL_ACCOUNT_PHASE_REAUTH:
            hints[nh++] = (struct ui_hint){ "A", "Link" };
            hints[nh++] = (struct ui_hint){ "Y", "Sign in" };
            hints[nh++] = (struct ui_hint){ "X", "Unlink" };
            hints[nh++] = (struct ui_hint){ "B", "Back" };
            break;
        default:
            hints[nh++] = (struct ui_hint){ "B", "Back" };
            break;
        }
    }
    if (nh > 0)
        ui_hint_bar_draw(s, hints, nh);
}

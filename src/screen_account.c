/**
 * screen_account.c - PlayOSUniverse Account (OpenXMB screen, Sprint 101)
 *
 * Dedicated full-screen OpenXMB surface reached from System → Account:
 * identity card on the left, focusable action rows on the right with visible
 * inline keycaps (A/Y/X/B), device-code view, on-device email/password OSK
 * flow, linked/re-auth states and an unlink confirmation.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "account_qr.h"
#include "qr_codegen.h"

#include "playos/playos_account.h"
#include "playos/playos_input.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ACK_OSK_EMAIL    1
#define ACK_OSK_PASSWORD 2

enum account_action {
    ACT_LINK_CODE = 0,
    ACT_SIGN_IN,
    ACT_CREATE,
    ACT_UNLINK
};

struct account_action_desc {
    int         action;
    const char *key;
    const char *title;
    const char *desc;
};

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
    case -EKEYREJECTED: return "This account is in Early Bird mode - not linked";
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

void shell_account_refresh(struct playos_shell *s)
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

static void account_zero_password(struct shell_account_state *a)
{
    volatile char *vp = a->password;
    for (size_t i = 0; i < sizeof(a->password); i++) vp[i] = 0;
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
                    account_zero_password(a);
                    if (rc == 0) {
                        shell_account_refresh(s);
                        account_message(s, "Account linked", 0);
                    } else {
                        account_message(s, error_text(rc), 1);
                        if (rc != -EACCES && rc != -EAGAIN)
                            a->phase = SHELL_ACCOUNT_PHASE_ERROR;
                    }
                }
            }
        } else {
            if (a->osk_purpose == ACK_OSK_PASSWORD)
                account_zero_password(a);
            a->osk_open = 0;
            a->osk_purpose = 0;
        }
    }
}

static int account_actions(struct playos_shell *s,
                           struct account_action_desc *out, int max)
{
    struct shell_account_state *a = &s->account_ui;
    int n = 0;

    if (a->phase == SHELL_ACCOUNT_PHASE_UNLINKED ||
        a->phase == SHELL_ACCOUNT_PHASE_ERROR) {
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_LINK_CODE, "A", "Link with a code",
            "Get a short code and finish on your phone or PC" };
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_SIGN_IN, "Y", "Sign in on this device",
            "Enter your PlayOSUniverse email and password on the keyboard" };
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_CREATE, "X", "Create a PlayOSUniverse account",
            "New here? Make a Player account on this device" };
    } else if (a->phase == SHELL_ACCOUNT_PHASE_REAUTH) {
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_LINK_CODE, "A", "Link again with a code",
            "Refresh the link with a short device code" };
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_SIGN_IN, "Y", "Sign in again",
            "Re-enter your password on the keyboard" };
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_UNLINK, "X", "Unlink this account",
            "Remove the account from this profile" };
    } else if (a->phase == SHELL_ACCOUNT_PHASE_LINKED) {
        if (n < max) out[n++] = (struct account_action_desc){
            ACT_UNLINK, "X", "Unlink this account",
            "Remove the account from this profile and revoke its tokens" };
    }
    return n;
}

static void account_clear_code(struct shell_account_state *a)
{
    a->code[0] = '\0';
    a->url[0] = '\0';
    a->qr_valid = 0;
    a->qr_size = 0;
}

static void account_start_code(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    char code[16] = {0}, url[256] = {0}, qr_url[384] = {0};
    int rc;

    if (a->phase == SHELL_ACCOUNT_PHASE_ERROR) {
        shell_account_refresh(s);
        if (a->phase == SHELL_ACCOUNT_PHASE_ERROR)
            return;
    }
    if (a->phase == SHELL_ACCOUNT_PHASE_LINKED)
        return;
    rc = playos_account_link_start(profile_id(s), code, sizeof(code), url,
                                   sizeof(url));
    if (rc == 0) {
        snprintf(a->code, sizeof(a->code), "%s", code);
        snprintf(a->url, sizeof(a->url), "%s", url);
        a->qr_valid = 0;
        a->qr_size = 0;
        if (account_qr_complete_url(qr_url, sizeof(qr_url), url, code) == 0 &&
            account_qr_encode(qr_url, a->qr_buf, sizeof(a->qr_buf),
                              &a->qr_size) == 0)
            a->qr_valid = 1;
        a->phase = SHELL_ACCOUNT_PHASE_CODE;
        a->deadline = s->elapsed_time + 600.0;
        a->next_poll = s->elapsed_time + 1.0;
        a->focus = 0;
        account_message(s, "", 0);
    } else if (rc == -EEXIST) {
        shell_account_refresh(s);
    } else {
        account_message(s, error_text(rc), 1);
        if (rc == -ENOTSUP || rc == -ENETUNREACH || rc == -ETIMEDOUT)
            a->phase = SHELL_ACCOUNT_PHASE_ERROR;
    }
}

static void account_run_action(struct playos_shell *s, int action)
{
    struct shell_account_state *a = &s->account_ui;

    switch (action) {
    case ACT_LINK_CODE:
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        account_start_code(s);
        break;
    case ACT_SIGN_IN:
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        account_open_osk(s, ACK_OSK_EMAIL);
        break;
    case ACT_CREATE:
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        shell_switch_screen(s, SCREEN_ACCOUNT_REGISTER);
        break;
    case ACT_UNLINK:
        shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        a->confirm_unlink = 1;
        break;
    default:
        break;
    }
}

void
screen_account_enter(struct playos_shell *s)
{
    shell_account_state_reset(&s->account_ui);
    s->account_ui.phase = SHELL_ACCOUNT_PHASE_CHECKING;
    shell_account_refresh(s);
}

bool
screen_account_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_account_update(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    struct account_action_desc acts[4] = {{0}};
    int nacts;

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
                shell_account_refresh(s);
                account_message(s, "Account unlinked", 0);
            } else {
                account_message(s, error_text(rc), 1);
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            a->confirm_unlink = 0;
            shell_ui_tone_play(s, SHELL_TONE_BACK);
        }
        return;
    }

    if (a->phase == SHELL_ACCOUNT_PHASE_CODE) {
        if (s->elapsed_time >= a->next_poll) {
            int linked = 0;
            int rc = playos_account_link_poll(&linked);
            a->next_poll = s->elapsed_time + 1.0;
            if (rc == 0 && linked) {
                shell_account_refresh(s);
                account_message(s, "Account linked", 0);
            } else if (rc == -EKEYREJECTED) {
                (void)playos_account_cancel();
                a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
                account_clear_code(a);
                account_message(s, error_text(rc), 1);
            } else if (rc != 0) {
                int st = PLAYOS_ACCOUNT_STATE_UNLINKED;
                (void)playos_account_link_state(profile_id(s), &st, NULL, 0);
                if (st == PLAYOS_ACCOUNT_STATE_LINKED) {
                    shell_account_refresh(s);
                } else {
                    a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
                    account_clear_code(a);
                    account_message(s, "Link expired or was cancelled", 1);
                }
            }
        }
        if (s->elapsed_time >= a->deadline &&
            a->phase == SHELL_ACCOUNT_PHASE_CODE) {
            (void)playos_account_cancel();
            a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
            account_clear_code(a);
            account_message(s, "Link code expired", 1);
        }
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            shell_ui_tone_play(s, SHELL_TONE_BACK);
            (void)playos_account_cancel();
            a->phase = SHELL_ACCOUNT_PHASE_UNLINKED;
            account_clear_code(a);
        }
        return;
    }

    if (a->phase == SHELL_ACCOUNT_PHASE_LINKED ||
        a->phase == SHELL_ACCOUNT_PHASE_REAUTH) {
        if (s->elapsed_time >= a->next_state)
            shell_account_refresh(s);
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        shell_switch_screen(s, SCREEN_SYSTEM);
        return;
    }

    nacts = account_actions(s, acts, 4);
    if (a->focus < 0)
        a->focus = 0;
    if (nacts > 0 && a->focus >= nacts)
        a->focus = nacts - 1;

    if (nacts > 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            a->focus = (a->focus + nacts - 1) % nacts;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            a->focus = (a->focus + 1) % nacts;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            account_run_action(s, acts[a->focus].action);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            /* Y shortcut: sign in on device where available */
            for (int i = 0; i < nacts; i++) {
                if (acts[i].action == ACT_SIGN_IN) {
                    account_run_action(s, ACT_SIGN_IN);
                    break;
                }
            }
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
            /* X shortcut: create account when unlinked, unlink when linked */
            for (int i = 0; i < nacts; i++) {
                if (acts[i].action == ACT_CREATE ||
                    acts[i].action == ACT_UNLINK) {
                    if (acts[i].action == ACT_CREATE ||
                        acts[i].action == ACT_UNLINK)
                        account_run_action(s, acts[i].action);
                    break;
                }
            }
        }
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static void
account_panel(float x, float y, float w, float h, float radius, int focused,
              float u)
{
    render_draw_rect_rounded(x, y, w, h, radius,
                             focused ? XMB_SURF_CONT_R : XMB_SURF_LOW_R,
                             focused ? XMB_SURF_CONT_G : XMB_SURF_LOW_G,
                             focused ? XMB_SURF_CONT_B : XMB_SURF_LOW_B,
                             focused ? 0.90f : 0.80f);
    render_draw_rect_rounded_lines(x, y, w, h, radius, (focused ? 2.0f : 1.0f) * u,
                                   focused ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                   focused ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                   focused ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                   focused ? 0.95f : 0.80f);
    if (focused)
        xmb_draw_selection_backfill(x + 2.0f * u, y + 2.0f * u,
                                    w - 4.0f * u, h - 4.0f * u, radius, u);
}

static void
account_keycap(float cx, float cy, float r, const char *key, int focused,
               float u)
{
    float kscale = xmb_font_scale(13.0f, u);
    float kpx = (float)render_font_size(kscale);
    float kw = render_text_width_face(RENDER_FONT_MONO, key, kscale);

    if (focused)
        xmb_draw_glow(cx, cy, r * 2.2f, XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G,
                      XMB_GLOW_CYAN_B, 0.35f);
    render_draw_circle(cx, cy, r,
                       focused ? XMB_PRIMARY_R : XMB_SURF_HIGH_R,
                       focused ? XMB_PRIMARY_G : XMB_SURF_HIGH_G,
                       focused ? XMB_PRIMARY_B : XMB_SURF_HIGH_B,
                       focused ? 0.95f : 0.80f);
    render_draw_circle_lines(cx, cy, r, XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                             focused ? 0.95f : 0.45f);
    render_draw_text_face(RENDER_FONT_MONO, key, cx - kw * 0.5f,
                          cy - kpx * 0.5f, kscale,
                          focused ? XMB_BG_DEEP_R : XMB_ON_SURF_R,
                          focused ? XMB_BG_DEEP_G : XMB_ON_SURF_G,
                          focused ? XMB_BG_DEEP_B : XMB_ON_SURF_B, 1.0f);
}

static void
account_inline_key(float x, float y, const char *key, const char *label,
                   float u, float *out_w)
{
    float kscale = xmb_font_scale(12.0f, u);
    float lscale = xmb_font_scale(13.0f, u);
    float kw = render_text_width_face(RENDER_FONT_MONO, key, kscale);
    float lw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label, lscale);
    float r = 12.0f * u;

    account_keycap(x + r, y + r, r, key, 0, u);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label, x + r * 2.0f + 8.0f * u,
                          y + r - (float)render_font_size(lscale) * 0.5f,
                          lscale, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (out_w)
        *out_w = r * 2.0f + 8.0f * u + lw;
    (void)kw;
}

static void
account_draw_identity(struct playos_shell *s, float x, float y, float w,
                      float h, float u)
{
    struct shell_account_state *a = &s->account_ui;
    float radius = 18.0f * u;
    float pad = 24.0f * u;
    float cx = x + w * 0.5f;
    float av_d = 104.0f * u;
    float av_r = av_d * 0.5f;
    float av_cy = y + pad + av_r + 8.0f * u;
    float name_scale = xmb_font_scale(26.0f, u);
    float name_px = (float)render_font_size(name_scale);
    const char *name = (s->profile_name[0]) ? s->profile_name : "Guest";
    const char *state_text = "Checking";
    const char *state_desc = "";
    char code_desc[160] = "";
    const char *badge_color = "amber";
    char initial[4] = "P";
    float pr = 0.30f, pg = 0.60f, pb = 1.0f;
    float y_cursor;

    switch (a->phase) {
    case SHELL_ACCOUNT_PHASE_LINKED:
        state_text = "Linked"; state_desc = "Your profile is linked to PlayOSUniverse"; badge_color = "green"; break;
    case SHELL_ACCOUNT_PHASE_REAUTH:
        state_text = "Sign in again"; state_desc = "Re-enter your password to refresh this link"; badge_color = "amber"; break;
    case SHELL_ACCOUNT_PHASE_CODE:
        state_text = "Waiting for code";
        snprintf(code_desc, sizeof(code_desc),
                 "Link %s to a PlayOSUniverse account - finish on your phone or PC",
                 name);
        state_desc = code_desc;
        badge_color = "blue"; break;
    case SHELL_ACCOUNT_PHASE_UNLINKED:
        state_text = "Not linked"; state_desc = "Linking is optional - offline play stays local"; badge_color = "slate"; break;
    case SHELL_ACCOUNT_PHASE_ERROR:
        state_text = "Unavailable"; state_desc = a->message[0] ? a->message : "Account service unavailable"; badge_color = "red"; break;
    default:
        state_text = "Checking"; state_desc = "Checking account state..."; badge_color = "slate"; break;
    }

    account_panel(x, y, w, h, radius, 0, u);
    shell_profile_color_rgb(s->profile_color[0] ? s->profile_color : "blue",
                            &pr, &pg, &pb);

    xmb_draw_glow(cx, av_cy, av_r * 2.15f, pr, pg, pb, 0.30f);
    render_draw_circle(cx, av_cy, av_r, pr * 0.82f, pg * 0.82f, pb * 0.82f, 1.0f);
    render_draw_circle(cx, av_cy, av_r * 0.92f, pr, pg, pb, 0.98f);
    render_draw_ring(cx, av_cy, av_r - 1.6f * u, av_r + 1.6f * u, 0.0f, 360.0f,
                     XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 0.95f);
    if (name[0]) {
        initial[0] = name[0];
        if (initial[0] >= 'a' && initial[0] <= 'z')
            initial[0] = (char)(initial[0] - 'a' + 'A');
        initial[1] = '\0';
    }
    {
        float iscale = xmb_font_scale(av_d * 0.34f, u);
        float ipx = (float)render_font_size(iscale);
        float iw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD, initial,
                                          iscale);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, initial,
                              cx - iw * 0.5f, av_cy - ipx * 0.5f, iscale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    }

    y_cursor = av_cy + av_r + 14.0f * u;
    {
        float nw = render_text_width_face(RENDER_FONT_DISPLAY_SEMIBOLD, name,
                                          name_scale);
        render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, name,
                              cx - nw * 0.5f, y_cursor, name_scale,
                              XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    }
    y_cursor += name_px + 10.0f * u;

    {
        float chip_scale = xmb_font_scale(12.0f, u);
        float chip_px = (float)render_font_size(chip_scale);
        float chip_w = render_text_width_face(RENDER_FONT_MONO, state_text, chip_scale);
        float cpr = 0.55f, cpg = 0.65f, cpb = 0.85f;
        float dot_r = 4.0f * u;
        float chip_x = cx - chip_w * 0.5f;
        shell_profile_color_rgb(badge_color, &cpr, &cpg, &cpb);
        xmb_draw_glow(chip_x - 12.0f * u, y_cursor + chip_px * 0.5f,
                      dot_r * 2.6f, cpr, cpg, cpb, 0.55f);
        render_draw_circle(chip_x - 12.0f * u, y_cursor + chip_px * 0.5f,
                           dot_r, cpr, cpg, cpb, 1.0f);
        render_draw_text_face(RENDER_FONT_MONO, state_text, chip_x, y_cursor,
                              chip_scale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 0.98f);
        y_cursor += chip_px + 8.0f * u;
    }
    if (state_desc[0]) {
        float ds = xmb_font_scale(12.5f, u);
        float dpx = (float)render_font_size(ds);
        float dw = render_text_width_face(RENDER_FONT_BODY, state_desc, ds);
        if (dw > w - pad * 2.0f)
            dw = w - pad * 2.0f;
        render_draw_text_face_clipped(RENDER_FONT_BODY, state_desc,
                                      x + pad, y_cursor, ds, w - pad * 2.0f,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        y_cursor += dpx + 12.0f * u;
    }

    if (a->phase == SHELL_ACCOUNT_PHASE_LINKED ||
        a->phase == SHELL_ACCOUNT_PHASE_REAUTH ||
        a->phase == SHELL_ACCOUNT_PHASE_CODE) {
        const char *acct = a->account_name[0] ? a->account_name : "-";
        float as = xmb_font_scale(18.0f, u);
        float aps = (float)render_font_size(as);
        float aw = render_text_width_face(RENDER_FONT_MONO, acct, as);
        if (aw > w - pad * 2.0f)
            aw = w - pad * 2.0f;
        render_draw_text_face(RENDER_FONT_MONO, acct, cx - aw * 0.5f, y_cursor,
                              as, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        y_cursor += aps + 6.0f * u;
        if (a->phase == SHELL_ACCOUNT_PHASE_LINKED) {
            const char *role = "Player";
            float rs = xmb_font_scale(11.0f, u);
            float rpx = (float)render_font_size(rs);
            float rw = render_text_width_face(RENDER_FONT_MONO, role, rs);
            float rx = cx - rw * 0.5f;
            render_draw_rect_rounded(rx - 10.0f * u, y_cursor - 2.0f * u,
                                     rw + 20.0f * u, rpx + 6.0f * u,
                                     (rpx + 6.0f * u) * 0.5f,
                                     XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                                     0.16f);
            render_draw_text_face(RENDER_FONT_MONO, role, rx, y_cursor, rs,
                                  XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B,
                                  0.98f);
        }
    }
}

static void
account_draw_qr(float x, float y, float side, const unsigned char *qr,
                int size, float u)
{
    const int quiet = 4;
    float total = (float)(size + quiet * 2);
    float module = floorf(side / total);
    float draw, qx, qy;

    if (module < 2.0f)
        module = 2.0f;
    draw = module * total;
    qx = floorf(x + (side - draw) * 0.5f);
    qy = floorf(y);
    render_draw_rect_rounded(qx, qy, draw, draw, 10.0f * u,
                             0.97f, 0.98f, 0.99f, 1.0f);
    for (int yy = 0; yy < size; yy++) {
        for (int xx = 0; xx < size; xx++) {
            if (!qrcodegen_getModule(qr, xx, yy))
                continue;
            render_draw_rect(qx + (float)(quiet + xx) * module,
                             qy + (float)(quiet + yy) * module,
                             module, module, 0.02f, 0.02f, 0.03f, 1.0f);
        }
    }
}

static void
account_draw_code(struct playos_shell *s, float x, float y, float w, float h,
                  float u)
{
    struct shell_account_state *a = &s->account_ui;
    float radius = 18.0f * u;
    float pad = 28.0f * u;
    float title_s = xmb_font_scale(20.0f, u);
    float title_px = (float)render_font_size(title_s);
    float yc = y + pad;
    float footer_y = y + h - pad - 24.0f * u;
    char cd[64];
    int qr_layout = 0;

    account_panel(x, y, w, h, radius, 1, u);
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD, shell_str(SHELL_STR_LINK_WITH_A_CODE),
                          x + pad, yc, title_s,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    yc += title_px + 6.0f * u;
    {
        const char *pname = s->profile_name[0] ? s->profile_name : "this profile";
        char link_line[128];
        float ds = xmb_font_scale(13.0f, u);
        snprintf(link_line, sizeof(link_line),
                 "Link %s to a PlayOSUniverse account.", pname);
        render_draw_text_face_clipped(RENDER_FONT_BODY, link_line,
            x + pad, yc, ds, w - pad * 2.0f,
            XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        yc += (float)render_font_size(ds) + 4.0f * u;
        render_draw_text_face_clipped(RENDER_FONT_BODY,
            shell_str(SHELL_STR_SCAN_THE_QR_CODE_WITH_YOUR_PHONE_CAMERA_AND_APPR),
            x + pad, yc, ds, w - pad * 2.0f,
            XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
        yc += (float)render_font_size(ds) + 18.0f * u;
    }

    if (a->qr_valid && a->qr_size > 0) {
        float avail = footer_y - yc - 8.0f * u;
        float side = avail < w * 0.42f ? avail : w * 0.42f;
        if (side > 300.0f * u)
            side = 300.0f * u;
        if (side >= 120.0f * u) {
            float rx = x + pad + side + 30.0f * u;
            float rw = x + w - pad - rx;
            float ry = yc + 4.0f * u;
            float ls = xmb_font_scale(12.0f, u);
            float cs = xmb_font_scale(40.0f, u);
            float us = xmb_font_scale(13.5f, u);
            float fs = xmb_font_scale(13.0f, u);
            float ms = xmb_font_scale(11.5f, u);

            account_draw_qr(x + pad, yc, side, a->qr_buf, a->qr_size, u);
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM,
                                  shell_str(SHELL_STR_OR_ENTER_THIS_CODE_AT_THE_LINK),
                                  rx, ry, ls, XMB_ON_SURF_VAR_R,
                                  XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.92f);
            ry += (float)render_font_size(ls) + 8.0f * u;
            render_draw_text_face(RENDER_FONT_MONO, a->code, rx, ry, cs,
                                  XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
            ry += (float)render_font_size(cs) + 14.0f * u;
            render_draw_text_face_clipped(RENDER_FONT_MONO, a->url, rx, ry,
                                          us, rw, XMB_PRIMARY_R,
                                          XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
            ry += (float)render_font_size(us) + 12.0f * u;
            {
                int left = (int)(a->deadline - s->elapsed_time);
                if (left < 0) left = 0;
                snprintf(cd, sizeof(cd), "Expires in %d:%02d",
                         left / 60, left % 60);
                render_draw_text_face(RENDER_FONT_BODY_MEDIUM, cd, rx, ry, fs,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
                ry += (float)render_font_size(fs) + 8.0f * u;
            }
            render_draw_text_face(RENDER_FONT_BODY,
                shell_str(SHELL_STR_NO_TYPING_NEEDED_SCANNING_OPENS_THE_LINK_WITH_TH),
                rx, ry, ms, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                XMB_ON_SURF_VAR_B, 0.85f);
            qr_layout = 1;
        }
    }

    if (!qr_layout) {
        float cs = xmb_font_scale(56.0f, u);
        float cpx = (float)render_font_size(cs);
        float cw = render_text_width_face(RENDER_FONT_MONO, a->code, cs);
        float cx = x + pad + (w - pad * 2.0f - cw) * 0.5f;
        xmb_draw_glow(x + w * 0.5f, yc + cpx * 0.5f, w * 0.28f,
                      XMB_GLOW_CYAN_R, XMB_GLOW_CYAN_G, XMB_GLOW_CYAN_B, 0.22f);
        render_draw_text_face(RENDER_FONT_MONO, a->code, cx, yc, cs,
                              XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B, 1.0f);
        yc += cpx + 16.0f * u;
        {
            float us = xmb_font_scale(15.0f, u);
            render_draw_text_face_clipped(RENDER_FONT_MONO, a->url, x + pad, yc,
                                          us, w - pad * 2.0f,
                                          XMB_PRIMARY_R, XMB_PRIMARY_G,
                                          XMB_PRIMARY_B, 0.95f);
            yc += (float)render_font_size(us) + 12.0f * u;
        }
        {
            int left = (int)(a->deadline - s->elapsed_time);
            float fs = xmb_font_scale(13.0f, u);
            if (left < 0) left = 0;
            snprintf(cd, sizeof(cd), "Expires in %d:%02d", left / 60, left % 60);
            render_draw_text_face(RENDER_FONT_BODY_MEDIUM, cd, x + pad, yc, fs,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
            yc += (float)render_font_size(fs) + 8.0f * u;
            render_draw_text_face(RENDER_FONT_BODY,
                shell_str(SHELL_STR_THIS_SCREEN_UPDATES_BY_ITSELF_ONCE_YOU_APPROVE),
                x + pad, yc, xmb_font_scale(11.5f, u), XMB_ON_SURF_VAR_R,
                XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.85f);
        }
    }
    account_inline_key(x + pad, footer_y, "B", "Cancel", u, NULL);
}

static void
account_draw_confirm(struct playos_shell *s, float x, float y, float w,
                     float h, float u)
{
    struct shell_account_state *a = &s->account_ui;
    float radius = 18.0f * u;
    float pad = 28.0f * u;
    float yc = y + pad;
    float ts = xmb_font_scale(20.0f, u);
    float bs = xmb_font_scale(14.0f, u);
    char title[256];

    account_panel(x, y, w, h, radius, 1, u);
    snprintf(title, sizeof(title), "Unlink %s from %s?",
             a->account_name[0] ? a->account_name : "this account",
             s->profile_name[0] ? s->profile_name : "Player 1");
    render_draw_text_face_clipped(RENDER_FONT_DISPLAY_SEMIBOLD, title,
                                  x + pad, yc, ts, w - 2.0f * pad,
                                  XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
    yc += (float)render_font_size(ts) + 10.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_BODY,
        shell_str(SHELL_STR_THIS_REMOVES_THE_ACCOUNT_FROM_THIS_PROFILE_AND_R),
        x + pad, yc, bs, w - pad * 2.0f,
        XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.95f);
    yc += (float)render_font_size(bs) + 12.0f * u;
    render_draw_text_face(RENDER_FONT_BODY,
        shell_str(SHELL_STR_YOUR_SAVES_SETTINGS_AND_SCREENSHOTS_STAY_ON_THIS),
        x + pad, yc, bs, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
        XMB_ON_SURF_VAR_B, 0.90f);
    {
        float ic_y = y + h - pad - 28.0f * u;
        float kw = 0;
        account_inline_key(x + pad, ic_y, "A", "Confirm unlink", u, &kw);
        account_inline_key(x + pad + kw + 28.0f * u, ic_y, "B", "Cancel", u,
                           NULL);
    }
}

static void
account_draw_osk_progress(struct playos_shell *s, float x, float y, float w,
                          float h, float u)
{
    struct shell_account_state *a = &s->account_ui;
    float radius = 18.0f * u;
    float pad = 28.0f * u;
    float yc = y + pad;
    float ts = xmb_font_scale(20.0f, u);
    float ds = xmb_font_scale(14.0f, u);
    float ms = xmb_font_scale(12.0f, u);
    const char *step = (a->osk_purpose == ACK_OSK_EMAIL)
        ? "Step 1 of 2 - Email" : "Step 2 of 2 - Password";
    int password = a->osk_purpose == ACK_OSK_PASSWORD;

    account_panel(x, y, w, h, radius, 1, u);
    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                          shell_str(SHELL_STR_SIGN_IN_ON_THIS_DEVICE), x + pad, yc, ts,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    yc += (float)render_font_size(ts) + 8.0f * u;
    render_draw_text_face(RENDER_FONT_MONO, step, x + pad, yc, ms,
                          XMB_PRIMARY_R, XMB_PRIMARY_G, XMB_PRIMARY_B, 0.95f);
    yc += (float)render_font_size(ms) + 16.0f * u;
    render_draw_text_face(RENDER_FONT_BODY,
        password ? shell_str(SHELL_STR_ENTER_YOUR_PLAYOSUNIVERSE_PASSWORD_IT_IS_SENT_ON)
                 : shell_str(SHELL_STR_ENTER_THE_EMAIL_ADDRESS_FOR_YOUR_PLAYOSUNIVERSE),
        x + pad, yc, ds, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
        XMB_ON_SURF_VAR_B, 0.95f);
    yc += (float)render_font_size(ds) + 22.0f * u;
    render_draw_text_face(RENDER_FONT_BODY, shell_str(SHELL_STR_EMAIL), x + pad, yc, ms,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
    yc += (float)render_font_size(ms) + 4.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_MONO,
        a->email[0] ? a->email : shell_str(SHELL_STR_HYPHEN), x + pad, yc, ds, w - pad * 2.0f,
        XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    yc += (float)render_font_size(ds) + 18.0f * u;
    render_draw_text_face(RENDER_FONT_BODY, shell_str(SHELL_STR_PASSWORD), x + pad, yc, ms,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.90f);
    yc += (float)render_font_size(ms) + 4.0f * u;
    {
        char dots[24];
        size_t n = strlen(a->password);
        if (n > 16) n = 16;
        for (size_t i = 0; i < n; i++) dots[i] = '*';
        dots[n] = '\0';
        render_draw_text_face(RENDER_FONT_MONO, n ? dots : shell_str(SHELL_STR_HYPHEN), x + pad, yc,
                              ds, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
    }
    render_draw_text_face(RENDER_FONT_BODY,
        shell_str(SHELL_STR_USE_THE_ON_SCREEN_KEYBOARD_TO_ENTER_THIS_STEP),
        x + pad, y + h - pad - (float)render_font_size(ms),
        ms, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G, XMB_ON_SURF_VAR_B, 0.80f);
}

static void
account_draw_actions(struct playos_shell *s, float x, float y, float w,
                     float h, float u)
{
    (void)h;
    struct shell_account_state *a = &s->account_ui;
    struct account_action_desc acts[4];
    int n = account_actions(s, acts, 4);
    float gap = 10.0f * u;
    float row_h = 58.0f * u;
    float radius = 14.0f * u;
    float pad = 18.0f * u;
    float yc = y;

    for (int i = 0; i < n; i++) {
        int focused = (i == a->focus);
        float kx = x + pad + 16.0f * u;
        float ky = yc + row_h * 0.5f;
        float tscale = xmb_font_scale(17.0f, u);
        float dscale = xmb_font_scale(12.5f, u);
        float tpx = (float)render_font_size(tscale);

        account_panel(x, yc, w, row_h, radius, focused, u);
        account_keycap(kx, ky, 14.0f * u, acts[i].key, focused, u);
        render_draw_text_face(RENDER_FONT_BODY_MEDIUM, acts[i].title,
                              x + pad + 44.0f * u,
                              yc + row_h * 0.5f - tpx * 0.95f,
                              tscale, XMB_ON_SURF_R, XMB_ON_SURF_G,
                              XMB_ON_SURF_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY, acts[i].desc,
                                      x + pad + 44.0f * u,
                                      yc + row_h * 0.5f + 3.0f * u,
                                      dscale, w - pad * 2.0f - 44.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.92f);
        yc += row_h + gap;
    }
    if (n == 0) {
        account_panel(x, y, w, 120.0f * u, radius, 0, u);
        render_draw_text_face(RENDER_FONT_BODY,
                              shell_str(SHELL_STR_CHECKING_ACCOUNT_STATE),
                              x + pad, y + 44.0f * u, xmb_font_scale(15.0f, u),
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }
}

void
screen_account_draw(struct playos_shell *s)
{
    struct shell_account_state *a = &s->account_ui;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    float header_y, title_scale, title_px;
    float content_top, content_w, avail_h, gap;
    float left_w, right_w, left_x, right_x;
    const char *state_badge = "Not linked";
    const char *sub = "Your account on this device";
    int has_message;

    if (w <= 0.0f || h <= 0.0f)
        return;

    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);

    switch (a->phase) {
    case SHELL_ACCOUNT_PHASE_LINKED: state_badge = "Linked"; break;
    case SHELL_ACCOUNT_PHASE_REAUTH: state_badge = "Sign in again"; break;
    case SHELL_ACCOUNT_PHASE_CODE: state_badge = "Waiting for code"; break;
    case SHELL_ACCOUNT_PHASE_ERROR: state_badge = "Unavailable"; break;
    default: state_badge = "Not linked"; break;
    }

    header_y = safe_y + 74.0f * u;
    title_scale = xmb_font_scale(34.0f, u);
    title_px = (float)render_font_size(title_scale);
    {
        float sub_scale = xmb_font_scale(14.0f, u);
        float tw = render_text_width_face(RENDER_FONT_DISPLAY, "PlayOSUniverse",
                                          title_scale);
        float bs = xmb_font_scale(12.0f, u);
        float bp = (float)render_font_size(bs);
        float bw = render_text_width_face(RENDER_FONT_MONO, state_badge, bs);
        float bx = w - safe_x - bw;

        render_draw_text_face(RENDER_FONT_DISPLAY, shell_str(SHELL_STR_PLAYOSUNIVERSE), safe_x,
                              header_y, title_scale, XMB_ON_SURF_R,
                              XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
        render_draw_text_face_clipped(RENDER_FONT_BODY, sub,
                                      safe_x + tw + 20.0f * u,
                                      header_y + (title_px - (float)render_font_size(sub_scale)) * 0.72f,
                                      sub_scale, bx - 30.0f * u - (safe_x + tw + 20.0f * u),
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
        render_draw_text_face(RENDER_FONT_MONO, state_badge, bx,
                              header_y + (title_px - bp) * 0.72f, bs,
                              XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                              XMB_ON_SURF_VAR_B, 0.95f);
    }

    content_top = header_y + title_px + 22.0f * u;
    avail_h = (h - safe_y) - content_top;
    if (avail_h < 240.0f * u)
        avail_h = 240.0f * u;
    content_w = w - 2.0f * safe_x;
    gap = 22.0f * u;
    left_w = content_w * 0.30f;
    right_w = content_w - left_w - gap;
    left_x = safe_x;
    right_x = left_x + left_w + gap;

    account_draw_identity(s, left_x, content_top, left_w, avail_h, u);

    if (a->phase == SHELL_ACCOUNT_PHASE_CODE) {
        account_draw_code(s, right_x, content_top, right_w, avail_h, u);
    } else if (a->confirm_unlink) {
        account_draw_confirm(s, right_x, content_top, right_w, avail_h, u);
    } else if (a->osk_open) {
        account_draw_osk_progress(s, right_x, content_top, right_w, avail_h, u);
    } else {
        account_draw_actions(s, right_x, content_top, right_w, avail_h, u);
    }

    has_message = a->message[0] && s->elapsed_time < a->message_until;
    if (has_message) {
        float mscale = xmb_font_scale(13.0f, u);
        float mpx = (float)render_font_size(mscale);
        float my = content_top + avail_h - mpx - 52.0f * u;
        float r = a->message_error ? 0.96f : 0.45f;
        float g = a->message_error ? 0.55f : 0.90f;
        float b = a->message_error ? 0.55f : 0.72f;
        render_draw_rect_rounded(right_x, my - 8.0f * u, right_w,
                                 mpx + 16.0f * u, 10.0f * u, r, g, b, 0.10f);
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, a->message,
                                      right_x + 14.0f * u, my, mscale,
                                      right_w - 28.0f * u, r, g, b, 0.98f);
    }

    /* Global back key prompt (inline, since hint bars are retired). */
    if (a->phase != SHELL_ACCOUNT_PHASE_CODE && !a->confirm_unlink) {
        account_inline_key(right_x, content_top + avail_h - 20.0f * u,
                           "B", "Back", u, NULL);
    }
}

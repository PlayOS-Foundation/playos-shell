/**
 * screen_account_register.c - PlayOSUniverse on-device registration wizard
 * (Sprint 101)
 *
 * Email → Username → Password → Confirm → Review → Create, entirely on the
 * device with the OSK. Uses libplayos playos_account_register(), which creates
 * a player-only account through accountd and links the profile.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_tokens.h"
#include "xmb_ui.h"

#include "playos/playos_account.h"
#include "playos/playos_input.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define REG_OSK_EMAIL     0
#define REG_OSK_USERNAME  1
#define REG_OSK_PASSWORD  2
#define REG_OSK_CONFIRM   3

static const char *reg_profile_id(const struct playos_shell *s)
{
    return (s && s->profile_id[0]) ? s->profile_id : "default";
}

static const char *reg_error_text(int rc)
{
    switch (rc) {
    case -ENOTSUP: return "Account creation is unavailable on this device";
    case -EACCES: return "The identity service rejected the request";
    case -EAGAIN: return "Too many attempts; try again shortly";
    case -EEXIST: return "That email or username is already registered";
    case -EBUSY: return "Another account operation is in progress";
    case -ENETUNREACH: return "Offline - check the network";
    case -ETIMEDOUT: return "The account service timed out; try again";
    case -EINVAL: return "Check the email, username and password";
    case -EIO: return "Account created, but linking failed - use Sign in on this device";
    default: return "Could not create the account; try again";
    }
}

static void reg_zero_password(struct shell_account_register_state *r)
{
    volatile char *p1 = r->password;
    volatile char *p2 = r->confirm;
    for (size_t i = 0; i < sizeof(r->password); i++) p1[i] = 0;
    for (size_t i = 0; i < sizeof(r->confirm); i++) p2[i] = 0;
}

static int reg_email_valid(const char *email)
{
    const char *at = strchr(email, '@');
    if (!email || !email[0] || !at || at == email || !at[1])
        return 0;
    if (strchr(at + 1, '@'))
        return 0;
    if (!strchr(at + 1, '.'))
        return 0;
    return 1;
}

static int reg_username_valid(const char *name)
{
    size_t len = strlen(name);
    if (len < 3 || len > 32)
        return 0;
    if (!((name[0] >= 'a' && name[0] <= 'z') ||
          (name[0] >= '0' && name[0] <= '9')))
        return 0;
    for (size_t i = 1; i < len; i++) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static void reg_suggest_username(const char *email, char *out, size_t outsz)
{
    size_t n = 0;
    const char *at = strchr(email, '@');
    size_t limit = at ? (size_t)(at - email) : strlen(email);

    for (size_t i = 0; i < limit && n + 1 < outsz && n < 32; i++) {
        char c = email[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '.' || c == '_' || c == '-') {
            if (n == 0 && !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
                continue;
            out[n++] = c;
        } else if (n > 0) {
            out[n++] = '_';
        }
    }
    if (n == 0) {
        snprintf(out, outsz, "player");
        return;
    }
    while (n > 0 && (out[n - 1] == '.' || out[n - 1] == '_' ||
                     out[n - 1] == '-'))
        n--;
    if (n < 3) {
        const char *suffix = "player";
        for (size_t i = 0; suffix[i] && n + 1 < outsz && n < 32; i++)
            out[n++] = suffix[i];
    }
    out[n] = '\0';
}

static void reg_open_osk(struct playos_shell *s, int field)
{
    struct shell_account_register_state *r = &s->account_reg_ui;
    PlayOSTextRequest req;

    if (!playos_input_text_supported()) {
        snprintf(r->error, sizeof(r->error),
                 "On-screen keyboard unavailable");
        return;
    }
    req.prompt = "";
    req.max_len = 0;
    req.masked = 0;
    if (field == REG_OSK_EMAIL) {
        req.prompt = "PlayOSUniverse email";
        req.max_len = sizeof(r->email) - 1;
    } else if (field == REG_OSK_USERNAME) {
        req.prompt = "Username (3-32: a-z 0-9 . _ -)";
        req.max_len = sizeof(r->username) - 1;
    } else if (field == REG_OSK_PASSWORD) {
        req.prompt = "Password (at least 10 characters)";
        req.max_len = sizeof(r->password) - 1;
        req.masked = 1;
    } else {
        req.prompt = "Confirm password";
        req.max_len = sizeof(r->confirm) - 1;
        req.masked = 1;
    }
    r->osk_field = field;
    if (playos_input_request_text(&req) != 0) {
        snprintf(r->error, sizeof(r->error),
                 "On-screen keyboard unavailable");
        return;
    }
    r->osk_open = 1;
    r->error[0] = '\0';
}

static void reg_handle_osk(struct playos_shell *s)
{
    struct shell_account_register_state *r = &s->account_reg_ui;
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            if (r->osk_field == REG_OSK_EMAIL)
                snprintf(r->email, sizeof(r->email), "%.127s", ev.text);
            else if (r->osk_field == REG_OSK_USERNAME)
                snprintf(r->username, sizeof(r->username), "%.64s", ev.text);
            else if (r->osk_field == REG_OSK_PASSWORD)
                snprintf(r->password, sizeof(r->password), "%.127s", ev.text);
            else if (r->osk_field == REG_OSK_CONFIRM)
                snprintf(r->confirm, sizeof(r->confirm), "%.127s", ev.text);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            int field = r->osk_field;
            if (field == REG_OSK_EMAIL) {
                snprintf(r->email, sizeof(r->email), "%.127s", ev.text);
                r->osk_open = 0;
                r->osk_field = -1;
                if (!reg_email_valid(r->email)) {
                    snprintf(r->error, sizeof(r->error),
                             "Enter a valid email address");
                    return;
                }
                reg_suggest_username(r->email, r->username,
                                     sizeof(r->username));
                r->step = SHELL_REG_STEP_USERNAME;
                r->error[0] = '\0';
            } else if (field == REG_OSK_USERNAME) {
                snprintf(r->username, sizeof(r->username), "%.64s", ev.text);
                r->osk_open = 0;
                r->osk_field = -1;
                if (!reg_username_valid(r->username)) {
                    snprintf(r->error, sizeof(r->error),
                             "Use 3-32 lowercase letters, digits, dots, dashes or underscores");
                    return;
                }
                r->step = SHELL_REG_STEP_PASSWORD;
                r->error[0] = '\0';
            } else if (field == REG_OSK_PASSWORD) {
                snprintf(r->password, sizeof(r->password), "%.127s", ev.text);
                r->osk_open = 0;
                r->osk_field = -1;
                if (strlen(r->password) < 10) {
                    snprintf(r->error, sizeof(r->error),
                             "Use a password of at least 10 characters");
                    return;
                }
                r->step = SHELL_REG_STEP_CONFIRM;
                r->error[0] = '\0';
            } else if (field == REG_OSK_CONFIRM) {
                snprintf(r->confirm, sizeof(r->confirm), "%.127s", ev.text);
                r->osk_open = 0;
                r->osk_field = -1;
                if (strcmp(r->password, r->confirm) != 0) {
                    snprintf(r->error, sizeof(r->error),
                             "Passwords do not match - try again");
                    return;
                }
                r->step = SHELL_REG_STEP_REVIEW;
                r->review_focus = 4;
                r->error[0] = '\0';
            }
        } else {
            if (r->osk_field == REG_OSK_PASSWORD ||
                r->osk_field == REG_OSK_CONFIRM) {
                if (r->osk_field == REG_OSK_PASSWORD) {
                    volatile char *p = r->password;
                    for (size_t i = 0; i < sizeof(r->password); i++) p[i] = 0;
                } else {
                    volatile char *p = r->confirm;
                    for (size_t i = 0; i < sizeof(r->confirm); i++) p[i] = 0;
                }
            }
            r->osk_open = 0;
            r->osk_field = -1;
        }
    }
}

void
screen_account_register_enter(struct playos_shell *s)
{
    shell_account_register_state_reset(&s->account_reg_ui);
    s->account_reg_ui.step = SHELL_REG_STEP_EMAIL;
    s->account_reg_ui.review_focus = 4;
    s->account_reg_ui.osk_field = -1;
}

bool
screen_account_register_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

static void reg_submit(struct playos_shell *s)
{
    struct shell_account_register_state *r = &s->account_reg_ui;
    int rc;

    r->step = SHELL_REG_STEP_SUBMITTING;
    r->submit_pending = 1;
    r->error[0] = '\0';
    if (!r->terms) {
        r->step = SHELL_REG_STEP_REVIEW;
        r->review_focus = 3;
        snprintf(r->error, sizeof(r->error),
                 "Accept the terms before creating your account");
        r->submit_pending = 0;
        return;
    }
    (void)rc;
}

static void reg_do_submit(struct playos_shell *s)
{
    struct shell_account_register_state *r = &s->account_reg_ui;
    int rc = playos_account_register(reg_profile_id(s), r->email, r->username,
                                     r->password);
    reg_zero_password(r);
    r->confirm[0] = '\0';
    if (rc == 0) {
        shell_toast_push(s, shell_str(SHELL_STR_ACCOUNT_CREATED_AND_LINKED), 3.0);
        shell_switch_screen(s, SCREEN_ACCOUNT);
    } else {
        r->step = SHELL_REG_STEP_REVIEW;
        r->review_focus = 4;
        snprintf(r->error, sizeof(r->error), "%s", reg_error_text(rc));
    }
}

void
screen_account_register_update(struct playos_shell *s)
{
    struct shell_account_register_state *r = &s->account_reg_ui;

    if (s->is_suspended)
        return;
    if (r->osk_open) {
        reg_handle_osk(s);
        return;
    }
    if (r->step == SHELL_REG_STEP_SUBMITTING) {
        if (r->submit_pending) {
            r->submit_pending = 0;
            return;
        }
        reg_do_submit(s);
        return;
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_ui_tone_play(s, SHELL_TONE_BACK);
        r->error[0] = '\0';
        switch (r->step) {
        case SHELL_REG_STEP_EMAIL:
            shell_switch_screen(s, SCREEN_ACCOUNT);
            return;
        case SHELL_REG_STEP_USERNAME:
            r->step = SHELL_REG_STEP_EMAIL;
            reg_open_osk(s, REG_OSK_EMAIL);
            return;
        case SHELL_REG_STEP_PASSWORD:
            r->step = SHELL_REG_STEP_USERNAME;
            return;
        case SHELL_REG_STEP_CONFIRM:
            r->step = SHELL_REG_STEP_PASSWORD;
            return;
        case SHELL_REG_STEP_REVIEW:
            r->step = SHELL_REG_STEP_CONFIRM;
            return;
        default:
            return;
        }
    }

    switch (r->step) {
    case SHELL_REG_STEP_EMAIL:
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
            reg_open_osk(s, REG_OSK_EMAIL);
        break;
    case SHELL_REG_STEP_USERNAME:
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (!reg_username_valid(r->username)) {
                snprintf(r->error, sizeof(r->error),
                         "Use 3-32 lowercase letters, digits, dots, dashes or underscores");
                reg_open_osk(s, REG_OSK_USERNAME);
                return;
            }
            r->error[0] = '\0';
            r->step = SHELL_REG_STEP_PASSWORD;
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
            shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            reg_open_osk(s, REG_OSK_USERNAME);
        }
        break;
    case SHELL_REG_STEP_PASSWORD:
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
            reg_open_osk(s, REG_OSK_PASSWORD);
        break;
    case SHELL_REG_STEP_CONFIRM:
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH))
            reg_open_osk(s, REG_OSK_CONFIRM);
        break;
    case SHELL_REG_STEP_REVIEW: {
        if (r->review_focus < 0)
            r->review_focus = 0;
        if (r->review_focus > 4)
            r->review_focus = 4;
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            r->review_focus = (r->review_focus + 4) % 5;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            r->review_focus = (r->review_focus + 1) % 5;
            shell_ui_tone_play(s, SHELL_TONE_MOVE);
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            if (r->review_focus == 0) {
                r->step = SHELL_REG_STEP_EMAIL;
                reg_open_osk(s, REG_OSK_EMAIL);
            } else if (r->review_focus == 1) {
                r->step = SHELL_REG_STEP_USERNAME;
                reg_open_osk(s, REG_OSK_USERNAME);
            } else if (r->review_focus == 2) {
                r->step = SHELL_REG_STEP_PASSWORD;
                reg_open_osk(s, REG_OSK_PASSWORD);
            } else if (r->review_focus == 3) {
                r->terms = !r->terms;
                r->error[0] = '\0';
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
            } else {
                shell_ui_tone_play(s, SHELL_TONE_CONFIRM);
                reg_submit(s);
            }
        }
        break;
    }
    default:
        break;
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static void
reg_panel(float x, float y, float w, float h, float radius, int focused,
          float u)
{
    render_draw_rect_rounded(x, y, w, h, radius,
                             focused ? XMB_SURF_CONT_R : XMB_SURF_LOW_R,
                             focused ? XMB_SURF_CONT_G : XMB_SURF_LOW_G,
                             focused ? XMB_SURF_CONT_B : XMB_SURF_LOW_B,
                             focused ? 0.90f : 0.80f);
    render_draw_rect_rounded_lines(x, y, w, h, radius,
                                   (focused ? 2.0f : 1.0f) * u,
                                   focused ? XMB_FOCUS_R : XMB_OUTLINE_VAR_R,
                                   focused ? XMB_FOCUS_G : XMB_OUTLINE_VAR_G,
                                   focused ? XMB_FOCUS_B : XMB_OUTLINE_VAR_B,
                                   focused ? 0.95f : 0.75f);
    if (focused)
        xmb_draw_selection_backfill(x + 2.0f * u, y + 2.0f * u,
                                    w - 4.0f * u, h - 4.0f * u, radius, u);
}

static void
reg_keycap(float cx, float cy, float r, const char *key, int focused, float u)
{
    float ks = xmb_font_scale(13.0f, u);
    float kp = (float)render_font_size(ks);
    float kw = render_text_width_face(RENDER_FONT_MONO, key, ks);

    render_draw_circle(cx, cy, r,
                       focused ? XMB_PRIMARY_R : XMB_SURF_HIGH_R,
                       focused ? XMB_PRIMARY_G : XMB_SURF_HIGH_G,
                       focused ? XMB_PRIMARY_B : XMB_SURF_HIGH_B,
                       focused ? 0.95f : 0.80f);
    render_draw_circle_lines(cx, cy, r, XMB_FOCUS_R, XMB_FOCUS_G, XMB_FOCUS_B,
                             focused ? 0.95f : 0.45f);
    render_draw_text_face(RENDER_FONT_MONO, key, cx - kw * 0.5f,
                          cy - kp * 0.5f, ks,
                          focused ? XMB_BG_DEEP_R : XMB_ON_SURF_R,
                          focused ? XMB_BG_DEEP_G : XMB_ON_SURF_G,
                          focused ? XMB_BG_DEEP_B : XMB_ON_SURF_B, 1.0f);
}

static void
reg_inline_key(float x, float y, const char *key, const char *label, float u,
               float *out_w)
{
    float ks = xmb_font_scale(12.0f, u);
    float ls = xmb_font_scale(13.0f, u);
    float lw = render_text_width_face(RENDER_FONT_BODY_MEDIUM, label, ls);
    float r = 12.0f * u;

    reg_keycap(x + r, y + r, r, key, 0, u);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, label,
                          x + r * 2.0f + 8.0f * u,
                          y + r - (float)render_font_size(ls) * 0.5f,
                          ls, XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (out_w)
        *out_w = r * 2.0f + 8.0f * u + lw;
    (void)ks;
}

static void
reg_draw_progress(float x, float y, float w, int step, float u)
{
    static const char *const labels[4] = { "Email", "Username", "Password", "Review" };
    int current = 0;
    float seg_w = (w - 3.0f * 18.0f * u) / 4.0f;
    float xs = x;

    if (step == SHELL_REG_STEP_USERNAME) current = 1;
    else if (step == SHELL_REG_STEP_PASSWORD || step == SHELL_REG_STEP_CONFIRM) current = 2;
    else if (step == SHELL_REG_STEP_REVIEW || step == SHELL_REG_STEP_SUBMITTING) current = 3;
    else current = 0;

    for (int i = 0; i < 4; i++) {
        int active = (i == current);
        int done = (i < current);
        float ks = xmb_font_scale(11.5f, u);
        float kp = (float)render_font_size(ks);
        float lw = render_text_width_face(RENDER_FONT_MONO, labels[i], ks);
        float bar_w = seg_w;
        render_draw_rect_rounded(xs, y, bar_w, 4.0f * u, 2.0f * u,
                                 active ? XMB_PRIMARY_R : (done ? XMB_GLOW_CYAN_R : XMB_SURF_HIGH_R),
                                 active ? XMB_PRIMARY_G : (done ? XMB_GLOW_CYAN_G : XMB_SURF_HIGH_G),
                                 active ? XMB_PRIMARY_B : (done ? XMB_GLOW_CYAN_B : XMB_SURF_HIGH_B),
                                 active ? 0.95f : (done ? 0.70f : 0.55f));
        render_draw_text_face(RENDER_FONT_MONO, labels[i], xs, y + 12.0f * u,
                              ks, active ? XMB_ON_SURF_R : XMB_ON_SURF_VAR_R,
                              active ? XMB_ON_SURF_G : XMB_ON_SURF_VAR_G,
                              active ? XMB_ON_SURF_B : XMB_ON_SURF_VAR_B,
                              active ? 1.0f : 0.80f);
        (void)kp; (void)lw;
        xs += bar_w + 18.0f * u;
    }
}

static void
reg_draw_field_row(float x, float y, float w, const char *label,
                   const char *value, int masked, float u)
{
    float ls = xmb_font_scale(12.0f, u);
    float vs = xmb_font_scale(16.0f, u);
    float lpx = (float)render_font_size(ls);
    char shown[160];

    render_draw_text_face(RENDER_FONT_BODY, label, x, y, ls,
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);
    if (masked && value && value[0]) {
        size_t n = strlen(value);
        if (n > 16) n = 16;
        for (size_t i = 0; i < n; i++) shown[i] = '*';
        shown[n] = '\0';
    } else {
        snprintf(shown, sizeof(shown), "%s", value && value[0] ? value : "-");
    }
    render_draw_text_face_clipped(RENDER_FONT_MONO, shown, x, y + lpx + 4.0f * u,
                                  vs, w, XMB_ON_SURF_R, XMB_ON_SURF_G,
                                  XMB_ON_SURF_B, 1.0f);
}

static const char *
reg_step_title(int step)
{
    switch (step) {
    case SHELL_REG_STEP_EMAIL: return "What's your email?";
    case SHELL_REG_STEP_USERNAME: return "Choose a username";
    case SHELL_REG_STEP_PASSWORD: return "Create a password";
    case SHELL_REG_STEP_CONFIRM: return "Confirm your password";
    case SHELL_REG_STEP_REVIEW: return "Review and create";
    case SHELL_REG_STEP_SUBMITTING: return "Creating your account...";
    default: return "Create a PlayOSUniverse account";
    }
}

static const char *
reg_step_desc(int step)
{
    switch (step) {
    case SHELL_REG_STEP_EMAIL:
        return "We'll use this email to sign in and link your PlayOS devices.";
    case SHELL_REG_STEP_USERNAME:
        return "This is the account name shown on your profile. You can keep the suggestion or change it.";
    case SHELL_REG_STEP_PASSWORD:
        return "Use at least 10 characters. The password is sent once and never stored on the device.";
    case SHELL_REG_STEP_CONFIRM:
        return "Type the same password again to make sure there are no typos.";
    case SHELL_REG_STEP_REVIEW:
        return "Check your details. This creates a Player account - no admin or publisher access.";
    case SHELL_REG_STEP_SUBMITTING:
        return "Talking to PlayOSUniverse. This can take a few seconds...";
    default:
        return "";
    }
}

static void
reg_draw_review_row(float x, float y, float w, float h, const char *key,
                    const char *title, const char *value, int focused,
                    int is_toggle, int toggle_on, float u)
{
    float pad = 16.0f * u;
    float ks = xmb_font_scale(12.5f, u);
    float ts = xmb_font_scale(15.0f, u);
    float vs = xmb_font_scale(13.0f, u);

    reg_panel(x, y, w, h, 12.0f * u, focused, u);
    if (key && key[0])
        reg_keycap(x + pad + 12.0f * u, y + h * 0.5f, 11.0f * u, key, focused, u);
    render_draw_text_face(RENDER_FONT_BODY_MEDIUM, title,
                          x + pad + (key && key[0] ? 34.0f * u : 0.0f),
                          y + h * 0.5f - (float)render_font_size(ts) * 0.95f,
                          ts, XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    if (is_toggle) {
        float sw = 42.0f * u, sh = 22.0f * u;
        float sx = x + w - pad - sw;
        float sy = y + (h - sh) * 0.5f;
        float knob = sh - 6.0f * u;
        float kx = toggle_on ? sx + sw - knob - 3.0f * u : sx + 3.0f * u;
        render_draw_rect_rounded(sx, sy, sw, sh, sh * 0.5f,
                                 toggle_on ? XMB_PRIMARY_R : XMB_SURF_HIGH_R,
                                 toggle_on ? XMB_PRIMARY_G : XMB_SURF_HIGH_G,
                                 toggle_on ? XMB_PRIMARY_B : XMB_SURF_HIGH_B,
                                 toggle_on ? 0.92f : 0.75f);
        if (!toggle_on)
            render_draw_rect_rounded_lines(sx, sy, sw, sh, sh * 0.5f, 1.0f * u,
                                           XMB_OUTLINE_VAR_R, XMB_OUTLINE_VAR_G,
                                           XMB_OUTLINE_VAR_B, 0.85f);
        render_draw_circle(kx + knob * 0.5f, sy + sh * 0.5f, knob * 0.5f,
                           toggle_on ? XMB_BG_DEEP_R : XMB_ON_SURF_VAR_R,
                           toggle_on ? XMB_BG_DEEP_G : XMB_ON_SURF_VAR_G,
                           toggle_on ? XMB_BG_DEEP_B : XMB_ON_SURF_VAR_B, 0.95f);
    } else if (value) {
        render_draw_text_face_clipped(RENDER_FONT_MONO, value,
                                      x + pad + (key && key[0] ? 34.0f * u : 0.0f),
                                      y + h * 0.5f + 2.0f * u, vs,
                                      w - pad * 2.0f - 34.0f * u - 50.0f * u,
                                      XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                      XMB_ON_SURF_VAR_B, 0.95f);
    }
    (void)ks;
}

void
screen_account_register_draw(struct playos_shell *s)
{
    struct shell_account_register_state *r = &s->account_reg_ui;
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u, safe_x, safe_y;
    float header_y, title_scale, title_px;
    float card_w, card_x, card_y, card_h;
    float pad, yc;
    float ts, ds, ms;

    if (w <= 0.0f || h <= 0.0f)
        return;
    u = h / 720.0f;
    safe_x = XMB_SAFE_X * u;
    safe_y = XMB_SAFE_Y * u;

    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);

    header_y = safe_y + 74.0f * u;
    title_scale = xmb_font_scale(34.0f, u);
    title_px = (float)render_font_size(title_scale);
    render_draw_text_face(RENDER_FONT_DISPLAY,
                          shell_str(SHELL_STR_CREATE_A_PLAYOSUNIVERSE_ACCOUNT),
                          safe_x, header_y, title_scale,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    render_draw_text_face(RENDER_FONT_BODY,
                          shell_str(SHELL_STR_ON_DEVICE_REGISTRATION_NO_BROWSER_NEEDED),
                          safe_x, header_y + title_px * 0.82f,
                          xmb_font_scale(14.0f, u),
                          XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                          XMB_ON_SURF_VAR_B, 0.95f);

    card_w = (w - 2.0f * safe_x) * 0.62f;
    if (card_w < 520.0f * u)
        card_w = w - 2.0f * safe_x;
    card_x = safe_x + ((w - 2.0f * safe_x) - card_w) * 0.5f;
    card_y = header_y + title_px * 1.35f;
    card_h = (h - safe_y) - card_y;

    reg_draw_progress(card_x, card_y, card_w, r->step, u);
    card_y += 44.0f * u;
    card_h = (h - safe_y) - card_y;
    if (card_h < 240.0f * u)
        card_h = 240.0f * u;

    reg_panel(card_x, card_y, card_w, card_h, 18.0f * u, 1, u);
    pad = 28.0f * u;
    yc = card_y + pad;
    ts = xmb_font_scale(24.0f, u);
    ds = xmb_font_scale(14.0f, u);
    ms = xmb_font_scale(12.5f, u);

    render_draw_text_face(RENDER_FONT_DISPLAY_SEMIBOLD,
                          reg_step_title(r->step), card_x + pad, yc, ts,
                          XMB_ON_SURF_R, XMB_ON_SURF_G, XMB_ON_SURF_B, 1.0f);
    yc += (float)render_font_size(ts) + 8.0f * u;
    render_draw_text_face_clipped(RENDER_FONT_BODY, reg_step_desc(r->step),
                                  card_x + pad, yc, ds, card_w - pad * 2.0f,
                                  XMB_ON_SURF_VAR_R, XMB_ON_SURF_VAR_G,
                                  XMB_ON_SURF_VAR_B, 0.95f);
    yc += (float)render_font_size(ds) * 1.6f + 14.0f * u;

    if (r->step == SHELL_REG_STEP_EMAIL) {
        reg_draw_field_row(card_x + pad, yc, card_w - pad * 2.0f,
                           "Email", r->email, 0, u);
    } else if (r->step == SHELL_REG_STEP_USERNAME) {
        reg_draw_field_row(card_x + pad, yc, card_w - pad * 2.0f,
                           "Email", r->email, 0, u);
        yc += 66.0f * u;
        reg_draw_field_row(card_x + pad, yc, card_w - pad * 2.0f,
                           "Username", r->username, 0, u);
    } else if (r->step == SHELL_REG_STEP_PASSWORD) {
        yc = card_y + card_h * 0.50f;
        reg_draw_field_row(card_x + pad, yc, card_w - pad * 2.0f,
                           "Password", r->password, 1, u);
    } else if (r->step == SHELL_REG_STEP_CONFIRM) {
        yc = card_y + card_h * 0.50f;
        reg_draw_field_row(card_x + pad, yc, card_w - pad * 2.0f,
                           "Confirm password", r->confirm, 1, u);
    } else if (r->step == SHELL_REG_STEP_REVIEW ||
               r->step == SHELL_REG_STEP_SUBMITTING) {
        float row_h = 42.0f * u;
        float row_gap = 8.0f * u;
        float rx = card_x + pad;
        float rw = card_w - pad * 2.0f;
        float ry = yc;
        for (int i = 0; i < 5; i++) {
            int focused = (r->review_focus == i) &&
                          r->step == SHELL_REG_STEP_REVIEW;
            if (i == 0)
                reg_draw_review_row(rx, ry, rw, row_h, focused ? "A" : "",
                                    "Email", r->email, focused, 0, 0, u);
            else if (i == 1)
                reg_draw_review_row(rx, ry, rw, row_h, focused ? "A" : "",
                                    "Username", r->username, focused, 0, 0, u);
            else if (i == 2)
                reg_draw_review_row(rx, ry, rw, row_h, focused ? "A" : "",
                                    "Password", r->password, focused, 0, 0, u);
            else if (i == 3)
                reg_draw_review_row(rx, ry, rw, row_h, focused ? "A" : "",
                                    "Accept terms - Player account only",
                                    NULL, focused, 1, r->terms, u);
            else
                reg_draw_review_row(rx, ry, rw, row_h, focused ? "A" : "",
                                    "Create account", NULL, focused, 0, 0, u);
            ry += row_h + row_gap;
        }
    }

    if (r->error[0]) {
        float ey = card_y + card_h - pad - (float)render_font_size(ms) - 44.0f * u;
        render_draw_text_face_clipped(RENDER_FONT_BODY_MEDIUM, r->error,
                                      card_x + pad, ey, ms,
                                      card_w - pad * 2.0f,
                                      0.96f, 0.55f, 0.55f, 0.98f);
    }

    {
        float prompt_y = card_y + card_h - pad - 22.0f * u;
        float kw = 0;
        if (r->step == SHELL_REG_STEP_EMAIL) {
            reg_inline_key(card_x + pad, prompt_y, "A", "Enter email", u, &kw);
            reg_inline_key(card_x + pad + kw + 24.0f * u, prompt_y, "B",
                           "Back", u, NULL);
        } else if (r->step == SHELL_REG_STEP_USERNAME) {
            reg_inline_key(card_x + pad, prompt_y, "A", "Continue", u, &kw);
            reg_inline_key(card_x + pad + kw + 24.0f * u, prompt_y, "Y",
                           "Change username", u, &kw);
            reg_inline_key(card_x + pad + kw + 24.0f * u, prompt_y, "B",
                           "Back", u, NULL);
        } else if (r->step == SHELL_REG_STEP_PASSWORD ||
                   r->step == SHELL_REG_STEP_CONFIRM) {
            reg_inline_key(card_x + pad, prompt_y, "A", "Enter password", u, &kw);
            reg_inline_key(card_x + pad + kw + 24.0f * u, prompt_y, "B",
                           "Back", u, NULL);
        } else if (r->step == SHELL_REG_STEP_REVIEW) {
            reg_inline_key(card_x + pad, prompt_y, "A", "Select", u, &kw);
            reg_inline_key(card_x + pad + kw + 24.0f * u, prompt_y, "B",
                           "Back", u, NULL);
        } else if (r->step == SHELL_REG_STEP_SUBMITTING) {
            render_draw_text_face(RENDER_FONT_MONO, shell_str(SHELL_STR_PLEASE_WAIT),
                                  card_x + pad, prompt_y + 8.0f * u, ms,
                                  XMB_PRIMARY_R, XMB_PRIMARY_G,
                                  XMB_PRIMARY_B, 0.95f);
        }
    }
}

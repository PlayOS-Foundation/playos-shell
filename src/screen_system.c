/**
 * screen_system.c — System category actions and confirm overlays (Sprint 29)
 *
 * The System items live on the Media Bar root; this module owns their actions
 * and the power/update confirms that used to be part of the Settings System tab.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "media_bar_theme.h"

#include "playos/playos_logging.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <stdio.h>
#include <string.h>

void
screen_system_activate(struct playos_shell *s, int item)
{
    switch (item) {
    case 0: /* Check for Update */
        s->update_error[0] = '\0';
        if (settings_scan_update_bundle(s)) {
            const char *base = strrchr(s->update_bundle_path, '/');
            base = base ? base + 1 : s->update_bundle_path;
            char msg[256];
            snprintf(msg, sizeof(msg), "Update found: %.220s", base);
            shell_set_toast(s, msg);
        } else {
            shell_set_toast(s, "No update found (place .playosb in /data/updates)");
        }
        break;
    case 1: /* Apply Update */
        s->update_error[0] = '\0';
        if (!s->update_bundle_found) {
            shell_set_toast(s, "No bundle selected");
            break;
        }
        s->update_in_progress = true;
        s->update_ready = false;
        s->update_percent = 0;
        snprintf(s->update_step, sizeof(s->update_step), "Applying update...");
        shell_set_toast(s, "Applying update...");
#ifdef PLAYOS_TRUSTED_IPC
        if (playos_trusted_apply_update(s->update_bundle_path) != 0) {
            s->update_in_progress = false;
            shell_set_toast(s, "Update failed");
        }
#else
        PLAYOS_LOG_W("shell", "system: apply update requested (no trusted IPC)");
        s->update_in_progress = false;
        shell_set_toast(s, "Update failed");
#endif
        break;
    case 2: /* Restart to Apply */
        if (s->update_ready)
            s->update_restart_confirm = true;
        else
            shell_set_toast(s, "No update ready to apply");
        break;
    case 3: /* Install PlayOS */
        if (!s->install_payload_present)
            s->install_payload_present = settings_install_payload_present(s);
        if (s->install_payload_present) {
            shell_switch_screen(s, SCREEN_INSTALLER);
        } else {
            shell_set_toast(s, "No install payload found");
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
    case 6: /* Screenshots */
        shell_switch_screen(s, SCREEN_GALLERY);
        break;
    case 7: /* Date & Time (Sprint 47) */
        shell_switch_screen(s, SCREEN_TIME);
        break;

    default:
        break;
    }
}

void
screen_system_update_modal(struct playos_shell *s)
{
    if (s->update_restart_confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
#ifdef PLAYOS_TRUSTED_IPC
            PLAYOS_LOG_I("shell", "system: restart to apply confirmed");
            playos_trusted_reboot(-1);
#else
            s->update_restart_confirm = false;
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->update_restart_confirm = false;
        }
        return;
    }

    if (s->power_confirm) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
#ifdef PLAYOS_TRUSTED_IPC
            if (s->settings_power_cursor == 1) {
                PLAYOS_LOG_I("shell", "power: reboot confirmed");
                playos_trusted_reboot(-1);
            } else {
                PLAYOS_LOG_I("shell", "power: power-off confirmed");
                playos_trusted_shutdown(-1);
            }
#else
            s->power_confirm = false;
#endif
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
            s->power_confirm = false;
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
        break;
    case 2: /* Power Off */
        s->settings_power_cursor = 2;
        s->power_confirm = true;
        break;
    default:
        break;
    }
}

void
screen_system_draw_modal(struct playos_shell *s)
{
    const struct media_bar_theme *t = media_bar_theme_get();
    int w = s->output_width;
    int h = s->output_height;
    float base = (float)h / 240.0f * s->dpi_scale;
    const char *title;
    const char *body = "A: Confirm    B: Cancel";

    if (!s->power_confirm && !s->update_restart_confirm)
        return;

    if (s->update_restart_confirm) {
        title = "Restart to apply update?";
    } else if (s->settings_power_cursor == 1) {
        title = "Restart PlayOS?";
    } else {
        title = "Power off PlayOS?";
    }

    render_draw_rect(0, 0, (float)w, (float)h,
                     t->bg_r, t->bg_g, t->bg_b, 0.72f);
    float bw = (float)w * 0.52f;
    float bh = (float)h * 0.24f;
    float bx = ((float)w - bw) * 0.5f;
    float by = ((float)h - bh) * 0.5f;
    render_draw_rect(bx, by, bw, bh, 0.06f, 0.09f, 0.16f, 0.97f);
    render_draw_rect(bx, by, bw, base * 0.8f,
                     t->accent_r, t->accent_g, t->accent_b, 0.95f);
    render_draw_text_bold(title, bx + base * 3.0f, by + base * 3.0f,
                     base * 0.85f, t->text_r, t->text_g, t->text_b, 1.0f);
    render_draw_text(body, bx + base * 3.0f, by + bh - base * 5.0f,
                     base * 0.48f, t->dim_r, t->dim_g, t->dim_b, 1.0f);
}

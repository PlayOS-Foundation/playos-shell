/**
 * hud_model.c — S60 pure top-HUD model (no raylib)
 *
 * SPDX-License-Identifier: MIT
 */

#include "hud_model.h"
#include "playos/playos_power.h"

#include <stdio.h>
#include <string.h>

const char *
hud_perf_name(int profile)
{
    switch (profile) {
    case PLAYOS_PERF_POWER_SAVE:  return "Power Save";
    case PLAYOS_PERF_PERFORMANCE: return "Performance";
    case PLAYOS_PERF_BALANCED:
    default:                      return "Balanced";
    }
}

const char *
hud_thermal_name(int thermal)
{
    switch (thermal) {
    case PLAYOS_THERMAL_WARM:     return "Warm";
    case PLAYOS_THERMAL_HOT:      return "Hot";
    case PLAYOS_THERMAL_CRITICAL: return "Critical";
    case PLAYOS_THERMAL_NORMAL:
    default:                      return "Normal";
    }
}

static void
push_slot(struct hud_slot *slots, int *count, int max, int id,
          const char *text, int priority)
{
    if (*count >= max || !text || !text[0])
        return;
    struct hud_slot *sl = &slots[*count];
    sl->id = id;
    sl->priority = priority;
    snprintf(sl->text, sizeof(sl->text), "%s", text);
    (*count)++;
}

static void
format_network(const struct hud_input *in, char *out, size_t out_sz)
{
    const char *st = in->net_state ? in->net_state : "";
    if (strcmp(st, "connected") == 0) {
        if (in->net_ssid && in->net_ssid[0])
            snprintf(out, out_sz, "%s", in->net_ssid);
        else
            snprintf(out, out_sz, "Connected");
    } else if (strcmp(st, "connecting") == 0) {
        snprintf(out, out_sz, "Connecting");
    } else if (strcmp(st, "failed") == 0) {
        snprintf(out, out_sz, "Failed");
    } else if (st[0]) {
        snprintf(out, out_sz, "%s", st);
    } else {
        snprintf(out, out_sz, "Offline");
    }
}

void
hud_model_build(const struct hud_input *in, struct hud_model *out)
{
    if (!in || !out)
        return;

    memset(out, 0, sizeof(*out));
    if (in->status_mode == 2)   /* OFF */
        return;

    const bool compact = (in->status_mode == 1);

    /* Left cluster: PlayOS wordmark, clock, date (full only). */
    if (!compact)
        push_slot(out->left, &out->left_count, 3, HUD_SLOT_BRAND, "PlayOS", 0);

    if (!(in->hide_mask & HUD_HIDE_TIME) &&
        in->clock_valid && in->clock_text && in->clock_text[0])
        push_slot(out->left, &out->left_count, 3, HUD_SLOT_CLOCK,
                  in->clock_text, 6);

    if (!compact && in->clock_valid && in->date_text && in->date_text[0])
        push_slot(out->left, &out->left_count, 3, HUD_SLOT_DATE,
                  in->date_text, 1);

    /* Right cluster visual order: user, network, profile, refresh,
     * battery, thermal chip. */
    if (!compact && in->user_name && in->user_name[0])
        push_slot(out->right, &out->right_count, 8, HUD_SLOT_USER,
                  in->user_name, 2);

    if (!(in->hide_mask & HUD_HIDE_WIFI)) {
        char net_text[96];
        format_network(in, net_text, sizeof(net_text));
        push_slot(out->right, &out->right_count, 8, HUD_SLOT_NETWORK,
                  net_text, 3);
    }

    if (!compact) {
        if (!(in->hide_mask & HUD_HIDE_PROFILE)) {
            char prof[32];
            snprintf(prof, sizeof(prof), "%s",
                     in->power_valid ? hud_perf_name(in->active_profile) : "--");
            push_slot(out->right, &out->right_count, 8, HUD_SLOT_PROFILE,
                      prof, 4);
        }

        if (!(in->hide_mask & HUD_HIDE_REFRESH) &&
            in->display_valid && in->refresh_hz > 0.0f) {
            int hz = (int)(in->refresh_hz + 0.5f);
            if (hz >= 1 && hz <= 480) {
                char ref[24];
                snprintf(ref, sizeof(ref), "%dHz", hz);
                push_slot(out->right, &out->right_count, 8, HUD_SLOT_REFRESH,
                          ref, 5);
            }
        }
    }

    if (!(in->hide_mask & HUD_HIDE_BATTERY)) {
        char batt[24];
        if (in->power_valid && in->battery_percent >= 0)
            snprintf(batt, sizeof(batt), "%d%%", in->battery_percent);
        else
            snprintf(batt, sizeof(batt), "--");
        push_slot(out->right, &out->right_count, 8, HUD_SLOT_BATTERY, batt, 0);
    }

    if (!compact && in->power_valid &&
        in->thermal_state >= PLAYOS_THERMAL_WARM)
        push_slot(out->right, &out->right_count, 8, HUD_SLOT_THERMAL,
                  hud_thermal_name(in->thermal_state), 0);
}

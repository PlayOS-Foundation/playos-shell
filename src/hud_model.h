/**
 * hud_model.h — S60 pure top-HUD model (no raylib)
 *
 * Builds the ordered left/right slot list for the top status strip from real
 * shell state. Rendering lives in shell_hud.c; tests compile this module alone.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_HUD_MODEL_H
#define PLAYOS_HUD_MODEL_H

#include <stdbool.h>

enum hud_slot_id {
    HUD_SLOT_BRAND = 0,
    HUD_SLOT_CLOCK,
    HUD_SLOT_DATE,
    HUD_SLOT_USER,
    HUD_SLOT_NETWORK,
    HUD_SLOT_PROFILE,
    HUD_SLOT_REFRESH,
    HUD_SLOT_BATTERY,
    HUD_SLOT_THERMAL,
};

struct hud_slot {
    int  id;
    char text[96];
    int  priority;   /* 0 = never drop; 1 = first to drop ... 6 = last */
};

enum hud_hide_bits {
    HUD_HIDE_TIME    = 1u << 0,
    HUD_HIDE_WIFI    = 1u << 1,
    HUD_HIDE_BATTERY = 1u << 2,
    HUD_HIDE_PROFILE = 1u << 3,
    HUD_HIDE_REFRESH = 1u << 4,
};

struct hud_input {
    int  status_mode;       /* 0 full, 1 compact, 2 off */
    unsigned hide_mask;     /* enum hud_hide_bits: user-hidden items */
    bool power_valid;
    int  battery_percent;   /* -1 unknown */
    int  power_state;       /* PlayOSPowerState */
    int  thermal_state;     /* PlayOSThermalState */
    int  active_profile;    /* PlayOSPerfProfile */
    const char *net_state;  /* "connected"/"connecting"/"failed"/... */
    const char *net_ssid;
    bool clock_valid;
    const char *clock_text;
    const char *date_text;
    bool display_valid;
    float refresh_hz;
    const char *user_name;  /* NULL/empty when signed out */
};

struct hud_model {
    struct hud_slot left[3];
    int left_count;
    struct hud_slot right[8];
    int right_count;
};

const char *hud_perf_name(int profile);
const char *hud_thermal_name(int thermal);
void hud_model_build(const struct hud_input *in, struct hud_model *out);

#endif /* PLAYOS_HUD_MODEL_H */

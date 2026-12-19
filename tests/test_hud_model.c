/**
 * test_hud_model.c — S60 host tests for the pure top-HUD model
 *
 * SPDX-License-Identifier: MIT
 */

#include "hud_model.h"
#include "playos/playos_power.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static struct hud_slot *
find_slot(struct hud_model *m, int id)
{
    for (int i = 0; i < m->right_count; i++)
        if (m->right[i].id == id)
            return &m->right[i];
    for (int i = 0; i < m->left_count; i++)
        if (m->left[i].id == id)
            return &m->left[i];
    return NULL;
}

static int
count_ids(struct hud_model *m, int id)
{
    int n = 0;
    for (int i = 0; i < m->left_count; i++)
        if (m->left[i].id == id)
            n++;
    for (int i = 0; i < m->right_count; i++)
        if (m->right[i].id == id)
            n++;
    return n;
}

int
main(void)
{
    struct hud_input in;
    struct hud_model m;

    memset(&in, 0, sizeof(in));
    in.status_mode = 0;   /* full */
    in.power_valid = true;
    in.battery_percent = 82;
    in.power_state = PLAYOS_POWER_STATE_ON_BATTERY;
    in.thermal_state = PLAYOS_THERMAL_NORMAL;
    in.active_profile = PLAYOS_PERF_BALANCED;
    in.net_state = "connected";
    in.net_ssid = "HomeNet";
    in.clock_valid = true;
    in.clock_text = "22:42";
    in.date_text = "Fri 18 Dec";
    in.display_valid = true;
    in.refresh_hz = 120.0f;
    in.user_name = "Alex";

    hud_model_build(&in, &m);

    /* Full mode: brand/clock/date on the left, all real fields on the right. */
    CHECK(m.left_count == 3, "full left slots = 3");
    CHECK(m.left[0].id == HUD_SLOT_BRAND && strcmp(m.left[0].text, "PlayOS") == 0,
          "brand slot");
    CHECK(m.left[1].id == HUD_SLOT_CLOCK && strcmp(m.left[1].text, "22:42") == 0,
          "clock slot");
    CHECK(m.left[2].id == HUD_SLOT_DATE && strcmp(m.left[2].text, "Fri 18 Dec") == 0,
          "date slot");

    CHECK(m.right_count == 5, "full right slots = 5 (thermal quiet)");
    CHECK(m.right[0].id == HUD_SLOT_USER && strcmp(m.right[0].text, "Alex") == 0,
          "user slot");
    CHECK(m.right[1].id == HUD_SLOT_NETWORK &&
          strcmp(m.right[1].text, "HomeNet") == 0, "network ssid slot");
    CHECK(m.right[2].id == HUD_SLOT_PROFILE &&
          strcmp(m.right[2].text, "Balanced") == 0, "profile slot");
    CHECK(m.right[3].id == HUD_SLOT_REFRESH &&
          strcmp(m.right[3].text, "120Hz") == 0, "refresh slot");
    CHECK(m.right[4].id == HUD_SLOT_BATTERY &&
          strcmp(m.right[4].text, "82%") == 0, "battery slot");
    CHECK(count_ids(&m, HUD_SLOT_THERMAL) == 0, "normal thermal stays quiet");

    /* Drop priority order: date(1) -> user(2) -> network(3) -> profile(4)
     * -> refresh(5) -> clock(6); battery/thermal/brand never drop. */
    CHECK(m.left[2].priority == 1, "date drops first");
    CHECK(m.right[0].priority == 2, "user drops second");
    CHECK(m.right[1].priority == 3, "network text drops third");
    CHECK(m.right[2].priority == 4, "profile drops fourth");
    CHECK(m.right[3].priority == 5, "refresh drops fifth");
    CHECK(m.left[1].priority == 6, "clock drops last");
    CHECK(m.left[0].priority == 0 && m.right[4].priority == 0,
          "brand and battery never drop");

    /* No fabricated wattage anywhere. */
    for (int i = 0; i < m.left_count; i++)
        CHECK(strstr(m.left[i].text, "W") == NULL || strstr(m.left[i].text, "Hz"),
              "no wattage in left text");
    for (int i = 0; i < m.right_count; i++) {
        CHECK(strstr(m.right[i].text, "15W") == NULL, "no 15W text");
        CHECK(strstr(m.right[i].text, " W") == NULL, "no watt text");
    }

    /* Elevated thermal produces a warning chip; critical too. */
    in.thermal_state = PLAYOS_THERMAL_WARM;
    hud_model_build(&in, &m);
    struct hud_slot *th = find_slot(&m, HUD_SLOT_THERMAL);
    CHECK(th != NULL && strcmp(th->text, "Warm") == 0, "warm thermal chip");
    in.thermal_state = PLAYOS_THERMAL_HOT;
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_THERMAL);
    CHECK(th != NULL && strcmp(th->text, "Hot") == 0, "hot thermal chip");
    in.thermal_state = PLAYOS_THERMAL_CRITICAL;
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_THERMAL);
    CHECK(th != NULL && strcmp(th->text, "Critical") == 0, "critical chip");
    in.thermal_state = PLAYOS_THERMAL_NORMAL;

    /* Compact: clock + battery + network only. */
    in.status_mode = 1;
    hud_model_build(&in, &m);
    CHECK(m.left_count == 1 && m.left[0].id == HUD_SLOT_CLOCK,
          "compact left = clock only");
    CHECK(m.right_count == 2, "compact right = network + battery");
    CHECK(m.right[0].id == HUD_SLOT_NETWORK, "compact network first");
    CHECK(m.right[1].id == HUD_SLOT_BATTERY, "compact battery");
    CHECK(count_ids(&m, HUD_SLOT_BRAND) == 0, "compact hides brand");
    CHECK(count_ids(&m, HUD_SLOT_PROFILE) == 0, "compact hides profile");
    CHECK(count_ids(&m, HUD_SLOT_THERMAL) == 0, "compact hides thermal chip");

    /* Off: no slots. */
    in.status_mode = 2;
    hud_model_build(&in, &m);
    CHECK(m.left_count == 0 && m.right_count == 0, "off hides everything");

    /* Per-item hide masks (S79/unified bar). */
    in.status_mode = 0;
    in.hide_mask = HUD_HIDE_TIME | HUD_HIDE_WIFI | HUD_HIDE_BATTERY |
                   HUD_HIDE_PROFILE | HUD_HIDE_REFRESH;
    hud_model_build(&in, &m);
    CHECK(count_ids(&m, HUD_SLOT_CLOCK) == 0, "hide mask hides clock");
    CHECK(count_ids(&m, HUD_SLOT_NETWORK) == 0, "hide mask hides network");
    CHECK(count_ids(&m, HUD_SLOT_BATTERY) == 0, "hide mask hides battery");
    CHECK(count_ids(&m, HUD_SLOT_PROFILE) == 0, "hide mask hides profile");
    CHECK(count_ids(&m, HUD_SLOT_REFRESH) == 0, "hide mask hides refresh");
    CHECK(count_ids(&m, HUD_SLOT_USER) == 1, "user still shown");
    in.hide_mask = 0;

    /* Invalid/absent data: no invented values. */
    in.status_mode = 0;
    in.power_valid = false;
    in.display_valid = false;
    in.refresh_hz = 0.0f;
    in.clock_valid = false;
    in.user_name = "";
    in.net_state = "offline";
    in.net_ssid = "";
    hud_model_build(&in, &m);
    CHECK(m.left_count == 1 && m.left[0].id == HUD_SLOT_BRAND,
          "no clock/date when invalid");
    CHECK(count_ids(&m, HUD_SLOT_REFRESH) == 0, "refresh suppressed when invalid");
    CHECK(count_ids(&m, HUD_SLOT_USER) == 0, "no user when signed out");
    CHECK(count_ids(&m, HUD_SLOT_THERMAL) == 0, "no thermal when power invalid");
    struct hud_slot *bat = find_slot(&m, HUD_SLOT_BATTERY);
    CHECK(bat != NULL && strcmp(bat->text, "--") == 0, "invalid battery --");
    struct hud_slot *prof = find_slot(&m, HUD_SLOT_PROFILE);
    CHECK(prof != NULL && strcmp(prof->text, "--") == 0, "invalid profile --");

    /* Refresh: zero/negative suppressed; rounding. */
    in.display_valid = true;
    in.refresh_hz = 0.0f;
    hud_model_build(&in, &m);
    CHECK(count_ids(&m, HUD_SLOT_REFRESH) == 0, "zero refresh suppressed");
    in.refresh_hz = 119.6f;
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_REFRESH);
    CHECK(th != NULL && strcmp(th->text, "120Hz") == 0, "refresh rounded");

    /* Connected without SSID falls back to Connected; other states named. */
    in.net_state = "connected";
    in.net_ssid = "";
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_NETWORK);
    CHECK(th != NULL && strcmp(th->text, "Connected") == 0, "connected no ssid");
    in.net_state = "connecting";
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_NETWORK);
    CHECK(th != NULL && strcmp(th->text, "Connecting") == 0, "connecting state");
    in.net_state = "failed";
    hud_model_build(&in, &m);
    th = find_slot(&m, HUD_SLOT_NETWORK);
    CHECK(th != NULL && strcmp(th->text, "Failed") == 0, "failed state");

    if (failures == 0)
        printf("test_hud_model: all checks passed\n");
    return failures ? 1 : 0;
}

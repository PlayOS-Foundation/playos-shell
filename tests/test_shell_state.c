/**
 * test_shell_state.c — Sprint 70 host tests for owned screen state resets
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_screen_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    struct shell_splash_state splash;
    struct shell_home_state home;
    struct shell_library_view_state lib;
    struct shell_system_view_state sys;
    struct shell_network_state *net;
    struct shell_users_state users;
    struct shell_gallery_state *gallery;
    struct shell_about_state about;
    struct shell_time_state time_st;
    struct shell_input_state input;

    memset(&splash, 0x5a, sizeof(splash));
    splash.active = true;
    splash.fading = true;
    splash.started_at = 1.0;
    shell_splash_state_reset(&splash);
    CHECK(!splash.active && !splash.fading && splash.started_at == 0.0 &&
          splash.fade_started_at == 0.0, "splash reset zero");
    shell_splash_state_reset(NULL);

    /* Home reset zeroes controller fields without affecting neighbours. */
    memset(&home, 0x5a, sizeof(home));
    home.tile = 3;
    home.count = 5;
    home.initialized = true;
    shell_home_state_reset(&home);
    CHECK(home.tile == 0 && home.count == 0 && !home.initialized,
          "home reset zero");
    CHECK(home.list[0] == 0 && home.tile_pos == 0.0f,
          "home arrays/floats zero");

    memset(&lib, 0x5a, sizeof(lib));
    lib.filter = 2;
    lib.cursor = 4;
    lib.pending_filter = 1;
    shell_library_view_state_reset(&lib);
    CHECK(lib.filter == 0 && lib.cursor == 0 && lib.pending_filter == 0,
          "library reset zero");

    memset(&sys, 0x5a, sizeof(sys));
    sys.cursor = 7;
    shell_system_view_state_reset(&sys);
    CHECK(sys.cursor == 0, "system view reset zero");
    shell_system_view_state_reset(NULL);

    /* Network reset zeroes state but restores scan-child sentinels. */
    net = malloc(sizeof(*net));
    CHECK(net != NULL, "malloc test network");
    if (net) {
        memset(net, 0x5a, sizeof(*net));
        net->count = 4;
        net->view_cursor = 3;
        net->scan_pid = 1234;
        net->scan_fd = 9;
        net->kb_open = 1;
        snprintf(net->state, sizeof(net->state), "connected");
        snprintf(net->forget_pending, sizeof(net->forget_pending), "ssid");
        shell_network_state_reset(net);
        CHECK(net->count == 0 && net->view_cursor == 0 &&
              net->scan_pid == -1 && net->scan_fd == -1 &&
              net->kb_open == 0 && net->state[0] == '\0' &&
              net->forget_pending[0] == '\0',
              "network reset zero + scan sentinels");
        shell_network_state_reset(net);
        CHECK(net->scan_pid == -1 && net->scan_fd == -1,
              "network reset repeat keeps sentinels");
        free(net);
    }
    shell_network_state_reset(NULL);

    /* Users reset frees the heap array and clears all fields. */
    memset(&users, 0x5a, sizeof(users));
    users.users = malloc(3 * sizeof(*users.users));
    CHECK(users.users != NULL, "malloc test users");
    if (users.users) {
        memset(users.users, 0x11, 3 * sizeof(*users.users));
        users.count = 3;
        users.cap = 3;
    }
    users.cursor = 2;
    users.power_hold.started_at = 3.0;
    users.power_hold.duration = 1.5;
    users.delete_hold.started_at = 4.0;
    users.delete_hold.duration = 1.5;
    shell_users_state_reset(&users);
    CHECK(users.users == NULL && users.count == 0 && users.cap == 0,
          "users reset frees/zeroes heap and counts");
    CHECK(users.cursor == 0 && users.power_hold.started_at == 0.0 &&
          users.power_hold.duration == 0.0 &&
          users.delete_hold.started_at == 0.0 &&
          users.delete_hold.duration == 0.0 &&
          users.osk_text[0] == '\0', "users reset scalar/hold fields");
    shell_users_state_reset(&users);  /* null pointer safe repeat */

    /* Gallery reset zeroes plain state; large struct on heap. */
    gallery = malloc(sizeof(*gallery));
    CHECK(gallery != NULL, "malloc test gallery");
    if (gallery) {
        memset(gallery, 0x5a, sizeof(*gallery));
        gallery->count = 12;
        gallery->modal = 1;
        snprintf(gallery->dir, sizeof(gallery->dir), "/tmp/x");
        snprintf(gallery->entries[0].name,
                 sizeof(gallery->entries[0].name), "shot.png");
        gallery->confirm_hold.started_at = 5.0;
        gallery->confirm_hold.duration = 1.5;
        shell_gallery_state_reset(gallery);
        CHECK(gallery->count == 0 && gallery->modal == 0 &&
              gallery->dir[0] == '\0' && gallery->entries[0].name[0] == '\0' &&
              gallery->confirm_hold.started_at == 0.0 &&
              gallery->confirm_hold.duration == 0.0,
              "gallery reset zeroes state/hold");
        free(gallery);
    }

    memset(&about, 0x5a, sizeof(about));
    snprintf(about.version, sizeof(about.version), "1.2.3");
    about.total_mb = 99;
    shell_about_state_reset(&about);
    CHECK(about.version[0] == '\0' && about.total_mb == 0,
          "about reset zero");

    memset(&time_st, 0x5a, sizeof(time_st));
    time_st.synced = 1;
    time_st.busy = 1;
    time_st.field = 4;
    shell_time_state_reset(&time_st);
    CHECK(time_st.synced == 0 && time_st.busy == 0 && time_st.field == 0,
          "time reset zero");

    memset(&input, 0x5a, sizeof(input));
    input.db_from = 1;
    input.db_remap.abs_left_x = 7;
    shell_input_state_reset(&input);
    CHECK(input.db_from == 0 && input.db_remap.abs_left_x == 0,
          "input reset zero");

    /* Sprint 119: Store states reset hooks. */
    {
        struct shell_store_state st_store;
        struct shell_store_detail_state st_det;
        struct shell_store_sources_state st_src;
        struct shell_store_downloads_state st_dl;
        memset(&st_store, 0x5a, sizeof(st_store));
        shell_store_state_reset(&st_store);
        CHECK(st_store.source_count == 0 && st_store.active_source == -1 &&
              st_store.item_count == 0 && st_store.op == 0,
              "store state reset sentinels");
        memset(&st_det, 0x5a, sizeof(st_det));
        shell_store_detail_state_reset(&st_det);
        CHECK(st_det.app_id[0] == '\0' && st_det.confirm_uninstall == 0,
              "store detail reset");
        memset(&st_src, 0x5a, sizeof(st_src));
        shell_store_sources_state_reset(&st_src);
        CHECK(st_src.cursor == 0 && st_src.add_active == 0 &&
              st_src.modal == 0, "store sources reset");
        memset(&st_dl, 0x5a, sizeof(st_dl));
        shell_store_downloads_state_reset(&st_dl);
        CHECK(st_dl.cursor == 0 && st_dl.actions == 0, "store downloads reset");
    }

    /* NULL pointers are safe no-ops. */
    shell_home_state_reset(NULL);
    shell_library_view_state_reset(NULL);
    shell_users_state_reset(NULL);
    shell_gallery_state_reset(NULL);
    shell_about_state_reset(NULL);
    shell_time_state_reset(NULL);
    shell_input_state_reset(NULL);

    if (failures == 0)
        printf("test_shell_state: all checks passed\n");
    return failures ? 1 : 0;
}

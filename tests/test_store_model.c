/* SPDX-License-Identifier: MIT */
/* test_store_model.c — Sprint 119 pure Store model tests */
#include "store_model.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (%d)\n", msg, __LINE__); failures++; } \
} while (0)

static PlayOSStoreItem
mk_item(const char *id, const char *ver, const char *inst, int state)
{
    PlayOSStoreItem it;
    memset(&it, 0, sizeof(it));
    snprintf(it.app_id, sizeof(it.app_id), "%s", id);
    snprintf(it.name, sizeof(it.name), "%s", "Demo Game");
    snprintf(it.description, sizeof(it.description), "%s", "A demo");
    snprintf(it.version, sizeof(it.version), "%s", ver);
    if (inst)
        snprintf(it.installed_version, sizeof(it.installed_version), "%s", inst);
    it.installed = state;
    it.size = 1234567;
    return it;
}

int
main(void)
{
    PlayOSStoreItem it;
    struct shell_downloads q;
    struct store_item_view view;
    const struct shell_download_item *qit;

    shell_downloads_init(&q);
    it = mk_item("com.example.one", "2.0.0", "", 0);
    CHECK(store_model_status(&it, NULL) == STORE_STATUS_NOT_INSTALLED,
          "not installed");
    CHECK(store_model_primary_action(&it, NULL) == STORE_ACTION_INSTALL,
          "install action");
    CHECK(strcmp(store_model_action_label(STORE_ACTION_INSTALL), "Download & Install") == 0,
          "install label");

    it = mk_item("com.example.one", "2.0.0", "1.0.0", 2);
    CHECK(store_model_status(&it, NULL) == STORE_STATUS_UPDATE_AVAILABLE,
          "update available");
    CHECK(store_model_primary_action(&it, NULL) == STORE_ACTION_UPDATE,
          "update action");

    it = mk_item("com.example.one", "2.0.0", "2.0.0", 1);
    CHECK(store_model_status(&it, NULL) == STORE_STATUS_INSTALLED, "installed");
    CHECK(store_model_primary_action(&it, NULL) == STORE_ACTION_PLAY, "play");

    /* Queue status precedence and actions. */
    qit = shell_downloads_queue(&q, "com.example.one", "game", "Demo",
                                "2.0.0", 1234567, "official", "install",
                                "2.0.0", 1.0);
    CHECK(qit != NULL && qit->state == SHELL_DOWNLOAD_QUEUED, "queued item");
    CHECK(store_model_status(&it, qit) == STORE_STATUS_QUEUED, "queued status");
    CHECK(store_model_primary_action(&it, qit) == STORE_ACTION_VIEW_DOWNLOADS,
          "queued -> view downloads");
    CHECK(store_model_queue_item(&q, "com.example.one") == qit,
          "queue lookup");
    CHECK(store_model_queue_item(&q, "missing") == NULL, "queue lookup missing");

    shell_downloads_activate(&q, "com.example.one", 2.0);
    qit = store_model_queue_item(&q, "com.example.one");
    CHECK(qit && qit->state == SHELL_DOWNLOAD_ACTIVE, "activated");
    shell_downloads_progress(&q, "com.example.one", 42, -1, "download", 3.0);
    qit = store_model_queue_item(&q, "com.example.one");
    store_model_item_view(&it, qit, "official", &view);
    CHECK(view.status == STORE_STATUS_DOWNLOADING && view.percent == 42,
          "downloading view");
    CHECK(strstr(view.status_label, "42%") != NULL, "progress label");
    CHECK(strcmp(view.source, "official") == 0, "view source");
    shell_downloads_progress(&q, "com.example.one", 50, -1, "install", 4.0);
    qit = store_model_queue_item(&q, "com.example.one");
    CHECK(store_model_status(&it, qit) == STORE_STATUS_INSTALLING,
          "installing status");
    CHECK(store_model_primary_action(&it, qit) == STORE_ACTION_VIEW_DOWNLOADS,
          "active -> view downloads");
    shell_downloads_fail(&q, "com.example.one", "not_entitled", 5.0);
    qit = store_model_queue_item(&q, "com.example.one");
    /* not_entitled on an installed item falls back to reinstall */
    it = mk_item("com.example.one", "2.0.0", "1.0.0", 2);
    CHECK(store_model_primary_action(&it, qit) == STORE_ACTION_INSTALL,
          "not_entitled fallback to install");
    shell_downloads_activate(&q, "com.example.one", 5.5);
    shell_downloads_fail(&q, "com.example.one", "catalog_fetch_failed", 6.0);
    qit = store_model_queue_item(&q, "com.example.one");
    CHECK(store_model_primary_action(&it, qit) == STORE_ACTION_RETRY,
          "failed -> retry");
    CHECK(strstr(store_model_error_text("catalog_fetch_failed"), "unreachable") != NULL,
          "error text fetch");
    CHECK(strstr(store_model_error_text("package_hash_mismatch"), "integrity") != NULL,
          "error text hash");
    CHECK(strstr(store_model_error_text("not_entitled"), "Install") != NULL,
          "error text not_entitled");
    CHECK(store_model_error_text("unknown_code") != NULL, "unknown error text");

    /* Format and source helpers. */
    {
        char buf[32];
        store_model_format_size(1536, buf, sizeof(buf));
        CHECK(strcmp(buf, "1.5 KB") == 0, "format KB");
        store_model_format_size(2 * 1024 * 1024, buf, sizeof(buf));
        CHECK(strcmp(buf, "2.0 MB") == 0, "format MB");
    }
    CHECK(store_model_find_item(&it, 1, "com.example.one") == 0, "find item");
    CHECK(store_model_find_item(&it, 1, "nope") == -1, "find missing");
    CHECK(store_model_cycle_source(0, -1, 3) == 2, "cycle wrap left");
    CHECK(store_model_cycle_source(2, 1, 3) == 0, "cycle wrap right");
    CHECK(store_model_cycle_source(0, 1, 0) == -1, "cycle none");
    CHECK(store_model_valid_store_id("official"), "valid id");
    CHECK(!store_model_valid_store_id("bad/id"), "invalid id");
    CHECK(!store_model_valid_store_id(".."), "dotdot id");
    CHECK(store_model_valid_catalog_url("https://example.com/catalog.json", 0),
          "https url");
    CHECK(!store_model_valid_catalog_url("http://example.com", 0),
          "http rejected");
    CHECK(store_model_valid_catalog_url("http://example.com", 1),
          "http allowed dev");
    CHECK(!store_model_valid_catalog_url("ftp://x", 1), "ftp rejected");
    CHECK(store_model_valid_public_key(
        "iowa/PpxkcHy9mxvqGNwrDw4ca5Wix7wTx24vnLsyqo="), "base64 key");
    CHECK(store_model_valid_public_key(
        "ac908bc7d69f3a582c2f62c54b231a9ff2b9814983af3355cffc11473e0cc05d"),
        "hex key");
    CHECK(!store_model_valid_public_key("not-a-key"), "bad key");

    if (failures) {
        fprintf(stderr, "test_store_model: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_store_model: OK\n");
    return 0;
}

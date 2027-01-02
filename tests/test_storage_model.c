/* SPDX-License-Identifier: MIT */
/*
 * test_storage_model.c — host tests for the Storage & Saves model (Sprint 140)
 */
#include "storage_model.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *status_mounted =
    "{\"v\":1,\"type\":\"StatusReport\",\"uptime\":10,"
    "\"removable\":{\"state\":\"mounted\",\"device\":\"/dev/mmcblk0p1\","
    "\"fs\":\"vfat\",\"label\":\"GAMES\","
    "\"mount_path\":\"/run/media/sdcard\","
    "\"total_bytes\":31914983424,\"free_bytes\":12000000000}}";

static const char *status_empty =
    "{\"v\":1,\"type\":\"StatusReport\","
    "\"removable\":{\"state\":\"empty\",\"device\":null,\"fs\":null,"
    "\"label\":null,\"mount_path\":null,\"total_bytes\":0,"
    "\"free_bytes\":0}}";

static const char *event_ejected =
    "{\"v\":1,\"type\":\"RemovableStorageChanged\","
    "\"removable\":{\"state\":\"ejected\",\"device\":null,\"fs\":null,"
    "\"label\":null,\"mount_path\":null,\"total_bytes\":0,"
    "\"free_bytes\":0}}";

static void
test_parse(void)
{
    struct shell_storage_card card;

    storage_model_reset(&card);
    assert(card.state == SHELL_STORAGE_CARD_UNAVAILABLE);
    assert(card.device[0] == '\0');

    assert(storage_model_parse_status(status_mounted, &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_MOUNTED);
    assert(strcmp(card.device, "/dev/mmcblk0p1") == 0);
    assert(strcmp(card.fs, "vfat") == 0);
    assert(strcmp(card.label, "GAMES") == 0);
    assert(strcmp(card.mount_path, "/run/media/sdcard") == 0);
    assert(card.total_bytes == 31914983424ULL);
    assert(card.free_bytes == 12000000000ULL);
    assert(storage_model_can_eject(&card) == 1);

    assert(storage_model_parse_status(status_empty, &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_EMPTY);
    assert(card.device[0] == '\0');
    assert(card.total_bytes == 0);
    assert(storage_model_can_eject(&card) == 0);

    assert(storage_model_parse_status(event_ejected, &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_EJECTED);
    assert(storage_model_can_eject(&card) == 0);

    /* Session mode / older init: no removable object. */
    assert(storage_model_parse_status(
               "{\"v\":1,\"type\":\"StatusReport\",\"uptime\":1}",
               &card) == -1);
    assert(card.state == SHELL_STORAGE_CARD_UNAVAILABLE);
    assert(storage_model_can_eject(&card) == 0);

    assert(storage_model_parse_status(NULL, &card) == -1);
    assert(storage_model_parse_status(status_empty, NULL) == -1);

    /* Unknown state string degrades to unavailable. */
    assert(storage_model_parse_status(
               "{\"removable\":{\"state\":\"weird\"}}", &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_UNAVAILABLE);

    /* unsupported/error parse too. */
    assert(storage_model_parse_status(
               "{\"removable\":{\"state\":\"unsupported\"}}", &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_UNSUPPORTED);
    assert(storage_model_parse_status(
               "{\"removable\":{\"state\":\"error\"}}", &card) == 0);
    assert(card.state == SHELL_STORAGE_CARD_ERROR);
}

static void
test_labels_and_space(void)
{
    struct shell_storage_card card;
    char buf[96];

    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_EMPTY),
                  "No card") == 0);
    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_MOUNTED),
                  "Mounted") == 0);
    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_EJECTED),
                  "Ejected") == 0);
    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_UNSUPPORTED),
                  "Unsupported format") == 0);
    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_ERROR),
                  "Mount failed") == 0);
    assert(strcmp(storage_model_state_label(SHELL_STORAGE_CARD_UNAVAILABLE),
                  "Unavailable") == 0);
    for (int s = SHELL_STORAGE_CARD_EMPTY;
         s <= SHELL_STORAGE_CARD_UNAVAILABLE; s++) {
        assert(storage_model_state_detail(s) != NULL);
        assert(storage_model_state_detail(s)[0] != '\0');
    }

    storage_model_format_bytes(0, buf, sizeof(buf));
    assert(strcmp(buf, "0 B") == 0);
    storage_model_format_bytes(512, buf, sizeof(buf));
    assert(strcmp(buf, "512 B") == 0);
    storage_model_format_bytes(2048, buf, sizeof(buf));
    assert(strcmp(buf, "2.0 KB") == 0);
    storage_model_format_bytes(5 * 1024ULL * 1024ULL, buf, sizeof(buf));
    assert(strcmp(buf, "5.2 MB") == 0);
    storage_model_format_bytes(31914983424ULL, buf, sizeof(buf));
    assert(strcmp(buf, "31.9 GB") == 0);

    storage_model_reset(&card);
    card.state = SHELL_STORAGE_CARD_MOUNTED;
    card.total_bytes = 31914983424ULL;
    card.free_bytes = 12000000000ULL;
    storage_model_format_space(&card, buf, sizeof(buf));
    assert(strcmp(buf, "12.0 GB free of 31.9 GB") == 0);

    card.state = SHELL_STORAGE_CARD_EMPTY;
    storage_model_format_space(&card, buf, sizeof(buf));
    assert(strstr(buf, "microSD") != NULL);

    storage_model_format_space(NULL, buf, sizeof(buf));
    assert(strstr(buf, "unavailable") != NULL);
}

int
main(void)
{
    test_parse();
    test_labels_and_space();
    printf("PASS: storage model parse/label/format\n");
    return 0;
}

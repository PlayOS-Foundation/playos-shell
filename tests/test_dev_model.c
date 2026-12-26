/* test_dev_model.c — Sprint 114 Developer Companion model tests. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "dev_model.h"

int main(void)
{
    struct dev_status st;

    assert(dev_model_row_count(0, 0) == 2);
    assert(dev_model_row_count(1, 0) == 4);
    assert(dev_model_row_count(0, 1) == 4);
    assert(dev_model_row_count(1, 1) == 6);

    assert(dev_model_row_kind(0, 1, 1) == DEV_ROW_SSH_TOGGLE);
    assert(dev_model_row_kind(1, 1, 1) == DEV_ROW_SSH_RESTART);
    assert(dev_model_row_kind(2, 1, 1) == DEV_ROW_DEVD_TOGGLE);
    assert(dev_model_row_kind(3, 1, 1) == DEV_ROW_DEVD_RESTART);
    assert(dev_model_row_kind(4, 1, 1) == DEV_ROW_NETWORK_INFO);
    assert(dev_model_row_kind(5, 1, 1) == DEV_ROW_NETWORK_RESTART);
    assert(dev_model_row_kind(6, 1, 1) == -1);

    /* Hidden SSH rows shift devd up. */
    assert(dev_model_row_kind(0, 0, 1) == DEV_ROW_DEVD_TOGGLE);
    assert(dev_model_row_kind(1, 0, 1) == DEV_ROW_DEVD_RESTART);
    assert(dev_model_row_kind(2, 0, 1) == DEV_ROW_NETWORK_INFO);
    assert(dev_model_row_kind(3, 0, 1) == DEV_ROW_NETWORK_RESTART);
    assert(dev_model_row_kind(-1, 0, 0) == -1);

    memset(&st, 0x5a, sizeof(st));
    assert(dev_model_parse_status(
        "{\"v\":1,\"type\":\"DevStatusReport\",\"supported\":true,"
        "\"dev_image\":true,\"ssh_supported\":true,\"ssh_enabled\":true,"
        "\"ssh_running\":true,\"devd_supported\":true,"
        "\"devd_enabled\":false,\"devd_running\":false}", &st) == 0);
    assert(st.supported == 1 && st.ssh_supported == 1 &&
           st.ssh_enabled == 1 && st.ssh_running == 1);
    assert(st.devd_supported == 1 && st.devd_enabled == 0 &&
           st.devd_running == 0);

    assert(dev_model_parse_status(
        "{\"supported\":false,\"ssh_supported\":false}", &st) == 0);
    assert(st.supported == 0 && st.ssh_supported == 0 && st.devd_enabled == 0);
    assert(dev_model_parse_status(NULL, &st) != 0);

    puts("dev_model: OK");
    return 0;
}

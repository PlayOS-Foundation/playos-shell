/**
 * test_installer_model.c — P3-S1 host tests for pure installer disk rules
 *
 * SPDX-License-Identifier: MIT
 */

#include "installer_model.h"

#include <stdio.h>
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
    char out[128];

    /* Virtual device prefixes. */
    CHECK(installer_model_is_virtual("loop0"), "loop is virtual");
    CHECK(installer_model_is_virtual("ram1"), "ram is virtual");
    CHECK(installer_model_is_virtual("zram0"), "zram is virtual");
    CHECK(installer_model_is_virtual("dm-0"), "dm is virtual");
    CHECK(installer_model_is_virtual("md0"), "md is virtual");
    CHECK(installer_model_is_virtual("sr0"), "sr is virtual");
    CHECK(installer_model_is_virtual("fd0"), "fd is virtual");
    CHECK(installer_model_is_virtual("nbd0"), "nbd is virtual");
    CHECK(installer_model_is_virtual("rbd0"), "rbd is virtual");
    CHECK(!installer_model_is_virtual("sda"), "sda is real");
    CHECK(!installer_model_is_virtual("nvme0n1"), "nvme is real");
    CHECK(!installer_model_is_virtual("mmcblk0"), "mmcblk is real");
    CHECK(installer_model_is_virtual(NULL) && installer_model_is_virtual(""),
          "NULL/empty treated as virtual");

    /* Partition suffix stripping. */
    installer_model_base_name("/dev/nvme0n1p2", out, sizeof(out));
    CHECK(strcmp(out, "nvme0n1") == 0, "nvme partition base");
    installer_model_base_name("/dev/sda3", out, sizeof(out));
    CHECK(strcmp(out, "sda") == 0, "sda partition base");
    installer_model_base_name("/dev/mmcblk0p1", out, sizeof(out));
    CHECK(strcmp(out, "mmcblk0") == 0, "mmcblk partition base");
    installer_model_base_name("/dev/sda", out, sizeof(out));
    CHECK(strcmp(out, "sda") == 0, "whole disk unchanged");
    installer_model_base_name("nvme0n1p12", out, sizeof(out));
    CHECK(strcmp(out, "nvme0n1") == 0, "no leading slash");
    installer_model_base_name("/dev/vda1", out, 3);
    CHECK(strcmp(out, "vd") == 0, "base truncates safely");
    installer_model_base_name(NULL, out, sizeof(out));
    CHECK(out[0] == '\0', "NULL device -> empty");
    installer_model_base_name("/dev/sda1", NULL, 0);

    /* Boot-disk selection from /proc/mounts text. */
    CHECK(installer_model_boot_disk(
              "rootfs / rootfs rw 0 0\n"
              "/dev/nvme0n1p2 /data ext4 rw 0 0\n"
              "/dev/sda1 /boot vfat rw 0 0\n",
              out, sizeof(out)) == 1 &&
          strcmp(out, "nvme0n1") == 0, "prefers /data block device");
    CHECK(installer_model_boot_disk(
              "/dev/sda2 / xfs rw 0 0\n"
              "/dev/nvme0n1p2 /data ext4 rw 0 0\n",
              out, sizeof(out)) == 1 &&
          strcmp(out, "nvme0n1") == 0, "/data wins over earlier /");
    CHECK(installer_model_boot_disk(
              "rootfs / rootfs rw 0 0\n/dev/sdb3 / ext4 rw 0 0\n",
              out, sizeof(out)) == 1 &&
          strcmp(out, "sdb") == 0, "falls back to / block device");
    CHECK(installer_model_boot_disk("rootfs / rootfs rw 0 0\n",
                                    out, sizeof(out)) == 0 &&
          out[0] == '\0', "rootfs-only has no boot disk");
    CHECK(installer_model_boot_disk("", out, sizeof(out)) == 0,
          "empty mounts text");
    CHECK(installer_model_boot_disk(NULL, out, sizeof(out)) == 0,
          "NULL mounts text");

    /* Disk eligibility. */
    CHECK(installer_model_disk_eligible("sda", "nvme0n1", "0"),
          "normal disk eligible");
    CHECK(!installer_model_disk_eligible("loop0", "nvme0n1", "0"),
          "virtual rejected");
    CHECK(!installer_model_disk_eligible(".hidden", "nvme0n1", "0"),
          "hidden name rejected");
    CHECK(!installer_model_disk_eligible("sda", "sda", "0"),
          "boot disk rejected");
    CHECK(!installer_model_disk_eligible("sda", "nvme0n1", "1"),
          "removable disk rejected");
    CHECK(installer_model_disk_eligible("sda", "", "0"),
          "empty boot disk allowed");
    CHECK(!installer_model_disk_eligible(NULL, "nvme0n1", "0"),
          "NULL disk name rejected");

    /* Label formatting: decimal GB from 512-byte sectors. */
    installer_model_label("Samsung SSD", 1000000000ULL, out, sizeof(out));
    CHECK(strcmp(out, "Samsung SSD - 512 GB") == 0, "512 GB decimal label");
    installer_model_label("", 1000000000ULL, out, sizeof(out));
    CHECK(strcmp(out, "disk - 512 GB") == 0, "empty model -> disk");
    installer_model_label(NULL, 0, out, sizeof(out));
    CHECK(strcmp(out, "disk - 0 GB") == 0, "zero sectors");
    installer_model_label("Very Long Model Name", 1000000000ULL, out, 12);
    CHECK(strlen(out) == 11, "label truncates to buffer");
    installer_model_label("x", 1, NULL, 0);

    if (failures) {
        fprintf(stderr, "test_installer_model: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_installer_model: all checks passed\n");
    return 0;
}

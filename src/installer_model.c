/**
 * installer_model.c — pure installer disk selection and label rules (P3-S1)
 *
 * SPDX-License-Identifier: MIT
 */

#include "installer_model.h"
#include "shell_strings.h"

#include <stdio.h>
#include <string.h>

int
installer_model_is_virtual(const char *name)
{
    static const char *const prefixes[] = {
        "loop", "ram", "zram", "dm-", "md", "sr", "fd", "nbd", "rbd",
    };
    size_t i;

    if (!name || !name[0])
        return 1;
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t n = strlen(prefixes[i]);
        if (strncmp(name, prefixes[i], n) == 0)
            return 1;
    }
    return 0;
}

void
installer_model_base_name(const char *dev, char *out, size_t out_sz)
{
    const char *base;
    size_t len, digits = 0;

    if (!out || out_sz == 0)
        return;
    out[0] = '\0';
    if (!dev)
        return;
    base = strrchr(dev, '/');
    base = base ? base + 1 : dev;
    len = strlen(base);
    while (digits < len && base[len - 1 - digits] >= '0' &&
           base[len - 1 - digits] <= '9')
        digits++;
    if (digits > 0) {
        size_t cut = len - digits;
        if (cut > 0 && base[cut - 1] == 'p')
            cut--;
        len = cut;
    }
    if (len == 0)
        len = strlen(base);
    if (len >= out_sz)
        len = out_sz - 1;
    memcpy(out, base, len);
    out[len] = '\0';
}

int
installer_model_boot_disk(const char *mounts_text, char *out, size_t out_sz)
{
    static const char *const wanted[] = { "/data", "/" };
    size_t i;

    if (!out || out_sz == 0)
        return 0;
    out[0] = '\0';
    if (!mounts_text)
        return 0;
    for (i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
        const char *p = mounts_text;

        while (*p) {
            char line[512];
            char dev[128], mnt[256];
            size_t n = 0;

            while (*p && *p != '\n' && n + 1 < sizeof(line))
                line[n++] = *p++;
            while (*p && *p != '\n')
                p++;
            if (*p == '\n')
                p++;
            line[n] = '\0';
            if (sscanf(line, "%127s %255s", dev, mnt) != 2)
                continue;
            if (strcmp(mnt, wanted[i]) != 0)
                continue;
            if (strncmp(dev, "/dev/", 5) != 0)
                continue;
            installer_model_base_name(dev, out, out_sz);
            return 1;
        }
    }
    return 0;
}

int
installer_model_disk_eligible(const char *name, const char *boot_disk,
                              const char *removable_text)
{
    if (!name || !name[0] || name[0] == '.')
        return 0;
    if (installer_model_is_virtual(name))
        return 0;
    if (boot_disk && boot_disk[0] && strcmp(name, boot_disk) == 0)
        return 0;
    if (removable_text && removable_text[0] == '1')
        return 0;
    return 1;
}

void
installer_model_label(const char *model, unsigned long long sectors,
                      char *out, size_t out_sz)
{
    unsigned long long bytes;
    unsigned long long gb;

    if (!out || out_sz == 0)
        return;
    if (!model || !model[0])
        model = shell_str(SHELL_STR_INSTALLER_DISK);
    bytes = sectors * 512ULL;
    gb = bytes / (1000ULL * 1000ULL * 1000ULL);
    snprintf(out, out_sz, shell_str(SHELL_STR_INSTALLER_LABEL_FMT), model, gb);
}

/**
 * shell_probes.c — async I/O probes for updates, install payload and disks (P1-S1)
 *
 * The update-bundle scan, the install-payload mount check and the installer
 * disk scan used to run on the render thread. Each now runs as a one-shot
 * shell_probe job; the main loop calls shell_probes_tick() to consume results
 * with a generation guard so stale replies are discarded.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "shell_strings.h"
#include "shell_probe.h"
#include "shell_paths.h"
#include "io_util.h"
#include "installer_model.h"
#include "playos/playos_logging.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

/* ── Update bundle scan (playosb bundles under /data/updates) ────────── */

struct update_bundle_job {
    unsigned generation;
    char     data_dir[256];
    char     upd_dir[512];
    bool     found;
    char     path[512];
};

static void
update_bundle_run(void *arg)
{
    struct update_bundle_job *job = arg;
    struct dirent *de;
    DIR *dir;

    job->found = false;
    job->path[0] = '\0';

    dir = opendir(job->upd_dir);
    if (!dir)
        return;

    while ((de = readdir(dir)) != NULL) {
        const char *name = de->d_name;
        size_t len;

        if (name[0] == '.')
            continue;
        len = strlen(name);
        if (len <= 8)
            continue;
        if (strcmp(name + len - 8, ".playosb") != 0)
            continue;

        if (job->found) {
            /* More than one bundle: ambiguous, clear and bail. */
            job->found = false;
            job->path[0] = '\0';
            closedir(dir);
            return;
        }
        snprintf(job->path, sizeof(job->path), "%s/updates/%.247s",
                 job->data_dir, name);
        job->found = true;
    }
    closedir(dir);
}

/* ── Install payload probe (removable partition contents) ─────────────── */

struct install_payload_job {
    unsigned generation;
    char     mnt[512];
    bool     present;
    char     dev[64];
};

static int
probe_read_int_file(const char *path, int *out)
{
    FILE *f = fopen(path, "r");
    int r;

    if (!f)
        return -1;
    r = fscanf(f, "%d", out) == 1 ? 0 : -1;
    fclose(f);
    return r;
}

/* /dev/sda2 -> /dev/sda; /dev/nvme0n1p2 -> /dev/nvme0n1. */
static void
probe_strip_partition_suffix(const char *dev, char *out, size_t out_sz)
{
    size_t len = strlen(dev);

    while (len > 0 && isdigit((unsigned char)dev[len - 1]))
        len--;
    if (len > 0 && dev[len - 1] == 'p')
        len--;
    if (len >= out_sz)
        len = out_sz - 1;
    memcpy(out, dev, len);
    out[len] = '\0';
}

/* True when the given whole-disk sysfs name reports removable=1. */
static int
probe_disk_removable(const char *disk_name)
{
    char rb[192];
    int removable = 0;

    snprintf(rb, sizeof(rb), "/sys/block/%s/removable", disk_name);
    return probe_read_int_file(rb, &removable) == 0 && removable == 1;
}

/* Try one partition: mount it read-only and look for the payload files. */
static bool
probe_payload_on_device(const char *dev, const char *mnt)
{
    char squashfs[544], efi[544];
    bool ok;

    /* Mount under /run, never /mnt: on an installed system / is a read-only
     * squashfs and mkdir("/mnt/...") fails there with EROFS. */
    if (mkdir(mnt, 0755) != 0 && errno != EEXIST)
        return false;
    if (mount(dev, mnt, "ext2", MS_RDONLY, NULL) != 0 &&
        mount(dev, mnt, "ext4", MS_RDONLY, NULL) != 0)
        return false;

    snprintf(squashfs, sizeof(squashfs), "%s/rootfs.squashfs", mnt);
    snprintf(efi, sizeof(efi), "%s/BOOTX64.EFI", mnt);
    ok = access(squashfs, R_OK) == 0 && access(efi, R_OK) == 0;
    umount(mnt);
    return ok;
}

static void
install_payload_run(void *arg)
{
    struct install_payload_job *job = arg;

    job->present = false;
    job->dev[0] = '\0';

    for (int pass = 0; pass < 2; pass++) {
        struct dirent *de;
        DIR *d = opendir("/sys/class/block");

        if (!d)
            return;
        while ((de = readdir(d)) != NULL) {
            char sysp[288];
            char dev[96], whole[96];
            const char *wn;
            bool removable;

            if (de->d_name[0] == '.')
                continue;
            snprintf(sysp, sizeof(sysp), "/sys/class/block/%s/partition",
                     de->d_name);
            if (access(sysp, F_OK) != 0)
                continue;                     /* not a partition */

            snprintf(dev, sizeof(dev), "/dev/%.*s",
                     (int)(sizeof(dev) - sizeof("/dev/")), de->d_name);
            probe_strip_partition_suffix(dev, whole, sizeof(whole));
            wn = strrchr(whole, '/');
            wn = wn ? wn + 1 : whole;

            /* Pass 0: removable media (the usual stick) first. Pass 1: the rest. */
            removable = probe_disk_removable(wn);
            if ((pass == 0) != removable)
                continue;

            if (probe_payload_on_device(dev, job->mnt)) {
                snprintf(job->dev, sizeof(job->dev), "%.63s", dev);
                job->present = true;
                closedir(d);
                return;
            }
        }
        closedir(d);
    }
}

/* ── Installer disk scan (/sys/block targets) ─────────────────────────── */

struct installer_disks_job {
    unsigned generation;
    int      count;
    char     paths[SHELL_INSTALLER_MAX_DISKS][80];
    char     labels[SHELL_INSTALLER_MAX_DISKS][96];
};

static void
installer_read_text(const char *path, char *out, size_t outsz)
{
    FILE *f;

    out[0] = '\0';
    f = fopen(path, "r");
    if (!f)
        return;
    if (fgets(out, (int)outsz, f)) {
        size_t n = strlen(out);
        while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == ' '))
            out[--n] = '\0';
    }
    fclose(f);
}

/* The medium we are running from: the disk carrying the live session's /data
 * and root filesystem (/EFI is deliberately not consulted — see the original
 * screen_installer.c comment). */
static void
installer_boot_disk(char *out, size_t outsz)
{
    FILE *f;
    char buf[32768];
    size_t n;

    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    f = fopen("/proc/mounts", "r");
    if (!f)
        return;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    (void)installer_model_boot_disk(buf, out, outsz);
}

static void
installer_disks_run(void *arg)
{
    struct installer_disks_job *job = arg;
    char boot_disk[64];
    struct dirent *e;
    DIR *d;

    job->count = 0;
    installer_boot_disk(boot_disk, sizeof(boot_disk));

    d = opendir("/sys/block");
    if (!d)
        return;

    while ((e = readdir(d)) != NULL &&
           job->count < SHELL_INSTALLER_MAX_DISKS) {
        const char *name = e->d_name;
        char dev_name[64];
        char path[192];
        char removable[8];
        char sectors[32];
        char model[64];
        unsigned long long bytes;
        size_t name_len;
        int idx;

        if (name[0] == '.')
            continue;
        name_len = strlen(name);
        if (name_len >= sizeof(dev_name))
            continue;
        memcpy(dev_name, name, name_len + 1);

        snprintf(path, sizeof(path), "/sys/block/%s/removable", dev_name);
        installer_read_text(path, removable, sizeof(removable));
        if (!installer_model_disk_eligible(dev_name, boot_disk, removable))
            continue;

        snprintf(path, sizeof(path), "/sys/block/%s/size", dev_name);
        installer_read_text(path, sectors, sizeof(sectors));
        bytes = strtoull(sectors, NULL, 10);

        snprintf(path, sizeof(path), "/sys/block/%s/device/model", dev_name);
        installer_read_text(path, model, sizeof(model));

        idx = job->count++;
        snprintf(job->paths[idx], sizeof(job->paths[idx]), "/dev/%s",
                 dev_name);
        installer_model_label(model, bytes, job->labels[idx],
                              sizeof(job->labels[idx]));
    }
    closedir(d);
}

/* ── Public API ───────────────────────────────────────────────────────── */

void
shell_probes_init(struct playos_shell *s)
{
    if (!s)
        return;
    shell_probe_init(&s->probe_update_bundle);
    shell_probe_init(&s->probe_install_payload);
    shell_probe_init(&s->probe_installer_disks);
}

void
shell_probes_shutdown(struct playos_shell *s)
{
    if (!s)
        return;
    shell_probe_shutdown(&s->probe_update_bundle);
    shell_probe_shutdown(&s->probe_install_payload);
    shell_probe_shutdown(&s->probe_installer_disks);
}

bool
shell_probe_request_update_bundle(struct playos_shell *s)
{
    struct update_bundle_job *job;

    if (!s)
        return false;
    if (shell_probe_busy(&s->probe_update_bundle))
        return true;

    job = calloc(1, sizeof(*job));
    if (!job)
        return false;
    if (shell_data_path(job->upd_dir, sizeof(job->upd_dir), "updates") != 0) {
        free(job);
        return false;
    }
    snprintf(job->data_dir, sizeof(job->data_dir), "%s", shell_data_dir());

    s->update_bundle_gen++;
    job->generation = s->update_bundle_gen;
    s->update_bundle_scanning = true;
    if (!shell_probe_start(&s->probe_update_bundle, update_bundle_run, job)) {
        free(job);
        s->update_bundle_scanning = false;
        return false;
    }
    return true;
}

bool
shell_probe_request_install_payload(struct playos_shell *s)
{
    struct install_payload_job *job;

    if (!s)
        return false;
    if (shell_probe_busy(&s->probe_install_payload))
        return true;

    job = calloc(1, sizeof(*job));
    if (!job)
        return false;
    if (shell_runtime_path(job->mnt, sizeof(job->mnt), "payload-check") != 0) {
        free(job);
        return false;
    }

    s->install_payload_gen++;
    job->generation = s->install_payload_gen;
    s->install_payload_checking = true;
    if (!shell_probe_start(&s->probe_install_payload, install_payload_run,
                           job)) {
        free(job);
        s->install_payload_checking = false;
        return false;
    }
    return true;
}

bool
shell_probe_request_installer_disks(struct playos_shell *s)
{
    struct installer_disks_job *job;

    if (!s)
        return false;
    if (shell_probe_busy(&s->probe_installer_disks))
        return true;

    job = calloc(1, sizeof(*job));
    if (!job)
        return false;

    s->installer_disks_gen++;
    job->generation = s->installer_disks_gen;
    s->installer_scanning = true;
    if (!shell_probe_start(&s->probe_installer_disks, installer_disks_run,
                           job)) {
        free(job);
        s->installer_scanning = false;
        return false;
    }
    return true;
}

bool
shell_probes_busy(struct playos_shell *s)
{
    if (!s)
        return false;
    return shell_probe_busy(&s->probe_update_bundle) ||
           shell_probe_busy(&s->probe_install_payload) ||
           shell_probe_busy(&s->probe_installer_disks);
}

void
shell_probes_tick(struct playos_shell *s)
{
    void *job = NULL;

    if (!s)
        return;

    if (shell_probe_take(&s->probe_update_bundle, &job)) {
        struct update_bundle_job *jb = job;

        if (jb->generation == s->update_bundle_gen) {
            s->update_bundle_found = jb->found;
            snprintf(s->update_bundle_path, sizeof(s->update_bundle_path),
                     "%s", jb->path);
            if (jb->found)
                PLAYOS_LOG_I("shell", "update bundle: found %s", jb->path);
        }
        s->update_bundle_scanning = false;
        free(jb);

        if (s->offline_check_pending) {
            s->offline_check_pending = false;
            if (s->update_bundle_found) {
                char local_version[64] = {0};
                shell_bundle_version_from_path(s->update_bundle_path,
                                               local_version,
                                               sizeof(local_version));
                shell_update_check_result(&s->update_flow, "staged",
                                          local_version, 0, NULL);
            } else {
                shell_update_check_result(&s->update_flow, "error",
                                          s->offline_check_version,
                                          s->offline_check_size,
                                          s->offline_check_reason);
            }
        }
    }

    if (shell_probe_take(&s->probe_install_payload, &job)) {
        struct install_payload_job *jb = job;

        if (jb->generation == s->install_payload_gen) {
            s->install_payload_present = jb->present;
            snprintf(s->installer_payload_dev,
                     sizeof(s->installer_payload_dev), "%s",
                     jb->present ? jb->dev : "");
            if (jb->present)
                PLAYOS_LOG_I("shell", "install payload: found on %s",
                             jb->dev);
        }
        s->install_payload_checking = false;
        if (s->install_payload_nav_pending) {
            s->install_payload_nav_pending = false;
            if (s->install_payload_present) {
                if (s->current_screen == SCREEN_SYSTEM)
                    shell_switch_screen(s, SCREEN_INSTALLER);
            } else {
                shell_set_toast(s, shell_str(SHELL_STR_NO_INSTALL_PAYLOAD_FOUND));
            }
        }
        free(jb);
    }

    if (shell_probe_take(&s->probe_installer_disks, &job)) {
        struct installer_disks_job *jb = job;

        if (jb->generation == s->installer_disks_gen) {
            int n = jb->count;
            if (n < 0)
                n = 0;
            if (n > SHELL_INSTALLER_MAX_DISKS)
                n = SHELL_INSTALLER_MAX_DISKS;
            s->installer_count = n;
            s->installer_cursor = 0;
            for (int i = 0; i < n; i++) {
                snprintf(s->installer_path[i], sizeof(s->installer_path[i]),
                         "%s", jb->paths[i]);
                snprintf(s->installer_label[i], sizeof(s->installer_label[i]),
                         "%s", jb->labels[i]);
                PLAYOS_LOG_I("shell", "installer: candidate %s (%s)",
                             s->installer_path[i], s->installer_label[i]);
            }
            s->installer_scanning = false;
            PLAYOS_LOG_I("shell", "installer front-end: %d candidate disk(s)",
                         n);
        } else {
            s->installer_scanning = false;
        }
        free(jb);
    }
}

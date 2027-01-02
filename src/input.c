/**
 * input.c — Direct evdev controller input (trusted)
 *
 * The shell reads ALL controller input directly from /dev/input/event*.
 * This is the pragmatic Sprint 5 approach (S5-T5 option 1): the shell
 * is a trusted system component and needs reserved buttons (SYSTEM/QUICK_MENU)
 * that libplayos' input API strips from game processes. The shell opens
 * its own fd and decodes standard face buttons, d-pad (both ABS_HAT and
 * BTN_DPAD_* forms), shoulder buttons, stick clicks, and reserved buttons.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 199309L
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "shell.h"
#include "gamepad_db.h"
#include "playos/playos_audio.h"
#include "playos/playos_device.h"
#include "playos/playos_input.h"
#include "playos/playos_logging.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <linux/input.h>
#include <linux/input-event-codes.h>
#include <sys/ioctl.h>
#include <sys/inotify.h>

/* ── Bit array helpers (raw evdev, not libevdev) ──────────────────────── */
#define BITS_PER_LONG  (sizeof(unsigned long) * 8)
#define NBITS(x)       (((unsigned long)(x) / BITS_PER_LONG) + 1)
#define EVDEV_BITS(x)  NBITS(x)
#define TEST_BIT(bit, array) \
    (((array)[(unsigned long)(bit) / BITS_PER_LONG] >> \
      ((unsigned long)(bit) % BITS_PER_LONG)) & 1)

/* ── Finding the gamepad ─────────────────────────────────────────────── */

/* Quick check: does this event device have gamepad axes + buttons?
 *
 * Detection matches the Platform API (backend_evdev.c open_controller):
 * requires all 4 stick axes (ABS_X, ABS_Y, ABS_RX, ABS_RY) and BTN_SOUTH.
 * No d-pad capability check — some drivers (hid-asus on ROG Ally) report
 * d-pad events at runtime without advertising the bits in the evdev
 * capability mask.  The event loop handles both ABS_HAT and BTN_DPAD_*
 * forms regardless of whether they were advertised. */
static int is_gamepad_device(int fd)
{
    unsigned long abs_bits[EVDEV_BITS(ABS_MAX)] = {0};
    unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};

    /* Get device name for diagnostics */
    char name[256] = {0};
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);

    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0)
        return 0;
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return 0;

    /* Must have all 4 stick axes (matches Platform API detection) */
    if (!TEST_BIT(ABS_X,  abs_bits) || !TEST_BIT(ABS_Y,  abs_bits) ||
        !TEST_BIT(ABS_RX, abs_bits) || !TEST_BIT(ABS_RY, abs_bits)) {
        PLAYOS_LOG_D("input", "skip '%s': missing stick axes", name);
        return 0;
    }

    /* Must have at least the face buttons */
    if (!TEST_BIT(BTN_SOUTH, key_bits)) {
        PLAYOS_LOG_D("input", "skip '%s': missing face buttons", name);
        return 0;
    }

    /* Note: we intentionally do NOT check for d-pad capability here.
     * Some drivers (hid-asus on ROG Ally) report d-pad events at runtime
     * via BTN_DPAD_* or ABS_HAT0X/Y without advertising those bits in
     * the evdev capability mask.  The event loop in shell_input_poll()
     * handles both forms regardless. */

    return 1;
}

/* ROG Ally built-in controller face-button quirk (Sprint 13 follow-up).
 *
 * The Ally's internal controller enumerates as a standard Xbox 360 pad
 * (name "Microsoft X-Box 360 pad", VID 045e:028e) on the SoC's internal USB
 * port (phys "usb-0000:09:00.3-2/input0"), but its face buttons are wired
 * rotated: physical X reports BTN_NORTH and physical Y reports BTN_WEST.
 * A and B are standard. Swap NORTH<->WEST only for that device so external
 * Xbox pads on other ports keep the standard mapping. When a
 * SDL_GameControllerDB entry matches (s->input.db_from), the entry already encodes
 * the correct X/Y and the swap is disabled. Env override:
 * PLAYOS_ROG_ALLY_FACE_SWAP=1 forces the swap, =0 forces it off. */
static int shell_input_rog_ally_face_swap(const char *name, const char *phys)
{
    const char *env = getenv("PLAYOS_ROG_ALLY_FACE_SWAP");
    if (env && env[0]) {
        if (env[0] == '1' || env[0] == 'y' || env[0] == 'Y')
            return 1;
        if (env[0] == '0' || env[0] == 'n' || env[0] == 'N')
            return 0;
    }
    return strstr(name, "X-Box") != NULL &&
           strncmp(phys, "usb-0000:09:00.3-2", 18) == 0;
}

/* Per-device remap resolved from the SDL_GameControllerDB (Sprint 13.6).
 * The shell's trusted evdev path uses the same database as the game path. */
static const playos_button_mask_t DB_BUTTON_MASKS[PLAYOS_DB_BTN_COUNT] = {
    PLAYOS_BUTTON_SOUTH,   /* A */
    PLAYOS_BUTTON_EAST,    /* B */
    PLAYOS_BUTTON_WEST,    /* X */
    PLAYOS_BUTTON_NORTH,   /* Y */
    PLAYOS_BUTTON_SELECT,
    PLAYOS_BUTTON_START,
    PLAYOS_BUTTON_L3,
    PLAYOS_BUTTON_R3,
    PLAYOS_BUTTON_L1,
    PLAYOS_BUTTON_R1,
};

static void shell_input_detect_face_swap(struct playos_shell *s)
{
    s->gamepad_face_swap = 0;
    s->input.db_from = 0;
    playos_db_default_remap(&s->input.db_remap);
    if (s->evdev_fd < 0)
        return;

    char name[256] = {0};
    char phys[256] = {0};
    ioctl(s->evdev_fd, EVIOCGNAME(sizeof(name) - 1), name);
    ioctl(s->evdev_fd, EVIOCGPHYS(sizeof(phys) - 1), phys);

    s->gamepad_face_swap = shell_input_rog_ally_face_swap(name, phys);
    PLAYOS_LOG_I("input", "gamepad face-swap quirk %s (name='%s' phys='%s' profile=%s)",
                 s->gamepad_face_swap ? "ON" : "off", name, phys,
                 playos_device_profile_id());

    /* The devd virtual pad emits BTN_* codes in their natural Linux order; a
     * DB entry matched by its Xbox GUID can remap START/X/Y to wrong buttons.
     * Keep the default remap for it so automated UI driving is reliable. */
    if (strcmp(name, "PlayOS Virtual Gamepad") == 0) {
        PLAYOS_LOG_I("input", "virtual gamepad uses default evdev remap");
        return;
    }

    /* Resolve the SDL_GameControllerDB entry (Sprint 13.6). */
    struct input_id id;
    memset(&id, 0, sizeof(id));
    ioctl(s->evdev_fd, EVIOCGID, &id);

    struct playos_db_evdev_tables tables;
    if (playos_db_build_tables(s->evdev_fd, &tables) == 0 &&
        playos_db_resolve(&tables, id.bustype, id.vendor, id.product,
                          id.version, &s->input.db_remap) == 0) {
        s->input.db_from = 1;
        PLAYOS_LOG_I("input", "gamepad DB entry matched (name='%s' "
                     "bustype=%04x vendor=%04x product=%04x)",
                     name, id.bustype, id.vendor, id.product);
    } else {
        PLAYOS_LOG_I("input", "no gamepad DB entry for '%s' "
                     "(bustype=%04x vendor=%04x product=%04x) — Xbox fallback",
                     name, id.bustype, id.vendor, id.product);
    }
}

/* Sprint 43: prefer a dev-only virtual pad by exact name so the harness can
 * drive the UI while the real Ally pad is still present. */
static int
find_named_gamepad(const char *want)
{
    DIR *dir = opendir("/dev/input");
    if (!dir)
        return -1;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;
        char path[320];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (is_gamepad_device(fd)) {
            char name[256] = {0};
            ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            if (strcmp(name, want) == 0) {
                closedir(dir);
                return fd;
            }
        }
        close(fd);
    }
    closedir(dir);
    return -1;
}

static int find_gamepad_device(void)
{
    int preferred = find_named_gamepad("PlayOS Virtual Gamepad");
    if (preferred >= 0) {
        PLAYOS_LOG_I("input", "selected virtual gamepad 'PlayOS Virtual Gamepad' (fd=%d)",
                     preferred);
        return preferred;
    }

    PLAYOS_LOG_I("input", "scanning /dev/input/event* for gamepad...");

    DIR *dir = opendir("/dev/input");
    if (!dir) {
        PLAYOS_LOG_W("input", "cannot open /dev/input: %s", strerror(errno));
        return -1;
    }

    int best_fd = -1;
    int scanned = 0, skipped = 0;
    char best_name[256] = {0};

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;
        scanned++;

        char path[320];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);

        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            skipped++;
            continue;
        }

        if (is_gamepad_device(fd)) {
            /* Check for Xbox/ASUS gamepad by name */
            char name[256] = {0};
            ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);

            /* Prefer Xbox/Ally/PlayStation controllers over generic HID */
            if (strstr(name, "Xbox") || strstr(name, "xbox") ||
                strstr(name, "X-Box") ||
                strstr(name, "Microsoft") ||
                strstr(name, "ASUE") ||        /* ASUS ROG Ally (all models) */
                strstr(name, "ASUS") ||
                strstr(name, "ROG Ally") ||
                strstr(name, "Gamepad") ||
                strstr(name, "Sony") ||
                strstr(name, "DualSense") ||
                strstr(name, "DualShock") ||
                strstr(name, "Wireless Controller")) {
                PLAYOS_LOG_I("input", "found gamepad: '%s' (%s) fd=%d",
                             name, path, fd);
                if (best_fd >= 0)
                    close(best_fd);
                closedir(dir);
                return fd;
            }

            /* Keep the first viable fallback */
            if (best_fd < 0) {
                best_fd = fd;
                snprintf(best_name, sizeof(best_name), "%.*s",
                         (int)(sizeof(best_name) - 1), name);
                PLAYOS_LOG_I("input", "found gamepad (fallback): '%s' (%s)",
                             name, path);
            } else {
                PLAYOS_LOG_D("input", "ignoring additional gamepad: %s (%s)",
                             name, path);
                close(fd);
            }
        } else {
            skipped++;
            close(fd);
        }
    }

    closedir(dir);

    if (best_fd >= 0) {
        PLAYOS_LOG_I("input", "scan complete: selected '%s' (fd=%d) "
                     "out of %d devices (%d not gamepads)",
                     best_name, best_fd, scanned, skipped);
    } else {
        PLAYOS_LOG_W("input", "scan complete: NO gamepad found "
                     "(%d devices scanned, %d failed/skipped)",
                     scanned, skipped);
    }

    return best_fd;
}

/* ── Reserved-button device discovery ─────────────────────────────────── */

/* The ROG Ally exposes the Home button and the Armoury Crate / Command
 * Center / volume keys on evdev nodes that are separate from the main
 * gamepad node. These nodes report only the reserved keys, so they are
 * matched by capability bits rather than by name. */
static int is_reserved_home_device(int fd)
{
    unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return 0;

    return TEST_BIT(BTN_MODE, key_bits) &&
           !TEST_BIT(BTN_SOUTH, key_bits);
}

static int is_reserved_vendor_device(int fd)
{
    unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return 0;

    int has_reserved_keys =
        TEST_BIT(KEY_VOLUMEUP,        key_bits) ||
        TEST_BIT(KEY_VOLUMEDOWN,      key_bits) ||
        TEST_BIT(KEY_PROG1,           key_bits) ||
        TEST_BIT(KEY_PROG2,           key_bits) ||
        TEST_BIT(BTN_TRIGGER_HAPPY1,  key_bits) ||
        TEST_BIT(BTN_TRIGGER_HAPPY2,  key_bits);

    return has_reserved_keys &&
           !TEST_BIT(BTN_SOUTH, key_bits) &&
           !TEST_BIT(BTN_MODE,  key_bits);
}

/* The ROG Ally exposes the hardware power button as an ACPI "Power Button"
 * (and a separate "Sleep Button") evdev node. Both report KEY_POWER /
 * KEY_SLEEP and no gamepad buttons. The shell owns these: games must never
 * receive a power/suspend key, so we keep them on a dedicated reserved node. */
static int is_reserved_power_device(int fd)
{
    unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return 0;

    return (TEST_BIT(KEY_POWER, key_bits) ||
            TEST_BIT(KEY_SLEEP, key_bits)) &&
           !TEST_BIT(BTN_SOUTH, key_bits) &&
           !TEST_BIT(BTN_MODE,  key_bits);
}

/* Append one reserved node fd to the shell's drain list (P1-S2: one entry per
 * unique device path; the caller closes fd when it was not added). */
static int
shell_input_add_reserved_fd(struct playos_shell *s, int fd, const char *name,
                            const char *path)
{
    int rc = shell_fd_table_add(s->reserved_fds, &s->reserved_fd_count,
                                SHELL_FD_TABLE_MAX, fd, path, name);

    if (rc == 1)
        return 1;
    if (rc == 0)
        PLAYOS_LOG_W("input", "duplicate reserved node %s; skipping", path);
    else
        PLAYOS_LOG_W("input", "too many reserved nodes; dropping '%s'", name);
    return 0;
}

/* Open ALL reserved Asus/vendor/home evdev nodes, one fd per unique device
 * path.
 *
 * Sprint 9 input retest showed the ROG Ally exposes three "Asus Keyboard"
 * nodes (event6/7/8 in that build). The old per-role discovery opened
 * event8 twice — once as the vendor node and again as the volume node — and
 * never opened event6/event7, so KEY_VOLUMEUP/DOWN never reached the shell.
 * We now scan once, exclude the gamepad, dedup by device path via
 * fd_table.h (P1-S2), and keep every node that is an Asus node or matches the
 * home/vendor/power capability matchers. Volume keys are then decoded from
 * whichever node actually emits them. */
static void
shell_input_open_reserved_nodes(struct playos_shell *s)
{
    PLAYOS_LOG_I("input", "scanning /dev/input/event* for reserved nodes...");

    /* P1-S2: never leak fds when this runs again (re-init / rediscovery). */
    shell_fd_table_close_all(s->reserved_fds, &s->reserved_fd_count);

    DIR *dir = opendir("/dev/input");
    if (!dir) {
        PLAYOS_LOG_W("input", "cannot open /dev/input: %s", strerror(errno));
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;

        char path[320];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);

        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;

        /* The main gamepad node must stay on s->evdev_fd only. */
        if (is_gamepad_device(fd)) {
            close(fd);
            continue;
        }

        char name[256] = {0};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);

        int asus   = strstr(name, "Asus") || strstr(name, "asus") ||
                     strstr(name, "ASUS");
        int home   = is_reserved_home_device(fd);
        int vendor = is_reserved_vendor_device(fd);
        int power  = is_reserved_power_device(fd);

        /* Priority: home → asus → vendor → power. Power comes last so the
         * Asus Keyboard node (vendor) and any Asus-named node keep their
         * existing roles; only genuine ACPI "Power Button"/"Sleep Button"
         * nodes fall through to the power role. */
        const char *role = NULL;
        if (home)
            role = "home";
        else if (asus)
            role = "asus";
        else if (vendor)
            role = "vendor";
        else if (power)
            role = "power";

        if (role) {
            if (shell_input_add_reserved_fd(s, fd, role, path)) {
                PLAYOS_LOG_I("input",
                             "opened reserved %s node: '%s' (%s) fd=%d",
                             role, name, path, fd);
            } else {
                close(fd);
            }
        } else {
            PLAYOS_LOG_D("input", "skipping non-reserved node '%s' (%s)",
                         name, path);
            close(fd);
        }
    }

    closedir(dir);

    if (s->reserved_fd_count == 0)
        PLAYOS_LOG_D("input", "no reserved nodes found");
}

/* One-time diagnostic: dump /proc/bus/input/devices to the persistent log so
 * a future log-only investigation can see the full kernel input topology even
 * without hardware access. Per-node names/phys/evbits are also logged by
 * shell_input_dump_capabilities() below. */
static void shell_input_dump_proc_devices(void)
{
    static int dumped = 0;
    if (dumped)
        return;
    dumped = 1;

    FILE *fp = fopen("/proc/bus/input/devices", "r");
    if (!fp) {
        PLAYOS_LOG_W("input", "cannot open /proc/bus/input/devices: %s",
                     strerror(errno));
        return;
    }

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        PLAYOS_LOG_I("input", "proc-input: %s", line);
    }

    fclose(fp);
}

/* One-time diagnostic: dump every /dev/input/event* node's name, phys and the
 * reserved-key bits we care about. This correlates the shell's evdev view with
 * the kernel's dmesg input registrations and confirms exactly which node
 * carries volume / Command Center / Armoury keys. */
static void shell_input_dump_capabilities(void)
{
    static int dumped = 0;
    if (dumped)
        return;
    dumped = 1;

    DIR *dir = opendir("/dev/input");
    if (!dir)
        return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;

        char path[320];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);

        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;

        char name[256] = {0};
        char phys[256] = {0};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys);

        unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) == 0) {
            struct {
                const char *label;
                unsigned int code;
            } interesting[] = {
                { "BTN_SOUTH",          BTN_SOUTH },
                { "BTN_MODE",           BTN_MODE },
                { "KEY_VOLUMEUP",       KEY_VOLUMEUP },
                { "KEY_VOLUMEDOWN",     KEY_VOLUMEDOWN },
                { "KEY_PROG1",          KEY_PROG1 },
                { "KEY_PROG2",          KEY_PROG2 },
                { "BTN_TRIGGER_HAPPY1", BTN_TRIGGER_HAPPY1 },
                { "BTN_TRIGGER_HAPPY2", BTN_TRIGGER_HAPPY2 },
                { "KEY_F15",            KEY_F15 },
                { "KEY_F16",            KEY_F16 },
                { "KEY_F17",            KEY_F17 },
                { "KEY_F18",            KEY_F18 },
            };

            char bits[256] = {0};
            size_t off = 0;
            for (size_t i = 0;
                 i < sizeof(interesting) / sizeof(interesting[0]); i++) {
                if (TEST_BIT(interesting[i].code, key_bits)) {
                    int n = snprintf(bits + off, sizeof(bits) - off,
                                     "%s%s", off ? "," : "",
                                     interesting[i].label);
                    if (n > 0 && (size_t)n < sizeof(bits) - off)
                        off += (size_t)n;
                    else
                        break;
                }
            }

            PLAYOS_LOG_I("input",
                         "input node %s name='%s' phys='%s' keys=[%s]",
                         path, name, phys, off ? bits : "(none)");
        }

        close(fd);
    }

    closedir(dir);
}

/* Normalize an analog trigger raw value into [0.0, 1.0]. */
static float
shell_input_normalize_trigger(int value, int min, int max, int calibrated)
{
    if (!calibrated || max <= min) {
        /* Unknown range: assume the common xpad-style 0..255 scale. */
        float v = (float)value / 255.0f;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return v;
    }

    float v = (float)(value - min) / (float)(max - min);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return v;
}

/* Single source of truth for the shell's stick deadzone. Matches the
 * platform API backend (backend_evdev.c normalize_stick) so the shell and
 * games agree on where the center deadzone begins. No post-deadzone
 * rescale: the value snaps to 0 inside the band and is passed through
 * unchanged outside it, which keeps movement predictable in the Live Input
 * Test. */
#define SHELL_STICK_DEADZONE 0.05f

/* Normalize an analog stick raw value into [-1.0, 1.0].
 * Center is the midpoint of the calibrated range; Y up is negative (the
 * PlayOS convention). The dead zone is the fixed SHELL_STICK_DEADZONE. */
static float
shell_input_normalize_stick(const struct playos_shell *s, int axis, int value)
{
    int min, max;

    if (axis >= 0 && axis < 4 && s->stick_cal[axis].calibrated) {
        min = s->stick_cal[axis].min;
        max = s->stick_cal[axis].max;
    } else {
        /* Unknown range: assume the common xpad-style -32768..32767 scale. */
        min = -32768;
        max = 32767;
    }

    float center = (float)(min + max) * 0.5f;
    float half   = (float)(max - min) * 0.5f;
    if (half <= 0.0f)
        return 0.0f;

    float v = ((float)value - center) / half;
    if (v < -1.0f) v = -1.0f;
    if (v > 1.0f) v = 1.0f;

    if (v > -SHELL_STICK_DEADZONE && v < SHELL_STICK_DEADZONE)
        return 0.0f;

    return v;
}

/* Read ABS_Z / ABS_RZ ranges from the gamepad node. Trigger axes are
 * analog pedals, so the Live Input Test needs real min/max rather than
 * treating them as buttons. */
static void
shell_input_read_trigger_calibration(struct playos_shell *s)
{
    s->trigger_lt_calibrated = false;
    s->trigger_rt_calibrated = false;
    s->trigger_lt_min = s->trigger_lt_max = 0;
    s->trigger_rt_min = s->trigger_rt_max = 0;

    if (s->evdev_fd < 0)
        return;

    struct input_absinfo absinfo;

    if (s->input.db_remap.abs_left_trigger >= 0 &&
        ioctl(s->evdev_fd, EVIOCGABS(s->input.db_remap.abs_left_trigger),
              &absinfo) == 0 &&
        absinfo.maximum > absinfo.minimum) {
        s->trigger_lt_min = absinfo.minimum;
        s->trigger_lt_max = absinfo.maximum;
        s->trigger_lt_calibrated = true;
    }

    if (s->input.db_remap.abs_right_trigger >= 0 &&
        ioctl(s->evdev_fd, EVIOCGABS(s->input.db_remap.abs_right_trigger),
              &absinfo) == 0 &&
        absinfo.maximum > absinfo.minimum) {
        s->trigger_rt_min = absinfo.minimum;
        s->trigger_rt_max = absinfo.maximum;
        s->trigger_rt_calibrated = true;
    }

    PLAYOS_LOG_I("input",
                 "trigger calibration LT[%d..%d]%s RT[%d..%d]%s",
                 s->trigger_lt_min, s->trigger_lt_max,
                 s->trigger_lt_calibrated ? "" : " (fallback 0..255)",
                 s->trigger_rt_min, s->trigger_rt_max,
                 s->trigger_rt_calibrated ? "" : " (fallback 0..255)");
}

/* Read ABS_X/Y/RX/RY ranges from the gamepad node. The Live Input Test
 * visualizes the sticks, so it needs the real min/max rather than assuming
 * the xpad-style -32768..32767 scale. flat is still captured and logged for
 * diagnostics, but normalization uses a fixed 5% dead zone (see
 * shell_input_normalize_stick). */
static void
shell_input_read_stick_calibration(struct playos_shell *s)
{
    static const struct {
        int  axis;
        const char *label;
    } sticks[] = {
        { PLAYOS_AXIS_LEFT_X,  "LX" },
        { PLAYOS_AXIS_LEFT_Y,  "LY" },
        { PLAYOS_AXIS_RIGHT_X, "RX" },
        { PLAYOS_AXIS_RIGHT_Y, "RY" },
    };
    const int abs_codes[] = {
        s->input.db_remap.abs_left_x,
        s->input.db_remap.abs_left_y,
        s->input.db_remap.abs_right_x,
        s->input.db_remap.abs_right_y,
    };

    for (size_t i = 0; i < sizeof(sticks) / sizeof(sticks[0]); i++) {
        s->stick_cal[sticks[i].axis].min = 0;
        s->stick_cal[sticks[i].axis].max = 0;
        s->stick_cal[sticks[i].axis].flat = 0;
        s->stick_cal[sticks[i].axis].calibrated = false;
    }

    if (s->evdev_fd < 0)
        return;

    struct input_absinfo absinfo;
    for (size_t i = 0; i < sizeof(sticks) / sizeof(sticks[0]); i++) {
        if (abs_codes[i] >= 0 &&
            ioctl(s->evdev_fd, EVIOCGABS(abs_codes[i]), &absinfo) == 0 &&
            absinfo.maximum > absinfo.minimum) {
            s->stick_cal[sticks[i].axis].min = absinfo.minimum;
            s->stick_cal[sticks[i].axis].max = absinfo.maximum;
            s->stick_cal[sticks[i].axis].flat = absinfo.flat;
            s->stick_cal[sticks[i].axis].calibrated = true;
            PLAYOS_LOG_I("input", "stick calibration %s[%d..%d] flat=%d",
                         sticks[i].label, absinfo.minimum, absinfo.maximum,
                         absinfo.flat);
        } else {
            PLAYOS_LOG_I("input", "stick calibration %s (fallback -32768..32767)",
                         sticks[i].label);
        }
    }
}

/* ── Public API ──────────────────────────────────────────────────────── */

static int
is_touchscreen_device(int fd)
{
    unsigned long abs_bits[EVDEV_BITS(ABS_MAX)] = {0};
    unsigned long key_bits[EVDEV_BITS(KEY_MAX)] = {0};
    int mt, st;

    if (is_gamepad_device(fd))
        return 0;
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0)
        return 0;
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return 0;
    mt = TEST_BIT(ABS_MT_POSITION_X, abs_bits) &&
         TEST_BIT(ABS_MT_POSITION_Y, abs_bits);
    st = TEST_BIT(BTN_TOUCH, key_bits) &&
         TEST_BIT(ABS_X, abs_bits) && TEST_BIT(ABS_Y, abs_bits);
    return mt || st;
}

static int
find_touch_device(char *path_out, size_t outsz)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    int found = -1;

    if (path_out && outsz)
        path_out[0] = '\0';
    if (!d)
        return -1;
    while ((e = readdir(d)) != NULL) {
        char path[300];
        char name[128] = {0};
        int fd;

        if (strncmp(e->d_name, "event", 5) != 0)
            continue;
        snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (is_touchscreen_device(fd)) {
            ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            if (path_out && outsz)
                snprintf(path_out, outsz, "%.*s", (int)(outsz - 1), path);
            PLAYOS_LOG_I("input", "touchscreen wake node '%s' (%s) fd=%d",
                         name, path, fd);
            found = fd;
            break;
        }
        close(fd);
    }
    closedir(d);
    return found;
}

int shell_input_init(struct playos_shell *s)
{
    shell_input_state_reset(&s->input);

    shell_input_script_reset(&s->input_script);
    {
        const char *script_path = getenv("PLAYOS_DEBUG_INPUT_SCRIPT");

        if (script_path && script_path[0]) {
            char serr[128] = {0};
            int n = shell_input_script_parse(&s->input_script, script_path,
                                             serr, sizeof(serr));

            if (n < 0) {
                PLAYOS_LOG_W("input", "input script %s not loaded: %s",
                             script_path, serr[0] ? serr : "error");
            } else {
                PLAYOS_LOG_I("input",
                             "input script %s loaded (%d event(s)%s)",
                             script_path, n,
                             s->input_script.dropped
                                 ? ", invalid lines skipped" : "");
            }
        }
    }

    PLAYOS_LOG_I("input", "device profile %s (schema %d) active "
                 "(effective input.basic=%d touch=%d)",
                 playos_device_profile_id(),
                 playos_device_profile_schema_version(),
                 playos_device_has_capability("input.basic"),
                 playos_device_has_capability("input.touch"));
    shell_input_dump_proc_devices();
    shell_input_dump_capabilities();

    /* Watch /dev/input for CREATE/DELETE so a late-appearing gamepad (driver
     * load, USB/Bluetooth hotplug) is picked up immediately instead of waiting
     * out the poll-time retry throttle. Best-effort: input still works if the
     * watch cannot be installed. */
    s->input_inotify_fd = -1;
    s->input_inotify_wd = -1;
    s->input_inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (s->input_inotify_fd >= 0) {
        s->input_inotify_wd = inotify_add_watch(s->input_inotify_fd,
                                                "/dev/input",
                                                IN_CREATE | IN_DELETE | IN_ATTRIB);
        if (s->input_inotify_wd < 0) {
            PLAYOS_LOG_W("input", "cannot watch /dev/input: %s", strerror(errno));
            close(s->input_inotify_fd);
            s->input_inotify_fd = -1;
        }
    } else {
        PLAYOS_LOG_W("input", "inotify unavailable: %s", strerror(errno));
    }

    s->evdev_fd = find_gamepad_device();

    /* Reserved-button nodes are best-effort: they are separate evdev
     * streams on the ROG Ally and must not block normal input when absent.
     * Open every Asus/vendor/home node exactly once. */
    shell_input_open_reserved_nodes(s);
    s->touch_fd = find_touch_device(s->touch_path, sizeof(s->touch_path));
    s->touch_event = false;

    s->trigger_lt_calibrated = false;
    s->trigger_rt_calibrated = false;
    s->trigger_lt_min = s->trigger_lt_max = 0;
    s->trigger_rt_min = s->trigger_rt_max = 0;

    s->raw_evdev_valid = false;
    s->raw_evdev_type = 0;
    s->raw_evdev_code = 0;
    s->raw_evdev_value = 0;
    s->raw_evdev_dev[0] = '\0';

    memset(&s->controller, 0, sizeof(s->controller));
    memset(&s->controller_prev, 0, sizeof(s->controller_prev));
    s->buttons_pressed = 0;

    if (s->evdev_fd < 0) {
        PLAYOS_LOG_W("input", "no gamepad device found");
        return -1;
    }

    shell_input_detect_face_swap(s);

    shell_input_read_trigger_calibration(s);
    shell_input_read_stick_calibration(s);

    return 0;
}

/* Update a button bit and record a press edge.
 * ev.value semantics: 0 = release, 1 = press, 2 = auto-repeat.
 * Only a genuine press (value == 1) is an edge; auto-repeat is not. */
static void
input_apply_button(struct playos_shell *s, playos_button_mask_t mask, int value)
{
    if (value) {
        if (value == 1)
            s->buttons_pressed |= mask;
        s->controller.buttons |= mask;
    } else {
        s->controller.buttons &= ~mask;
    }
}

/* Hardware volume keys (vendor node). Step in 5% increments; act on any
 * non-zero value (including auto-repeat), ignore release. */
static void shell_input_volume_adjust(struct playos_shell *s, float delta)
{
    PlayOSAudioInfo info;
    if (playos_audio_get_info(&info) != 0) {
        PLAYOS_LOG_W("input", "volume adjust: cannot read audio info");
        return;
    }

    float next = info.master_volume + delta;
    if (next < 0.0f) next = 0.0f;
    if (next > 1.0f) next = 1.0f;

    if (playos_audio_set_master_volume(next) == 0) {
        s->audio_volume_percent = (int)(next * 100.0f + 0.5f);
        settings_mark_dirty(s);
        PLAYOS_LOG_D("input", "volume set to %.2f", next);
    } else {
        PLAYOS_LOG_W("input", "volume adjust denied (%.2f)", next);
    }
}

/* Decode a single evdev event into shell state.
 * Returns 1 on EV_SYN (end of one kernel frame), 0 otherwise. */
static int shell_input_process_event(struct playos_shell *s,
                                     const struct input_event *ev,
                                     int face_swap, int from_gamepad)
{
    switch (ev->type) {
    case EV_KEY: {
        uint16_t code = ev->code;
        if (face_swap) {
            if (code == BTN_WEST)
                code = BTN_NORTH;
            else if (code == BTN_NORTH)
                code = BTN_WEST;
        }

        /* Standard buttons through the per-device DB remap. */
        for (size_t i = 0; i < PLAYOS_DB_BTN_COUNT; i++) {
            if ((int)code == s->input.db_remap.buttons[i]) {
                input_apply_button(s, DB_BUTTON_MASKS[i], ev->value);
                return 0;
            }
        }

        /* D-pad as buttons (pads without an ABS_HAT). */
        if (s->input.db_remap.dpad_hat_x < 0) {
            if ((int)code == s->input.db_remap.dpad_btn_up) {
                input_apply_button(s, PLAYOS_BUTTON_DPAD_UP, ev->value);
                return 0;
            }
            if ((int)code == s->input.db_remap.dpad_btn_down) {
                input_apply_button(s, PLAYOS_BUTTON_DPAD_DOWN, ev->value);
                return 0;
            }
            if ((int)code == s->input.db_remap.dpad_btn_left) {
                input_apply_button(s, PLAYOS_BUTTON_DPAD_LEFT, ev->value);
                return 0;
            }
            if ((int)code == s->input.db_remap.dpad_btn_right) {
                input_apply_button(s, PLAYOS_BUTTON_DPAD_RIGHT, ev->value);
                return 0;
            }
        }

        /* Sprint 89: reserved/volume actions resolve through the active
         * device profile first (libplayos), with the built-in Xbox/ASUS
         * aliases kept inside the API fallback. Standard face buttons stay
         * on the per-device DB + Ally face-swap path above. */
        {
            PlayOSDeviceInputAction action = playos_device_input_action(code);

            if (action == PLAYOS_DEVICE_ACTION_HOME) {
                /* Keyboard/vendor Armoury Crate is intercepted and toggled by
                 * the compositor's seat listener; only a gamepad BTN_MODE
                 * needs the shell's ShowOverlay path. */
                if (from_gamepad)
                    input_apply_button(s, PLAYOS_BUTTON_SYSTEM, ev->value);
                return 0;
            }
            if (action == PLAYOS_DEVICE_ACTION_QUICK_SETTINGS) {
                input_apply_button(s, PLAYOS_BUTTON_QUICK_MENU, ev->value);
                return 0;
            }
            if (action == PLAYOS_DEVICE_ACTION_VOLUME_UP) {
                s->volume_up_held = (ev->value != 0);
                if (ev->value)
                    shell_input_volume_adjust(s, 0.05f);
                return 0;
            }
            if (action == PLAYOS_DEVICE_ACTION_VOLUME_DOWN) {
                s->volume_down_held = (ev->value != 0);
                if (ev->value)
                    shell_input_volume_adjust(s, -0.05f);
                return 0;
            }
        }

        switch (code) {
        /* ── D-pad as buttons (hid-asus and some drivers report both
         *     ABS_HAT and BTN_DPAD_*; keep the legacy fallback) ── */
        case BTN_DPAD_UP:
            input_apply_button(s, PLAYOS_BUTTON_DPAD_UP, ev->value);
            break;
        case BTN_DPAD_DOWN:
            input_apply_button(s, PLAYOS_BUTTON_DPAD_DOWN, ev->value);
            break;
        case BTN_DPAD_LEFT:
            input_apply_button(s, PLAYOS_BUTTON_DPAD_LEFT, ev->value);
            break;
        case BTN_DPAD_RIGHT:
            input_apply_button(s, PLAYOS_BUTTON_DPAD_RIGHT, ev->value);
            break;

        /* ── Reserved: SYSTEM (Xbox Guide / Armoury Crate) ── */
        case BTN_MODE:
        case KEY_PROG1:
        case BTN_TRIGGER_HAPPY1:
        case KEY_F17:  /* ROG Ally Armoury Crate (long-press, hid-asus) */
            /* Keyboard/vendor Armoury Crate is intercepted and toggled by
             * the compositor's seat listener; do not also drive it from the
             * shell or the second press races back into ShowOverlay. Only a
             * gamepad BTN_MODE needs the shell's ShowOverlay path. */
            if (from_gamepad)
                input_apply_button(s, PLAYOS_BUTTON_SYSTEM, ev->value);
            break;
        case KEY_F18:  /* ROG Ally Armoury Crate long-press release marker */
            /* hid-asus emits F18 on release of the long-press. Treat any
             * non-zero F18 as the SYSTEM release so the button does not
             * stick. */
            if (ev->value) {
                s->controller.buttons &= ~PLAYOS_BUTTON_SYSTEM;
                s->buttons_pressed &= ~PLAYOS_BUTTON_SYSTEM;
            }
            break;

        /* ── Reserved: QUICK_MENU (Command Center / meta keys) ── */
        case KEY_F16:  /* ROG Ally Command Center (QAM, hid-asus) */
        case KEY_PROG2:
        case BTN_TRIGGER_HAPPY2:
        case KEY_LEFTMETA:
        case KEY_RIGHTMETA:
            input_apply_button(s, PLAYOS_BUTTON_QUICK_MENU, ev->value);
            break;

        /* ── Hardware volume keys (vendor node) ── */
        case KEY_VOLUMEUP:
            s->volume_up_held = (ev->value != 0);
            if (ev->value)
                shell_input_volume_adjust(s, 0.05f);
            break;
        case KEY_VOLUMEDOWN:
            s->volume_down_held = (ev->value != 0);
            if (ev->value)
                shell_input_volume_adjust(s, -0.05f);
            break;

        /* ── ROG Ally rear macro buttons (M1/M2) ──
         * Both rear macro buttons arrive as KEY_CUT (0x089) on this
         * hardware, so they are indistinguishable at the evdev level.
         * Tracked shell-local (not a public game button) for the Live
         * Input Test only. */
        case KEY_CUT:
            if (ev->value != 0 && !s->rear_macro_held)
                s->rear_macro_pressed = true;
            s->rear_macro_held = (ev->value != 0);
            break;

        /* ── Hardware power / sleep keys (ACPI power node) ── */
        case KEY_POWER:
        case KEY_SLEEP:
            input_apply_button(s, PLAYOS_BUTTON_POWER, ev->value);
            break;
        }
        break;
    }

    case EV_ABS:
        /* Analog sticks are bidirectional axes. Deflection past half-travel
         * counts as UI activity (full-rate redraw while scrolling); values
         * inside the resting deadzone do not. */
        if (ev->code == s->input.db_remap.abs_left_x) {
            float v = shell_input_normalize_stick(s, PLAYOS_AXIS_LEFT_X,
                                                  ev->value);
            s->controller.axes[PLAYOS_AXIS_LEFT_X] = v;
            if (v > 0.5f || v < -0.5f)
                s->last_input_activity = s->elapsed_time;
        } else if (ev->code == s->input.db_remap.abs_left_y) {
            float v = shell_input_normalize_stick(s, PLAYOS_AXIS_LEFT_Y,
                                                  ev->value);
            s->controller.axes[PLAYOS_AXIS_LEFT_Y] = v;
            if (v > 0.5f || v < -0.5f)
                s->last_input_activity = s->elapsed_time;
        } else if (ev->code == s->input.db_remap.abs_right_x) {
            float v = shell_input_normalize_stick(s, PLAYOS_AXIS_RIGHT_X,
                                                  ev->value);
            s->controller.axes[PLAYOS_AXIS_RIGHT_X] = v;
            if (v > 0.5f || v < -0.5f)
                s->last_input_activity = s->elapsed_time;
        } else if (ev->code == s->input.db_remap.abs_right_y) {
            float v = shell_input_normalize_stick(s, PLAYOS_AXIS_RIGHT_Y,
                                                  ev->value);
            s->controller.axes[PLAYOS_AXIS_RIGHT_Y] = v;
            if (v > 0.5f || v < -0.5f)
                s->last_input_activity = s->elapsed_time;
        }
        /* Analog triggers are pedals, not buttons. */
        else if (ev->code == s->input.db_remap.abs_left_trigger) {
            s->controller.axes[PLAYOS_AXIS_LEFT_TRIGGER] =
                shell_input_normalize_trigger(ev->value,
                                              s->trigger_lt_min,
                                              s->trigger_lt_max,
                                              s->trigger_lt_calibrated);
        } else if (ev->code == s->input.db_remap.abs_right_trigger) {
            s->controller.axes[PLAYOS_AXIS_RIGHT_TRIGGER] =
                shell_input_normalize_trigger(ev->value,
                                              s->trigger_rt_min,
                                              s->trigger_rt_max,
                                              s->trigger_rt_calibrated);
        }
        /* D-pad as ABS_HAT (xpad driver).
         * Mutually exclusive: LEFT clears RIGHT, UP clears DOWN. */
        else if (s->input.db_remap.dpad_hat_x >= 0 &&
                 ev->code == s->input.db_remap.dpad_hat_x) {
            playos_button_mask_t before = s->controller.buttons
                & (PLAYOS_BUTTON_DPAD_LEFT | PLAYOS_BUTTON_DPAD_RIGHT);
            playos_button_mask_t after;

            s->controller.buttons &= ~(PLAYOS_BUTTON_DPAD_LEFT |
                                       PLAYOS_BUTTON_DPAD_RIGHT);
            if (ev->value < 0)
                s->controller.buttons |= PLAYOS_BUTTON_DPAD_LEFT;
            else if (ev->value > 0)
                s->controller.buttons |= PLAYOS_BUTTON_DPAD_RIGHT;
            after = s->controller.buttons
                & (PLAYOS_BUTTON_DPAD_LEFT | PLAYOS_BUTTON_DPAD_RIGHT);
            s->buttons_pressed |= after & ~before;
        } else if (s->input.db_remap.dpad_hat_x >= 0 &&
                   ev->code == s->input.db_remap.dpad_hat_x + 1) {
            playos_button_mask_t before = s->controller.buttons
                & (PLAYOS_BUTTON_DPAD_UP | PLAYOS_BUTTON_DPAD_DOWN);
            playos_button_mask_t after;

            s->controller.buttons &= ~(PLAYOS_BUTTON_DPAD_UP |
                                       PLAYOS_BUTTON_DPAD_DOWN);
            if (ev->value < 0)
                s->controller.buttons |= PLAYOS_BUTTON_DPAD_UP;
            else if (ev->value > 0)
                s->controller.buttons |= PLAYOS_BUTTON_DPAD_DOWN;
            after = s->controller.buttons
                & (PLAYOS_BUTTON_DPAD_UP | PLAYOS_BUTTON_DPAD_DOWN);
            s->buttons_pressed |= after & ~before;
        }
        break;

    case EV_SYN:
        return 1;
    }

    return 0;
}

/* Returns 1 when the fd reported ENODEV/EBADF/EIO (device gone); the caller
 * closes it and marks it for reopening (P1-S2). */
static int shell_input_drain_fd(struct playos_shell *s, int fd, const char *name)
{
    if (fd < 0)
        return 0;

    /* ROG Ally face-swap quirk applies to the gamepad node only, and only
     * when no SDL_GameControllerDB entry matched (the entry already encodes
     * the correct X/Y). */
    int face_swap = (s->gamepad_face_swap && !s->input.db_from && name &&
                     strcmp(name, "gamepad") == 0);

    /* Raw-code diagnostics for the reserved nodes only. The ROG Ally's
     * Command Center / Armoury Crate buttons arrive as KEY_F16/F17/F18
     * rather than the PROG / TRIGGER_HAPPY codes the original discovery
     * expected, so tracing raw codes is how we confirm the mapping. Every
     * reserved node (home/asus/vendor) is logged; the gamepad is excluded
     * because sticks/triggers would flood the log with EV_ABS spam. */
    int raw_log = (name && name[0] && strcmp(name, "gamepad") != 0);

    /* Env-gated latency instrumentation. When PLAYOS_INPUT_LATENCY_LOG is set,
     * log (at most once per second) how old each drained evdev event is:
     * ev.time carries the kernel CLOCK_MONOTONIC timestamp at event
     * generation, so age = drain_time - event_time is queue-to-drain latency.
     * Off by default — per-event gettimeofday/clock_gettime is otherwise
     * wasted work on a 60 FPS shell. */
    static int latency_enabled = -1;
    static double last_latency_log = 0.0;
    if (latency_enabled < 0)
        latency_enabled = getenv("PLAYOS_INPUT_LATENCY_LOG") != NULL;

    struct input_event ev;
    ssize_t rn;
    while ((rn = read(fd, &ev, sizeof(ev))) == sizeof(ev)) {
        if (latency_enabled == 1) {
            struct timespec now_ts;
            clock_gettime(CLOCK_MONOTONIC, &now_ts);
            double now_s = (double)now_ts.tv_sec + now_ts.tv_nsec * 1e-9;
            double ev_s = (double)ev.time.tv_sec + ev.time.tv_usec * 1e-6;
            double age_ms = (now_s - ev_s) * 1000.0;
            if (s->elapsed_time - last_latency_log >= 1.0) {
                PLAYOS_LOG_I("input", "latency %s age=%.3f ms (monotonic)",
                             name, age_ms);
                last_latency_log = s->elapsed_time;
            }
        }

        if (raw_log && ev.type == EV_KEY) {
            PLAYOS_LOG_D("input", "%s raw EV_KEY code=0x%x value=%d",
                         name, ev.code, ev.value);
        }

        /* Keep the latest non-SYN, non-zero event so the Live Input Test can
         * show the raw evdev code for ANY monitored input, not just decoded
         * gamepad buttons (covers volume keys, reserved keys, sticks,
         * triggers). Ignoring release (value == 0) keeps quick taps visible
         * on screen instead of being overwritten by the release next frame. */
        /* Only real interactions hold the UI at full frame rate. Discrete
         * buttons and D-pad always do. Analog sticks are handled in the EV_ABS
         * branch below after deadzone normalization: the Ally's right stick
         * drifts with a +/-128 oscillation on ABS_RY (~65 events/s at rest),
         * which normalizes to 0 and must not pin the shell at 60 fps; a
         * genuinely deflected stick does hold full rate so scrolling stays
         * smooth while it is being pushed. */
        if (ev.type == EV_KEY ||
            (ev.type == EV_ABS &&
             (ev.code == ABS_HAT0X || ev.code == ABS_HAT0Y))) {
            s->last_input_activity = s->elapsed_time;
        }

        if (ev.type != EV_SYN && ev.value != 0) {
            s->raw_evdev_type = ev.type;
            s->raw_evdev_code = ev.code;
            s->raw_evdev_value = ev.value;
            if (name && name[0]) {
                snprintf(s->raw_evdev_dev, sizeof(s->raw_evdev_dev), "%s",
                         name);
            } else {
                s->raw_evdev_dev[0] = '\0';
            }
            s->raw_evdev_valid = true;
        }

        /* Drain every queued event, not just the first kernel frame. The
         * controller reports analog axes faster than the 60 FPS render loop,
         * so limiting the drain to one EV_SYN batch left newer stick/trigger
         * values sitting in the kernel buffer until the next frame — that
         * coalescing backlog is what made the Live Input Test feel laggy. */
        shell_input_process_event(s, &ev, face_swap,
                                  name && strcmp(name, "gamepad") == 0);
    }

    /* S97/P1-S2: s2idle resets the internal USB controller and udev recreates
     * the evdev node. The old fd stays readable-empty and reports ENODEV (it
     * is shown as "(deleted)" in /proc/self/fd); the caller closes it and the
     * per-device retry path reopens it. */
    return (rn < 0 && (errno == ENODEV || errno == EBADF || errno == EIO))
               ? 1 : 0;
}

/* A full /dev/input/event* scan (opendir + open + two ioctls per node) is far
 * too expensive to run every frame. Missing devices are retried at most once
 * per SHELL_INPUT_RESCAN_INTERVAL_SECONDS instead of on every poll, so a
 * permanently-absent node (for example no BTN_MODE-only home node on this
 * hardware) does not throttle the shell. */
#define SHELL_INPUT_RESCAN_INTERVAL_SECONDS 2.0

/* P1-S2: re-open a reserved node whose fd died (ENODEV after s2idle udev
 * churn) by its stored device path, at the same 2 s cadence as gamepad
 * rediscovery. A missing path just retries next cadence. */
static void shell_input_retry_reserved(struct playos_shell *s, double now)
{
    bool dead = false;

    for (int i = 0; i < s->reserved_fd_count; i++) {
        if (s->reserved_fds[i].fd < 0) {
            dead = true;
            break;
        }
    }
    if (!dead || now < s->input_reserved_retry_at)
        return;
    s->input_reserved_retry_at = now + SHELL_INPUT_RESCAN_INTERVAL_SECONDS;

    for (int i = 0; i < s->reserved_fd_count; i++) {
        struct shell_fd_entry *e = &s->reserved_fds[i];
        char name[128] = {0};
        int fd, asus, home, vendor, power;

        if (e->fd >= 0 || !e->path[0])
            continue;
        fd = open(e->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (is_gamepad_device(fd)) {
            close(fd);
            continue;
        }
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        asus = strstr(name, "Asus") || strstr(name, "asus") ||
               strstr(name, "ASUS");
        home = is_reserved_home_device(fd);
        vendor = is_reserved_vendor_device(fd);
        power = is_reserved_power_device(fd);
        if (!(home || asus || vendor || power)) {
            close(fd);
            continue;
        }
        e->fd = fd;
        PLAYOS_LOG_I("input", "reopened reserved %s node %s fd=%d",
                     e->name, e->path, fd);
    }
}

/* P1-S2: re-open the touchscreen wake fd after udev recreates the node; uses
 * the stored path first and falls back to rediscovery if it was renumbered. */
static void shell_input_touch_retry(struct playos_shell *s, double now)
{
    int fd;

    if (s->touch_fd >= 0 || !s->touch_path[0])
        return;
    if (now < s->input_touch_retry_at)
        return;
    s->input_touch_retry_at = now + SHELL_INPUT_RESCAN_INTERVAL_SECONDS;

    fd = open(s->touch_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0 && is_touchscreen_device(fd)) {
        s->touch_fd = fd;
        PLAYOS_LOG_I("input", "reopened touch node %s fd=%d",
                     s->touch_path, fd);
        return;
    }
    if (fd >= 0)
        close(fd);
    fd = find_touch_device(s->touch_path, sizeof(s->touch_path));
    if (fd >= 0) {
        s->touch_fd = fd;
        PLAYOS_LOG_I("input", "touch node rediscovered (%s) fd=%d",
                     s->touch_path, fd);
    }
}

void shell_input_poll(struct playos_shell *s)
{
    /* Save previous state for edge detection */
    s->controller_prev = s->controller;
    s->buttons_pressed = 0;
    s->rear_macro_pressed = false;

    double now = s->elapsed_time;

    if (s->touch_fd >= 0) {
        struct input_event ev[32];
        ssize_t n;

        while ((n = read(s->touch_fd, ev, sizeof(ev))) > 0)
            s->touch_event = true;
        if (n < 0 && (errno == ENODEV || errno == EBADF || errno == EIO)) {
            PLAYOS_LOG_W("input", "touch device disappeared; reopening");
            close(s->touch_fd);
            s->touch_fd = -1;
        }
    }
    shell_input_touch_retry(s, now);

    /* Hotplug: if /dev/input changed and we still have no gamepad, retry
     * discovery immediately instead of waiting out the 2s throttle. */
    if (s->input_inotify_fd >= 0) {
        char inotify_buf[4096];
        ssize_t n = read(s->input_inotify_fd, inotify_buf, sizeof(inotify_buf));
        if (n > 0 && s->evdev_fd < 0) {
            s->evdev_fd = find_gamepad_device();
            if (s->evdev_fd >= 0) {
                PLAYOS_LOG_I("input", "gamepad appeared (inotify) fd=%d",
                             s->evdev_fd);
                shell_input_detect_face_swap(s);
                shell_input_read_trigger_calibration(s);
                shell_input_read_stick_calibration(s);
            }
        }
    }

    /* Auto-retry device discovery if fd is not open.
     * The controller device may appear later (driver load, hotplug). */
    if (s->evdev_fd < 0) {
        static double next_retry = 0.0;
        static int retry_count = 0;

        if (now >= next_retry) {
            s->evdev_fd = find_gamepad_device();
            next_retry = now + SHELL_INPUT_RESCAN_INTERVAL_SECONDS;

            if (s->evdev_fd >= 0) {
                PLAYOS_LOG_I("input", "gamepad appeared after retry (fd=%d)",
                             s->evdev_fd);
                shell_input_detect_face_swap(s);
                shell_input_read_trigger_calibration(s);
                shell_input_read_stick_calibration(s);
            } else {
                retry_count++;
                /* First failure and every 15th (~30s) are worth logging. */
                if (retry_count == 1 || retry_count % 15 == 0) {
                    PLAYOS_LOG_W("input", "still no gamepad after %d retries",
                                 retry_count);
                }
            }
        }
    }

    /* Reserved-button nodes are discovered once in shell_input_init(). We
     * deliberately do NOT re-scan them here. A full /dev/input/event* scan
     * (opendir + open + two ioctls per node) costs ~0.5s on this hardware,
     * and repeating it every SHELL_INPUT_RESCAN_INTERVAL_SECONDS because a
     * BTN_MODE-only home node does not exist caused the visible input
     * hiccups. Hotplug of these reserved nodes is not expected during a
     * session; if it ever becomes a requirement, switch to inotify-based
     * discovery instead of polling. */

    if (s->evdev_fd < 0 && s->reserved_fd_count == 0 && s->touch_fd < 0 &&
        !s->touch_path[0] && !s->input_script.loaded)
        return;

    if (s->evdev_fd >= 0 &&
        shell_input_drain_fd(s, s->evdev_fd, "gamepad")) {
        PLAYOS_LOG_W("input", "gamepad device disappeared; reopening");
        close(s->evdev_fd);
        s->evdev_fd = -1;
    }
    for (int i = 0; i < s->reserved_fd_count; i++) {
        if (s->reserved_fds[i].fd >= 0 &&
            shell_input_drain_fd(s, s->reserved_fds[i].fd,
                                 s->reserved_fds[i].name)) {
            PLAYOS_LOG_W("input", "reserved %s device disappeared; reopening",
                         s->reserved_fds[i].name);
            close(s->reserved_fds[i].fd);
            s->reserved_fds[i].fd = -1;
        }
    }
    shell_input_retry_reserved(s, now);

    /* P4-S4: dev-only scripted button events (headless sessions have no
     * gamepad, so this runs even when all device fds are absent). */
    if (s->input_script.loaded) {
        struct shell_input_script_event evs[16];
        int64_t now_ms = (int64_t)(s->elapsed_time * 1000.0);
        int n = shell_input_script_due(&s->input_script, now_ms, evs,
                                       (int)(sizeof(evs) / sizeof(evs[0])));

        for (int i = 0; i < n; i++) {
            input_apply_button(s, evs[i].button, evs[i].press ? 1 : 0);
            PLAYOS_LOG_I("input", "script %s %s",
                         evs[i].press ? "press" : "release", evs[i].name);
        }
        if (n > 0)
            s->last_input_activity = s->elapsed_time;
    }
}

int shell_input_button_pressed(const struct playos_shell *s,
                               playos_button_mask_t button)
{
    int pressed = ((s->controller_prev.buttons & button) == 0) &&
                  ((s->controller.buttons & button) != 0);

    /* Also honor event-level edges: a press+release within one poll
     * (fast tap) never survives as a net state diff, so catch it here. */
    if (!pressed && (s->buttons_pressed & button))
        pressed = 1;

    /* Log button presses at most once per second to confirm input decoding.
     * This lets us trace whether the shell is reading the controller
     * correctly, independently of whether the screen logic reacts. */
    if (pressed) {
        static double last_log = 0.0;
        if (s->elapsed_time - last_log >= 1.0) {
            PLAYOS_LOG_D("input", "button 0x%08x pressed (buttons=0x%08x)",
                         button, s->controller.buttons);
            last_log = s->elapsed_time;
        }
    }

    return pressed;
}

int shell_input_button_released(const struct playos_shell *s,
                                playos_button_mask_t button)
{
    return ((s->controller_prev.buttons & button) != 0) &&
           ((s->controller.buttons & button) == 0);
}

/* Held query ("IsBeingPressed"): the button bit is currently set. This is the
 * level state — a fast tap that fully resolves within one poll still lights
 * the bit for that frame, but callers that need to catch short pulses should
 * use shell_input_button_pressed() for the edge. */
int shell_input_button_held(const struct playos_shell *s,
                            playos_button_mask_t button)
{
    return (s->controller.buttons & button) != 0;
}

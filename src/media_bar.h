/**
 * media_bar.h — PlayOS Media Bar state and entry points (Sprint 28)
 *
 * The rail/column model is presentation only: the shell's screen enum and
 * trusted launch path are unchanged. State lives in struct playos_shell.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_MEDIA_BAR_H
#define PLAYOS_MEDIA_BAR_H

#include <stdbool.h>

struct playos_shell;

enum media_bar_category {
    MEDIA_BAR_GAMES = 0,
    MEDIA_BAR_SETTINGS,
    MEDIA_BAR_NETWORK,
    MEDIA_BAR_SYSTEM,   /* updates, install, screenshot, about, time */
    MEDIA_BAR_POWER,    /* sleep, restart, power off (Sprint 47 split) */
    MEDIA_BAR_CATEGORY_COUNT
};

struct media_bar_state {
    int    category;          /* enum media_bar_category */
    int    item;              /* index into the active column */
    float  category_offset;   /* eased horizontal offset, pixels */
    float  item_offset;       /* eased vertical offset, pixels */
    double anim_until;        /* full-rate deadline for transitions */
    double repeat_next;       /* next held-input repeat */
    int    repeat_dir;        /* -1 left/up, +1 right/down, 0 idle */
    int    stick_x;           /* analog-stick edge tracking */
    int    stick_y;
    bool   touch_down;        /* previous touch state */
    float  touch_last_x;      /* last horizontal drag position (S60) */
    float  touch_last_y;      /* last drag position */
    double touch_debounce;    /* ignore duplicate taps */
    bool   initialized;
};

/* category < 0 keeps the current category (used when re-entering HOME). */
void media_bar_enter(struct playos_shell *s, int category);
void media_bar_update(struct playos_shell *s);
void media_bar_draw(struct playos_shell *s);
bool media_bar_busy(const struct playos_shell *s);

const char *media_bar_category_label(int category);
int media_bar_category_count(void);

/* Defined in media_bar_background.c. */
void media_bar_background_draw(struct playos_shell *s);
/* Static gradient only (no waves/glows) for the no-GL Recovery/Installer path. */
void shell_background_static_draw(struct playos_shell *s);

#endif /* PLAYOS_MEDIA_BAR_H */

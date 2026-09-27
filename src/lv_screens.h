/*
 * playos-shell/src/lv_screens.h — Sprint 18: converted LVGL screen builders.
 *
 * Each converted screen is a small module that constructs the screen's widget
 * tree on the active LVGL screen, adds its focusable objects to the shell's
 * group, and focuses the first item. The shell_lvgl core dispatches to these
 * builders instead of the placeholder. Logic (the state machine, trusted IPC,
 * launch flows) stays in main.c / the screen_*_enter handlers — these modules
 * are presentation only.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PLAYOS_LV_SCREENS_H
#define PLAYOS_LV_SCREENS_H

#include <lvgl.h>

struct playos_shell;

/* Sprint 18 T4: Home — wordmark, subtitle, Library/Settings menu, footer. */
void lv_screen_home_create(struct playos_shell *s, lv_group_t *group);

/* Sprint 18 T5: Settings — themed tabview + the Appearance tab. */
void lv_screen_settings_create(struct playos_shell *s, lv_group_t *group);

/* Shoulder-button tab switching: dir is -1 (L1) or +1 (R1), wraps. */
void lv_screen_settings_shoulder(int dir);

/* Sprint 18 T6: Library — scrolling game list with PNG icons. */
void lv_screen_library_create(struct playos_shell *s, lv_group_t *group);

/* Sprint 18 T7: Game Detail — info rows + Launch CTA. */
void lv_screen_game_detail_create(struct playos_shell *s, lv_group_t *group);

/* Sprint 18 T9: Recovery — menu, factory-reset confirm, log list + tail. */
void lv_screen_recovery_create(struct playos_shell *s, lv_group_t *group);

/* Sprint 18 T10: Installer — disk picker, hold-to-confirm, progress/errors. */
void lv_screen_installer_create(struct playos_shell *s, lv_group_t *group);

#endif /* PLAYOS_LV_SCREENS_H */

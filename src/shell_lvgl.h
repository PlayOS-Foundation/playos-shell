/*
 * playos-shell/src/shell_lvgl.h — Sprint 18: the LVGL shell core (Path 1).
 *
 * Promotes the Sprint 22 spike into the real module: raylib keeps ownership of
 * the window, the GL context and vsync (ADR-0006), while LVGL renders the shell
 * UI into a texture and is composited by raylib. Compiled only when
 * PLAYOS_SHELL_EXPERIMENTAL_LVGL is defined, and enabled at runtime by the
 * marker file /data/config/lvgl-shell (a file, not an env var: init spawns the
 * shell, and a file under /data survives reboots).
 */
#ifndef PLAYOS_SHELL_LVGL_H
#define PLAYOS_SHELL_LVGL_H

/* 1 when the module is compiled in *and* the /data/config/lvgl-shell marker is
 * present. The result is cached: the marker is read once at startup. */
int shell_lvgl_enabled(void);

struct playos_shell;

/* Creates the LVGL display at the shell's output size and the first screen.
 * Safe to call when disabled. */
void shell_lvgl_init(struct playos_shell *shell, int width, int height);

/* Pumps LVGL (tick + timers), renders its texture and updates the full-rate
 * hint. Call once per frame while the LVGL shell is active. */
void shell_lvgl_frame(struct playos_shell *shell, float dt_seconds);

/* S14 P4 idle policy: 1 while LVGL has pending work (a flush happened last
 * frame or animations are running), so animated LVGL UI runs at full rate
 * instead of stuttering at the ~8 fps idle pace. */
int shell_lvgl_needs_full_rate(void);

/* Tears the display down. Safe to call when disabled. */
void shell_lvgl_shutdown(void);

#endif /* PLAYOS_SHELL_LVGL_H */

# AGENTS.md — playos-shell

> **Implementation status:** 🟢 Media Bar complete (Sprints 28–29). Raylib 6.0 shell renders and navigates with frame-callback vsync via the custom `rcore_playos.c` backend (Sprint 5.5). `screen_home.c` owns the OpenXMB Home (PS5) game carousel/hero/quick-card scene and keeps the classic Media Bar reachable as a legacy Network view; `media_bar.*` provides the model, focus, geometry and item actions; `media_bar_theme.c/.h` owns the blue/dark palettes with `/data/config/theme` persistence. `SCREEN_SETTINGS` is the five-tab panel (Display, Audio, Power, Input, Appearance); `screen_system.c` owns update/install/screenshot/about/time actions and `screen_power_activate()` owns sleep/restart/power-off; the internet update flow (check → download → stage → apply) is a pure reducer in `update_flow.c` with host tests (S23.4); `SCREEN_TIME` owns clock status, sync, the display offset and manual time (the system clock itself is init's, see ADR-0017); Recovery and Installer are restyled rail-less scenes. Direct evdev input for all controller buttons including reserved SYSTEM/QUICK_MENU (auto-retry on device discovery failure), plus touch on the Media Bar. Manifest JSON parsing provides names/versions/descriptions; `screen_library.c` is the loader and icon accessor only.

This repository implements the **PlayOS shell** — a controller-first, fullscreen Raylib 6.0 application that runs permanently as a Wayland client (EGL/GLES2 driven by the vendored Raylib PlayOS backend). It is the UI the user sees at boot and between games: the home screen, game library, settings, and system overlay trigger.

## Specification Reference

Before touching any file here, read:
- [`playos-spec/src/playos-shell-spec.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/playos-shell-spec.md) — all screens, navigation rules, launch flow, input handling
- [`playos-spec/src/playos-overlay-spec.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/playos-overlay-spec.md) — how the overlay interacts with the shell
- [`playos-spec/src/architecture.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/architecture.md) — shell's place in the system

## Shell Screen Map

```
HOME (Media Bar root — five native category columns)
  ├── Games    ── GAME_DETAIL (detail panel)
  ├── Settings ── SETTINGS (five-tab panel, no tab strip)
  ├── Network  ── link state, AP list, Rescan, Disconnect (live column)
  ├── System   ── update, install, screenshot, about, screenshots,
  │               Date & Time (live column)
  └── Power    ── sleep, restart, power off (live column)

RECOVERY   ── boot mode (`PLAYOS_RECOVERY=1`), rail-less scene
INSTALLER  ── launched from System, rail-less flow
```

Navigation is **always controller-only** — no mouse, no keyboard (keyboard may be used in dev mode only).  
The `B` button always means "back". The `A` button means "select/confirm".

## Repository Layout

```
src/
├── main.c              ← Entry point: shell state, evdev input, lifecycle poll, screen update/draw loop
├── input.c             ← Direct evdev input: all standard buttons/axes + reserved SYSTEM/QUICK_MENU
├── media_bar.c/.h          ← Media Bar state, focus, repeat, easing, columns, item actions
├── media_bar_background.c  ← layered wave background
├── media_bar_theme.c/.h    ← blue/dark palettes, load/save, category icons
├── screen_home.c       ← Media Bar root scene (SCREEN_HOME)
├── screen_library.c    ← manifest/icon loader + Games column data
├── screen_game_detail.c← Media Bar detail panel + launch confirm
├── screen_settings.c   ← five-tab Settings panel (no tab strip)
├── screen_system.c     ← System column actions: update, install, screenshot, restart, power
├── screen_time.c       ← Date & Time scene (S47): clock status, sync, offset, manual set
├── screen_network.c    ← net_* view API used by the Network column and OSK flow
├── screen_recovery.c   ← rail-less recovery scene
├── screen_installer.c  ← rail-less install flow
└── render_util.c       ← Thin Raylib wrappers (BeginDrawing/EndDrawing, DrawRectangleRec, DrawTextEx)

external/raylib/
└── src/platforms/rcore_playos.c  ← Raylib 6.0 PlayOS backend (Wayland/EGL/GLES2, frame pacing)

include/
└── shell.h             ← Screen enum, navigation stack, global state struct

CMakeLists.txt
```

## Key Invariants — Do Not Break

- **The shell must always be running** — it is supervised by `playos-init`. Do not call `exit()` except on unrecoverable init failure.
- **Navigation stack discipline**: every screen push must have a corresponding pop path. There must always be a way back to HOME.
- **Controller input only** for navigation. Do not read keyboard keycodes for navigation logic (allowed only in dev text-entry fields).
- **No direct IPC socket access** — use `libplayos` (from `playos-platform-api`) for system, storage, lifecycle, and logging. **Exception for input:** the shell is trusted and needs SYSTEM/QUICK_MENU buttons that `libplayos` input API strips. The shell reads controller input directly through the evdev backend (see Sprint 5 review decision). Long term, this will move to a privileged compositor protocol.
- **Launch flow**: shell sends `playos_session_manager.launch_game` → compositor handles the rest → shell receives a lifecycle event when game exits. The shell must not assume the game has started until the compositor confirms.
- **60 fps target**: all screen renders must complete within 16ms. No blocking I/O on the render thread.
- **Media Bar routing**: `SCREEN_HOME` owns the rail and all five category columns. Settings is the only category that opens a screen (`SCREEN_SETTINGS`, five tabs); Network and System act in place. Recovery is a boot mode (`PLAYOS_RECOVERY=1`) and Installer is launched from System — both are rail-less. B returns to HOME with the category preserved. Do not add screen states for categories.

## Visual system (Sprint 60)

- The UI font is **Inter Regular/SemiBold** for classic screens; the OpenXMB Login/Home
  screens also load **Space Grotesk / Ubuntu / Space Mono** (OFL/UFL, committed under
  `assets/fonts/` with their licence files) through `render_draw_text_face()`.
  `render_font_init()` falls back to Silkscreen then raylib default.
- OpenXMB screens use the fixed HTML palette/design tokens in `src/login_design.h`; the
  home screen suppresses the global top HUD while its own top bar is active and delegates
  to the classic Media Bar only in legacy Network mode.
  `ui_metrics.c` quantizes to `{16,20,24,28,32,40,48,64,96}` with spacing
  `max(0.5, size*0.03)` (S60).
- Layout/typography tokens live in `src/ui_tokens.h`; pure helpers in `src/layout_math.c`
  (vertical rail at 4–23% W, horizontal content focus at 60% W/50% H, top HUD 6% H, bottom
  hint bar 6.5% H). `ui_chrome.c` owns glass panels/focus halos/chips/headers and the shared
  `ui_hint_bar_draw`/`ui_hint_row_draw` coloured-badge bars.
- `media_bar_background.c` draws the themed gradient + flowing ribbons + soft glows; the
  phase (`s->bg_anim_time`) advances only while the shell is busy and freezes at idle and
  under `reduce_motion`. High-contrast/OLED render the gradient only;
  `shell_background_static_draw()` is the no-waves path for Recovery/Installer.
- `hud_model.c` is the pure top-HUD model (Off/Compact/Full, real fields only, drop order,
  cached `playos_display_get_info()` refresh, thermal chip only when elevated, no wattage);
  `shell_hud.c` renders it. The top strip is drawn by main on every shell screen.
- Icons: `assets/xmb/icons/` holds 16 original white-alpha SVGs + 256px PNGs + LICENSE/README;
  `icon_registry.c` is the pure registry, `shell_icons.c` loads installed then repo path and
  falls back to procedural glyphs (never blank). `media_bar_category_icon()` resolves through
  this registry. `CMakeLists.txt` installs `*.svg`, `LICENSE*`, `README`.
- Media Bar input: D-pad/stick Up/Down = category, Left/Right = item (L1/R1 category, SELECT
  search, A activate, B back). Games rows are flattened horizontally with non-selectable
  group headers. Login picker card order is Create New User → existing users → Guest, with
  real fields only (no auto-login/last-active/linked data).
- Host tests (10 suites with `-DBUILD_TESTS=ON`): `library_view theme timezone settings
  gallery update_flow shader_compat layout_math hud_model icons`.
- Screenshot albums (S61): album directories under the active profile's `screenshots/`
  folder; `gallery_scan.c` scans All (recursive) or one album and validates names;
  `screen_gallery.c` uses X for the Albums menu (A select, Y rename OSK, START delete album),
  START for Move to Album (including New Album via OSK), Y delete screenshot, B back.

## Rendering (Sprint 5.5 — Raylib 6.0)

Rendering is done by **vendored Raylib 6.0** through a custom PlayOS platform backend, `external/raylib/src/platforms/rcore_playos.c` (registered as `PLATFORM_PLAYOS`). The shell no longer manages EGL surfaces/contexts directly.

The backend owns:
- Wayland connection + `wl_compositor`/`xdg_wm_base`/`playos_manager_v1` globals
- A fullscreen `xdg_toplevel` surface (no decorations, no resize)
- `wl_egl_window` + EGL/GLES2 context (made current before raylib's `rlgl` init)
- Frame pacing and buffer swap

`render_util.c` is a thin wrapper over raylib draw calls (`BeginDrawing`/`ClearBackground`, `DrawRectangleRec`, `DrawTextEx`/`MeasureTextEx` with `GetFontDefault()`). The retired 5×7 bitmap font and raw GLSL shaders are gone.

The Media Bar (`media_bar.c`) draws the category rail and Games column over `media_bar_background.c`; all dimensions are fractions of the output. Game icons come from `screen_library.c`; category icons are Lucide (ISC) PNGs under `assets/media_bar/icons/` with their license, and the procedural glyphs are only a fallback.
Rail focus is size/alpha only: do not draw a square plate or box behind the active category icon. Row highlights keep the two-layer glow; the rail icon does not.

## Settings and UI Feedback (Sprint 32)

- Persisted options live in the versioned `/data/config/settings.json` store (S37); the legacy `theme`, `status-bar`, `reduce-motion` and `ui-sounds` files are migrated on first load.
- **Power → Performance** is adjustable with D-pad Left/Right or A (Balanced → Performance → Power Save). It calls `playos_power_request_profile()`; the shell applies the `PerfProfileChanged` event immediately and shows the active profile in the status bar. Battery and temperatures stay read-only.
- Appearance (Settings tab) edits them with the controller: Up/Down selects a row, Left/Right or A changes it.
- UI sounds synthesise four tones at runtime (`shell_make_tone`): move 880 Hz, confirm 1320 Hz, back 660 Hz, error 220 Hz, each with a 2 ms attack/release and a −16..−20 dBFS peak. They play through Raylib's audio device, which is **closed before a game starts** and re-acquired afterwards (ADR-0007). Do not add a second playback path.
- Reduce motion disables easing and the focus scale while keeping focus alpha and glow.
- Screenshots show a bottom-right thumbnail for ~3 s; the toast sits top-centre so it clears screen headings.

## Frame Callback Vsync

Frame pacing uses the standard Wayland vsync pattern inside `rcore_playos.c`'s `SwapScreenBuffer()` (called by raylib's `EndDrawing()`):
1. Request a frame callback via `wl_surface_frame(surface)`.
2. Commit the surface to trigger callback delivery.
3. Block in `wl_display_dispatch()` until the compositor signals readiness (callback fires, sets `frame_pending = false`).
4. `eglSwapBuffers()` on the Wayland EGL surface.

No busy-waiting, no `usleep` heuristics.

## Input (Sprint 5 — Direct Evdev)

All controller input is read **directly from evdev** (`/dev/input/event*`) by `shell_input_poll()` in `src/input.c`. This is the Sprint 5 pragmatic approach (S5-T5 option 1): the shell opens its own fd, decodes all standard buttons (face buttons, d-pad via both ABS_HAT and BTN_DPAD_* forms, shoulders, stick clicks) and reserved buttons (SYSTEM/QUICK_MENU), and does not depend on the Platform API input path (which strips reserved buttons and uses a separate fd with different detection criteria).

**Device detection:** `is_gamepad_device()` requires all 4 stick axes (`ABS_X`, `ABS_Y`, `ABS_RX`, `ABS_RY`) and `BTN_SOUTH` face button — matches the Platform API detection criteria in `backend_evdev.c`. No d-pad capability bits required (hid-asus on ROG Ally may not advertise them). **Device discovery:** `find_gamepad_device()` scans `/dev/input/event*`, prefers Xbox/ASUS/ROG Ally named devices, falls back to first viable gamepad. Auto-retries on each frame if the initial discovery failed (driver not yet loaded at startup).

Button mappings:
- `BTN_SOUTH`/`BTN_EAST`/`BTN_WEST`/`BTN_NORTH` → face buttons (A/B/X/Y)
- `BTN_DPAD_*` or `ABS_HAT0X/Y` → d-pad (both forms handled, mutually exclusive)
- `BTN_TL`/`BTN_TR` → L1/R1, `BTN_THUMBL`/`BTN_THUMBR` → L3/R3
- `BTN_START`/`BTN_SELECT` → start/select
- `BTN_MODE`/`KEY_PROG1`/`BTN_TRIGGER_HAPPY1` → `PLAYOS_BUTTON_SYSTEM` (reserved)
- `KEY_PROG2`/`BTN_TRIGGER_HAPPY2`/`KEY_LEFTMETA`/`KEY_RIGHTMETA` → `PLAYOS_BUTTON_QUICK_MENU` (reserved)

## Code Conventions

- C99. Link against libplayos and the vendored Raylib 6.0 static library (which itself links libwayland-client, libwayland-egl, libEGL, libGLESv2).
- All screen modules expose exactly three functions: `screen_NAME_enter()`, `screen_NAME_update()`, `screen_NAME_draw()`.
- Global shell state is in a single `struct playos_shell` — no global mutable variables outside it.
- Asset loading happens at startup (`screen_NAME_enter`), not per-frame.
- UI dimensions are specified as fractions of `GetScreenWidth()`/`GetScreenHeight()` — never hardcoded pixel values.

## Build Commands

```sh
cmake -B build
cmake --build build
# Dev: run inside a nested Wayland session (see playos-spec/src/dev-environment.md)
WAYLAND_DISPLAY=wayland-1 ./build/playos-shell
# Dev: start on a named screen for screenshots (no controller input needed)
PLAYOS_DEBUG_SCREEN=system ./build/playos-shell
# Debug screen names: home, settings, display, audio, power, input, appearance,
# network, system, recovery, installer. On a dev unit the same names can be
# written to /data/config/shell-debug-screen; the file is absent in production.
```

## What NOT to Do

- Do not read from the filesystem for game metadata at runtime — metadata is cached by `playos-init` at boot and served via IPC.
- Do not launch games by exec()-ing directly — always go through `launcher.c` which uses the Wayland protocol.
- Do not draw the overlay UI here — that is `playos-overlay`'s job.
- Do not reintroduce LVGL into the shell. The LVGL shell path was retired in Sprint 28;
  `playos-lvgl` is only for the overlay OSK (ADR-0014).
- Do not add a web browser, terminal emulator, or any non-gaming UI surface.
- Do not add mouse/touchscreen handling for production — controller only.

## Trusted IPC (Sprint 5, extended S23.4)

The shell links against `playos-runtime`'s `trusted_control.h` (guarded by `PLAYOS_TRUSTED_IPC` preprocessor define). This provides:
- `playos_trusted_connect()` / `playos_trusted_disconnect()` — connection lifecycle
- `playos_trusted_register_shell()` — opens the persistent listener; init streams async
  `Game*`, `Install*` and `Update*` events to it. Poll with
  `playos_trusted_shell_poll_json()`, which returns the event type and its JSON body.
- `playos_trusted_launch_game()`, `playos_trusted_terminate_game()`, `playos_trusted_shutdown()`, `playos_trusted_reboot()`, `playos_trusted_start_installer()` — trusted operations (S13.7 adds the runtime installer handoff)
- `playos_trusted_check_update(-1, NULL)`, `playos_trusted_start_download(-1, version)`, `playos_trusted_apply_update_ex(path, reason, len)` — internet updates (S23.3/23.4). Check takes no URL: init resolves `/data/config/update-url` or the channel default.

## System Update Flow (S23.4)

- `src/update_flow.c` is a pure reducer (no raylib/IPC): idle → checking → available →
  downloading → staged → applying → applied, plus error. It owns stale-offer clearing, Retry
  (`last_action`) and the reason-to-sentence table. Keep UI logic out of it; extend the reducer
  and `tests/test_update_flow.c` together.
- `src/screen_system.c` sends the IPC calls and owns the modal (A/B per phase);
  `src/media_bar.c` renders the three row values from the flow; `src/main.c` parses
  `UpdateCheckResult`, `UpdateProgress`, `DownloadComplete`, `UpdateComplete`, `UpdateError`.
- A local `/data/updates` bundle is always scanned first, so the offline/USB path survives a
  failed or absent network. A successful online `update_available` clears the old local offer;
  a `staged` result rescans.
- Apply while a game runs is refused by init; `_ex()` surfaces `game_running` as a sentence.
  Do not add a second apply path.

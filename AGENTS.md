> **License:** see [`README.md`](README.md) `## License`, `LICENSE` and `NOTICE`/`THIRD_PARTY_NOTICES.md`.

# AGENTS.md — playos-shell

> **Implementation status:** Raylib 6.0 shell renders and navigates with frame-callback vsync via the custom `rcore_playos.c` backend (Sprint 5.5). The OpenXMB UI family is live: `screen_home.c` owns Home (PS5 carousel/hero/quick cards), `SCREEN_LIBRARY` (`screen_library_view.c`) owns the Game Library using `library_model.c`, the real `library_live.c` provider over the `/data/games` scan and `cover_registry.c`, `SCREEN_NETWORK` (`screen_network_view.c`) owns Wi-Fi over the `screen_network.c` model, and `SCREEN_SYSTEM` (`screen_system_view.c`) owns the System (11, plus Developer on dev images) + Power (3) grid over `screen_system.c`, `SCREEN_STORE` (`screen_store.c`, S119) is the OpenXMB Store catalog opened from Home over the S24 `playos_store_*` API (S121 catalog icons), with `SCREEN_STORE_DETAIL` (`screen_store_detail.c`) and real worker-cached catalog icons with cached
Library/Lucide fallback (S121), `SCREEN_STORE_SOURCES` (`screen_store_sources.c`) and `SCREEN_STORE_DOWNLOADS` (`screen_store_downloads.c`) sharing one queue/runtime (`store_model`, `store_backend`, `store_runtime`, `store_ui`), and the shared Downloads queue (`downloads.c`, `downloads_ui.c`) persisting `/data/config/downloads.json`, and `SCREEN_PROFILE` (`screen_profile.c`) is the OpenXMB User Profile screen opened by selecting/tapping the top-right user pill in the XMB top bar, and `SCREEN_ACCOUNT` (`screen_account.c`) is the Sprint 25 PlayOSUniverse account panel (System → Account), with the device-code link state showing a scannable QR for the activation URL + user code (`account_qr.c` / vendored Nayuki MIT `qr_codegen.c`) alongside the code fallback, `SCREEN_TROPHIES` (`screen_trophies.c`) is the S113 OpenXMB Trophies screen (System → Trophies, Game Detail → Trophies; per-game definitions, hidden/locked masking, progress/points, offline/unlinked states and link CTA to Account), `SCREEN_LEADERBOARD` (`screen_leaderboard.c`) is the S113 per-game Leaderboards screen (Game Detail → Leaderboards; manifest board selector, top-N/personal rank, local best, refresh), and `SCREEN_MEDIA` (`screen_media.c`) is the OpenXMB Media launcher (Stitch Media: app tile strip, hero, quick subcards; Captures opens `SCREEN_GALLERY`). Sprint 71 retired the classic Media Bar presentation; `shell_theme.c/.h` owns the blue/dark/high-contrast/oled/midnight palettes and accent slots, and `shell_background.c/.h` owns the shared classic backdrop. `SCREEN_SETTINGS` is the Stitch 8-card Settings hub opening five detail areas (Display, Appearance, Audio, Input, Power), rendered in the OpenXMB Kit (S78/S79) and including the per-user Text size row; `screen_system.c` owns update/install/screenshot/about/time actions, row labels/values and `screen_power_activate()`; the internet update flow (check → download → stage → apply) is a pure reducer in `update_flow.c` with host tests (S23.4); `SCREEN_TIME` owns clock status, sync, the display offset and manual time (the system clock itself is init's, see ADR-0017); Recovery and Installer are restyled rail-less scenes. Direct evdev input covers all controller buttons including reserved SYSTEM/QUICK_MENU (auto-retry on device discovery failure). Manifest JSON parsing provides names/versions/descriptions; `screen_library.c` is the loader and icon accessor only.

**Sprint 135 (desktop-hosted session):** `src/shell_paths.h` overrides the device roots (`PLAYOS_DATA_DIR` default `/data`, `PLAYOS_RUNTIME_DIR` default `/run/playos`; `shell_profile_subdir` honours `PLAYOS_DATA_DIR`) and the shell enters session mode from `StatusReport` `"session": true` or `PLAYOS_SESSION=1` — About shows `PlayOS Session` / `desktop session (no sandbox)`, hardware capability rows are zeroed, System update/install rows show `unavailable`, Store/Network/Account render honest offline states. Host test `test_shell_paths` (ctest 40/40).

This repository implements the **PlayOS shell** — a controller-first, fullscreen Raylib 6.0 application that runs permanently as a Wayland client (EGL/GLES2 driven by the vendored Raylib PlayOS backend). It is the UI the user sees at boot and between games: the home screen, game library, settings, and system overlay trigger.

## Specification Reference

Before touching any file here, read:
- [`playos-spec/src/playos-shell-spec.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/playos-shell-spec.md) — all screens, navigation rules, launch flow, input handling
- [`playos-spec/src/playos-overlay-spec.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/playos-overlay-spec.md) — how the overlay interacts with the shell
- [`playos-spec/src/architecture.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/architecture.md) — shell's place in the system
- [`docs/stitch-screen-contract.md`](docs/stitch-screen-contract.md) — Stitch → shell screen/token mapping, skeleton, checklist and gap register (S78)

## Shell Screen Map

```
HOME (OpenXMB top-nav: Games / Media / Network / User / Settings)
  ├── Store tile ──────────────── STORE (catalog; A detail, X downloads, Y sources, B Home)
  │     ├── A on item ──────────── STORE_DETAIL (install/update/play/uninstall)
  │     ├── X ──────────────────── STORE_DOWNLOADS (shared queue; actions, clear completed)
  │     └── Y ──────────────────── STORE_SOURCES (select/add/remove stores; OSK)
  ├── Games tile / recent game ── GAME_DETAIL (launch + Trophies/Leaderboards rows when defined)
  │     ├── Trophies row ───────── TROPHIES (game preselected; B back to Game Detail)
  │     └── Leaderboards row ───── LEADERBOARD (game preselected; B back to Game Detail)
  ├── Library tile ────────────── LIBRARY (OpenXMB Game Library: All/Installed/Demos)
  ├── Media pill ──────────────── MEDIA (OpenXMB launcher; Captures opens GALLERY screenshots & albums)
  ├── Network pill ────────────── NETWORK (OpenXMB: connection card, AP/action list, OSK)
  ├── Settings pill ───────────── SETTINGS (8-card Stitch hub → 5 detail areas)
  └── Settings → System & Updates ─ SYSTEM (OpenXMB: 11 System + 3 Power capsules, modals;
        │      Y no longer opens System — the Home Y shortcut was removed)
        ├── About / Date & Time / Trophies / Account / Switch User / Log Out
        └── Power: Sleep / Restart / Power Off (confirms; destructive actions human-only)
SPLASH     ── boot overlay before the picker (1.8 s hold + 0.55 s cross-fade; A skips;
              debug-screen/recovery runs bypass it)
USERS      ── local user picker ("Who's using this console?")
RECOVERY   ── boot mode (`PLAYOS_RECOVERY=1`), rail-less scene
INSTALLER  ── launched from System, rail-less flow
```

Navigation is **always controller-only** — no mouse, no keyboard (keyboard may be used in dev mode only).  
The `B` button always means "back". The `A` button means "select/confirm";
destructive/power confirms require holding A (P1-S5).

## Repository Layout

```
src/
├── main.c              ← Entry point: shell state, evdev input, lifecycle poll, screen update/draw loop
├── input.c             ← Direct evdev input: all standard buttons/axes + reserved SYSTEM/QUICK_MENU
├── input_script.c/.h   ← Dev-only scripted input parser/scheduler (P4-S4)
├── shell_paths.h       ← PLAYOS_DATA_DIR/PLAYOS_RUNTIME_DIR helpers (S135)
├── shell_theme.c/.h    ← palette/accent descriptor registry, slots and persistence hooks
├── shell_tokens.h      ← single token header: XMB_* palette/metrics, UI_* fractional roles, semantic colours
├── shell_background.c/.h ← classic gradient/ribbon background + static backdrop
├── xmb_ui.c/.h         ← shared OpenXMB backdrop/waves/glow/topbar kit
├── screen_home.c       ← OpenXMB Home (SCREEN_HOME)
├── screen_library_view.c/.h ← OpenXMB Game Library (SCREEN_LIBRARY)
├── library_model.c/.h  ← pure Game Library filtering/grid model + provider API
├── library_live.c/.h  ← real installed-game Library provider over /data/games (S119)
├── store_model.c/.h   ← pure Store status/action/error/validation model (S119)
├── store_backend.c/.h ← Store API seam: real playos_store_* + dev-only mock (S119)
├── store_runtime.c    ← Store requests, worker events, queue pump, Library refresh (S119)
├── store_ui.c/.h      ← shared Store draw helpers (S119); S121 real catalog icons with Library/Lucide fallback
store_icon_model.c/.h ← pure Store icon key/fallback model (S121)
store_icon_cache.c/.h ← bounded Store icon Texture2D cache via playos_store_icon_path (S121)
├── downloads.c/.h     ← shared persisted downloads queue, QUEUED state + fields (S119)
├── downloads_ui.c/.h  ← shared Downloads action model/apply (S119)
├── cover_registry.c/.h ← Game Library cover texture cache
├── home_model.c/.h     ← pure Home recent-row/tile model
├── screen_library.c    ← installed-game manifest/icon loader
├── screen_game_detail.c← game detail panel + launch confirm
├── screen_settings.c   ← Settings hub (8 cards) + five detail areas
├── screen_system.c     ← System/Power actions, row labels/values and modals (S29/S71)
├── screen_system_view.c/.h ← OpenXMB System & Power screen (SCREEN_SYSTEM)
├── screen_account.c    ← PlayOSUniverse account panel (SCREEN_ACCOUNT, S25; QR device-code view)
├── account_qr.c/.h     ← account-link complete URL + QR encode helpers (host-tested)
├── qr_codegen.c/.h     ← vendored Nayuki QR Code generator (MIT)
├── screen_trophies.c   ← OpenXMB Trophies (SCREEN_TROPHIES, S113)
├── screen_leaderboard.c← per-game Leaderboards (SCREEN_LEADERBOARD, S113)
├── cloud_models.c/.h   ← pure cloud UI models (trophies/leaderboards, S113)
├── cloud_data.c/.h     ← read-only manifest + saves/.playos/cloud loader (S113)
├── cloud_worker.c/.h   ← single background cloud refresh worker + generation guard (S113)
├── cloud_seen.c/.h     ← durable last-seen trophy unlocks (S113)
├── cloud_ui.c          ← shared cloud worker ownership (S113)
├── screen_time.c       ← Date & Time scene (S47): clock status, sync, offset, manual set
├── screen_network.c    ← Wi-Fi model/actions/OSK (s->network; net_* API)
├── screen_network_view.c/.h ← OpenXMB Network screen (SCREEN_NETWORK)
├── shell_screen_state.c/.h ← owned plain-C screen/controller state + reset hooks (S70)
├── hold_confirm.c/.h   ← pure hold-to-confirm timing model (P1-S5)
├── motion.c/.h         ← pure reduce-motion easing helper (P2-S3)
├── shell_screens.c/.h  ← screen descriptor registry/lookup dispatch (P2-S4)
├── shell_screens.def   ← one SHELL_SCREEN row per enum screen + plain debug aliases
├── installer_model.c/.h ← pure installer disk filter/label rules (P3-S1)
├── user_name.c/.h      ← pure profile display-name trim/validation (P3-S1)
├── system_model.c/.h   ← pure System/Power item labels/values (P3-S1)
├── json_util.c/.h      ← shared tolerant JSON field/object/array reader (S70)
├── screen_splash.c     ← PS5-style boot splash overlay (logo SVG + waves + fade)
├── screen_store.c      ← OpenXMB Store catalog (SCREEN_STORE, S119)
├── screen_store_detail.c ← Store item detail/actions (S119)
├── screen_store_sources.c ← Store sources list/add/remove (S119)
├── screen_store_downloads.c ← Store Downloads queue (S119)
├── screen_profile.c    ← OpenXMB User Profile screen (top-bar user pill)
├── screen_media.c      ← OpenXMB Media launcher (Stitch Media; S78 family)
├── screen_recovery.c   ← rail-less recovery scene
├── screen_installer.c  ← rail-less install flow
├── shell_svg.c/.h      ← pure-C SVG→straight-alpha RGBA rasterizer (PlutoVG/PlutoSVG, S76)
├── sdf_math.c/.h       ← pure-C SDF formulas mirroring the render_util SDF shader (S75)
└── render_util.c       ← Raylib wrappers + analytic SDF shader primitives (S75)

external/raylib/
└── src/platforms/rcore_playos.c  ← Raylib 6.0 PlayOS backend (Wayland/EGL/GLES3, frame pacing)
external/plutovg/ + external/plutosvg/
└── vendored MIT C SVG rasterizer sources (flat, pinned in each README.md; S76)

assets/xmb/boot/playos-logo.svg  ← boot splash logo (rasterized via shell_svg; text fallback)

docs/stitch-screen-contract.md   ← Stitch → shell contract/checklist/gap register (S78)
tools/check-screen-wiring.sh     ← screen contract guard (also ctest `screen_wiring`)
tools/check-test-flags.sh        ← asserts every executable host test compiles with -UNDEBUG
tools/session_harness.py         ← shared headless Weston + session lifecycle helpers (P3-S2/P3-S4)
tools/check-strings.sh           ← localization seam coverage guard + allowlist (P3-S5)
tools/check-strings.allowlist    ← files still holding UI literals (P3-S5 follow-up)
tools/input-scripts/             ← scripted button flows for smoke-session.py (P4-S4/P4-S5)
tools/seed-locale-fr.json        ← French seed-settings payload for localization captures (P4-S5)
tools/device-osk-flows.py        ← Ally device OSK flows via devd virtual gamepad (P4-S5)
tools/smoke-session.py           ← headless Weston shell smoke harness (P3-S2) + --resume-sim (P3-S4/P4-S4 input)
tools/soak-session.py            ← headless shell soak harness: CPU/RSS/PERF thresholds (P3-S4)
tools/subset-fonts.sh            ← deterministic font subsetting (--check/--update, P3-S3)
tools/font-codepoints.txt        ← shipped font codepoint list (U+0020..U+007E + U+2022)
tools/fonts/full/                ← full upstream TTF originals (not installed, P3-S3)
.github/workflows/shell-verify.yml ← CI: build + ctest + wiring + test-flags, -Werror, ASan/UBSan and headless smoke jobs
.github/workflows/license.yml    ← CI: check-license.sh + subset-fonts.sh --check

include/
└── shell.h             ← Screen enum, navigation stack, global state struct

CMakeLists.txt
```

## Key Invariants — Do Not Break

- **The shell must always be running** — it is supervised by `playos-init`. Do not call `exit()` except on unrecoverable init failure.
- **Navigation stack discipline**: every screen push must have a corresponding pop path. There must always be a way back to HOME.
- **Controller input only** for navigation. Do not read keyboard keycodes for navigation logic (allowed only in dev text-entry fields).
- **No direct IPC socket access** — use `libplayos` (from `playos-platform-api`) for system, storage, lifecycle, and logging. **Exception for input:** the shell is trusted and needs SYSTEM/QUICK_MENU buttons that `libplayos` input API strips. The shell reads controller input directly through the evdev backend (see Sprint 5 review decision). Long term, this will move to a privileged compositor protocol.
- **Launch flow**: the shell calls `playos_trusted_launch_game()` over the trusted control socket (`LaunchGame` via `playos-runtime`; Game Detail `screen_game_detail.c:112`, Store Play `store_runtime.c:394`). init spawns the game; the shell consumes `GameStarted`/`GameExited`/`GameCrashed` lifecycle events and must not assume the game has started until the ack/lifecycle event arrives.
- **60 fps target**: all screen renders must complete within 16ms. No blocking I/O on the render thread.
- **Render-thread I/O (P1-S1):** `*_draw()` never performs file/device I/O. The update-bundle scan, install-payload mount probe and installer `/sys/block` disk scan run as one-shot `shell_probe` pthread jobs (`src/shell_probes.c`, results applied in `shell_probes_tick()` with a generation guard; the loop stays busy while a probe runs). Recovery log content is loaded once when the content view opens; Library and Settings storage lines are cached with a 5 s refresh.
- **Signal safety and input recovery (P1-S2):** SIGINT/SIGTERM/SIGUSR1 handlers set only `volatile sig_atomic_t` flags (`g_exit_signal`, `g_screenshot_request`); the exit log happens after the loop exits. Reserved/touch evdev fds are reopened by stored device path on `ENODEV`/`EBADF`/`EIO` at the 2 s rescan cadence; reserved nodes are deduped per path (`fd_table.c`) and closed before re-discovery.
- **Canonical profile id (P1-S2):** profile switches go through `settings_canonical_profile_id(s, requested)` (valid id, else `"default"`); `s->profile_id` and `PLAYOS_PROFILE_ID` are never set from an unvalidated id.
- **Hold-to-confirm (P1-S5):** destructive/power confirms run through `shell_hold_confirm_update()`/`shell_hold_confirm_progress()` (`hold_confirm.c`): installer disk erase 3.0 s; recovery reset/rollback, System power/restart-to-apply, Users power/profile-delete and gallery deletes 1.5 s. A must be held, B cancels, modals draw a hold bar + cue. Gallery/Users toasts use the shared `shell_toast_push()` top toast; no per-screen message fields.
- **Screen registry (P2-S4):** every screen has one `SHELL_SCREEN` row in `src/shell_screens.def` (enum id, canonical scene/debug name, topbar section, enter/update/draw handlers, nullable `hud_owns`/`busy`); plain debug aliases are `SHELL_SCREEN_ALIAS` rows. `shell_screens.c` owns lookup dispatch (`shell_screen_enter/update/draw/hud_owns/busy/scene/topbar_section/lookup_debug`); `main.c` has no per-screen dispatch switches. Adding a screen = enum + one `.def` row + module; `tools/check-screen-wiring.sh` validates `.def` and state resets, `tests/test_screen_registry.c` checks metadata (`SCREEN_COUNT` is the count sentinel). Stateful debug presets stay in `shell_debug_screen_override()` before the lookup.
- **Shared UI helpers (P2-S1):** progress/hold bars use `ui_bar_draw()`/`ui_hold_gauge_draw()` (`ui_chrome.c`), centered confirm/update modals use `ui_modal_begin()` (`layout_modal_box()`), and the installer hold completion goes through `installer_confirm_start()` only; do not re-open-code bar or modal geometry in screens.
- **State ownership (P2-S5):** the only mutable file-scope globals in `main.c` are the signal-handler flags (`g_shell`, `g_screenshot_request`, `g_exit_signal`). UI audio tones and capture preview live in raylib-aware runtime blocks behind `s->ui_audio`/`s->capture` (allocated in `shell_init`, freed in `shell_shutdown`; `include/shell.h` stays raylib-free). The settings store context is `struct shell_settings_ctx` embedded as `s->settings_ctx`; context-dependent `settings_*` functions take `struct playos_shell *s` (`settings_load/apply/mark_dirty/flush/flush_now` and test/diagnostic helpers unchanged in role). `main()` is a thin `shell_init` → `shell_loop` → `shell_shutdown` wrapper with `shell_handle_trusted_event()` for the async event stream. Oversized screen update/draw functions are split into named static helpers (`settings_update_*`, `network_draw_*`, `gallery_update_*`, `users_update_*`, `download_row_draw_*`).
- **Suspend-safe time (P3-S4):** `s->elapsed_time`, frame pacing and every UI timer use
  `CLOCK_MONOTONIC` (awake time) — animations, toasts, splash, hold-to-confirm, store/account
  deadlines pause across s2idle. Resume is detected by `shell_resume_check()` via
  `shell_resume_suspend_seconds()` (`src/time_policy.c`, BOOTTIME−MONOTONIC delta jump > 1.0 s):
  it logs `system resumed after %.1fs suspend`, shuts down audio, resets retry/refresh timers
  (input, status, network, settings, storage, time, developer, account, `next_flush`) and
  cancels in-progress confirms/holds so a held button cannot complete across suspend. Pacing
  stays monotonic with its deadline re-anchor. `PLAYOS_DEBUG_RESUME_S=S` simulates one resume
  (dev/session/CI only; `smoke-session.py --resume-sim S`); `PLAYOS_PERF_FORCE=1` emits PERF
  records in session mode only (soak harness). `tools/soak-session.py` is the long-run check
  (clean exit, p95 ≤ 1000 ms, steady-state idle fps 0.5–2.5, RSS growth ≤ 8 MB after 15 s warm-up).
- **Localization seam (P3-S5/P4-S5):** all 40 files with UI draw/toast calls pass
  user-visible text through `shell_str()` (`src/shell_strings.c/.h`, `SHELL_STRINGS`
  X-macro table); `tools/check-strings.allowlist` is empty and `tools/check-strings.sh`
  guards every audited file (CI `verify`, expected `OK (40 audited, 0 allowlisted)`).
  Locales are registry-driven: `shell_strings_lang_count()`/`shell_strings_lang_at()`
  return `en` + partial `fr` (`SHELL_FR_STRINGS` overrides, missing ids fall back to
  English); `shell_strings_lang_valid()` is registry-backed. Settings → Appearance has
  the `Language` row at cursor 13 (Icon pack moved to 14); `settings_lang_open`/
  `settings_lang_cursor` mirror the font dropdown and reset alongside it. The
  per-profile `language` setting defaults to `en`; invalid locales fall back to `en`.
  `PLAYOS_PSEUDO_LOCALE=1` expands the localized string with accented glyphs (2 =
  extra-wide overflow stress) and the `_clipped` renderer logs `pseudo-locale clip:`
  while active. Glyphs come from the 291-codepoint subset (`tools/font-codepoints.txt`
  → `src/shell_font_codepoints.h` + `tools/subset-fonts.sh --update`).
- **Screen routing (S71)**: Home's top-nav Network pill opens `SCREEN_NETWORK`, Settings opens `SCREEN_SETTINGS` (whose `System & Updates` card opens `SCREEN_SYSTEM`; the old Home Y-to-System shortcut is gone), Media opens `SCREEN_MEDIA` (its Captures tile opens `SCREEN_GALLERY`), Settings opens `SCREEN_SETTINGS`, and the Library tile opens `SCREEN_LIBRARY`. The top-right user pill is both clickable (touch tap handled in `main.c` via the touch evdev wake fd + Raylib touch state) and selectable with D-pad in Home's top nav (Games → Media → Network → User → Settings); selecting it opens `SCREEN_PROFILE`; B returns to the previous screen and X switches profile. B returns to Home preserving `home.tile`/`focus`/`nav` from Network/System/Library. The classic Media Bar path is retired — do not reintroduce `media_bar*` modules, `home.legacy`, or the old hidden Network route. Recovery is a boot mode (`PLAYOS_RECOVERY=1`) and Installer is launched from System — both rail-less.

## Visual system (Sprint 60, shared kit in Sprint 68)

- The UI font is **Inter Regular/SemiBold** for classic screens; the OpenXMB Login/Home
  screens also load **Space Grotesk / Ubuntu derivative PlayOS / Space Mono** through
  `render_draw_text_face()`. Shipped TTFs are deterministic 96-codepoint subsets
  (`tools/subset-fonts.sh` + `tools/font-codepoints.txt`, 291 codepoints incl. Latin accents, generated `src/shell_font_codepoints.h`, full originals in
  `tools/fonts/full/`, licences in `assets/fonts/LICENSE-*.txt`); IBM Plex faces ship
  renamed as PlayOS Sans / PlayOS Mono (OFL RFN) and Ubuntu as "Ubuntu derivative
  PlayOS" (UFL 2(c)), see `assets/fonts/README`. `render_font_init()` falls back to
  Silkscreen then raylib default.
- All screens use the single token header `src/shell_tokens.h`: fixed OpenXMB palette/design
  tokens (`XMB_*`, 1280×720 design units, `xmb_font_scale`), classic fractional roles
  (`UI_*`, `ui_font_scale`) and semantic `SHELL_COLOR_*`/`SHELL_SCRIM_ALPHA` colours.
  `ui_tokens.h`/`xmb_tokens.h` were folded into it in Sprint 72 and removed; `login_design.h`
  was removed
  in Sprint 68. OpenXMB screens (Home, Library, Network, System) suppress the classic top HUD
  via their `*_hud_owns()` hook and draw `xmb_draw_topbar()`/`xmb_draw_home_backdrop()`.
  `ui_metrics.c` applies the process-global per-user text scale (100/110/120%, default
  110% on ROG/Ally, 100% elsewhere) before nearest-even quantization with a 16 px floor,
  spacing `max(0.5, size*0.03)` (S79); `xmb_font_scale()` boosts design sizes <17 px by
  `(17-d)*0.42` for readable small roles. Status telemetry uses 28u icons, 18u text and
  a 42u pill; the top-bar cluster aligns to 42u. P2-S6 adds `xmb_px()` plus `XMB_TOPBAR_*`
  design tokens; `xmb_draw_topbar()` uses those tokens (no inline numeric `* u` in the
  topbar), the modal radius factor is `UI_MODAL_RADIUS_FACTOR`, and `UI_HUD_MIN_PX` (24 px) /
  `UI_SDF_AA_PAD_PX` (2 px) name the pixel floors; `UI_FOCUS_SCALE_MOTION` was removed.
- Shared OpenXMB chrome lives in `src/xmb_ui.c/.h`: glow texture/ellipse, wave ribbons +
  particles and deep-navy backdrop. Screen-specific presets stay in `screen_home.c` (12 waves
  + particles, two glow layers) and `screen_users.c` (10 waves, one glow layer). Bottom hint
  bars/footers were retired and their hint/footer plumbing was removed in P1-S4; layouts use
  the reclaimed bottom space. Shared Home-family
  chrome lives in `xmb_ui.c/.h`: `xmb_draw_topbar` (selected_nav parameter),
  `xmb_draw_home_backdrop`, used by the OpenXMB screens; each hides the classic status bar
  via its `*_hud_owns()` hook.
- Classic fractional layout/typography roles live in `src/shell_tokens.h`; pure helpers in
  `src/layout_math.c` (vertical rail at 4–23% W, horizontal content focus at 60% W/50% H, top
  HUD 6% H; `layout_hint_height()` is 0 because bottom hint bars were retired; P2-S1 adds
  `layout_bar_fraction()` and `layout_modal_box()`). Classic
  screens use `ui_font_scale(h, UI_FONT_*_FRAC)` roles rather than `h/240*dpi_scale`.
  `ui_chrome.c` owns glass panels/focus halos/chips/headers plus the shared
  `ui_bar_draw()`/`ui_hold_gauge_draw()`/`ui_modal_begin()` helpers (P2-S1).
- `shell_background.c` draws the classic themed gradient + flowing ribbons + soft glows
  (`shell_background_draw()`); the phase (`s->bg_anim_time`) advances only while the shell is
  busy and freezes at idle and under `reduce_motion`. High-contrast/OLED render the gradient
  only; `shell_background_static_draw()` is the no-waves path for Recovery/Installer.
- `shell_theme.c/.h` is the single palette/accent registry: ordered palette descriptors
  (`shell_palette_at/count/index`: blue/dark/high-contrast/oled/midnight) and accent
  descriptors (`shell_accent_at/count/index`: auto/blue/teal/amber/violet). Settings
  Appearance consumes these descriptors (do not duplicate palette values in screens);
  category tint slots are `SHELL_THEME_SLOT_{GAMES,SETTINGS,NETWORK,SYSTEM,POWER}` (numeric
  0..4, matching the retired Media Bar order). Persistence stays in `settings.c`.
- **Effective accent rule (P1-S3):** one `theme_accent_effective()` computes the accent for a
  palette/accent/slot (fixed accent ignores slot; `auto` uses the per-slot table; the
  high-contrast palette lifts every channel once, `c*0.60+0.40`). `shell_accent_rgb()`,
  `XMB_GLOW_CYAN`/`XMB_WAVE`/`XMB_FOCUS` and the classic focus ring share that value for a fixed
  accent (`XMB_PRIMARY` is `effective*0.65+0.35`); with `auto` the palette focus stays and
  palette tokens are unchanged. Settings Appearance swatches call `shell_accent_rgb()` for every
  accent (palette cards still preview the palette itself).
- `hud_model.c` exports only `hud_perf_name()` (power-profile name for the status bar); the
  retired top-HUD model was removed in P1-S4. The top strip is drawn by main on every shell
  screen.
- Icons: `assets/xmb/icons/` holds 16 original white-alpha SVGs + 256px PNGs + LICENSE/README;
  `icon_registry.c` is the pure registry (`icon_registry_paths` = PNG, `_svg_paths` = SVG),
  `shell_icons.c` tries installed then repo SVG via `shell_svg.c` (PlutoVG/PlutoSVG,
  straight-alpha 256px texture), then PNG, then procedural glyphs (never blank).
  `shell_icons_draw_category_icon()` resolves through this registry;
  `assets/media_bar/icons/` remains only as its last-resort PNG fallback.
  `CMakeLists.txt` installs `*.svg`, `LICENSE*`, `README` and vendored license files.
- OpenXMB input: Home D-pad left/right = tiles, up = top nav (Games/Media/Network/User/Settings),
  down = quick cards, A select (Store tile opens `SCREEN_STORE`), X/SELECT search, B user picker
  (Y does not open System since the S140 follow-up). Store (S119): source pill focus Left/Right or L1/R1 switch
  source, D-pad list, A opens Store Detail, X opens Store Downloads, Y opens Store Sources,
  B Home. Store Detail: A primary action (Download & Install / Update / Play / View
  Downloads / Retry), X Uninstall confirm, B back to Store. Store Sources: D-pad list,
  A select+refresh, X add (four OSK fields), Y remove confirm, B Store. Store Downloads:
  D-pad list, A/Right action menu, X clear completed, B returns to origin.
  Settings: 4-column 9-card hub grid (D-pad, A opens an area, Network/Storage/System
  cards jump to those screens, B Home); inside an area L1/R1 cycles
  areas, D-pad/L/R change values, B returns to the hub.
  Library: L1/R1 filter tabs, D-pad grid, A opens Game Detail, B Home (real provider from
  /data/games; Demos is empty because entries are installed/local). Network: L1/R1 switch tabs
  (Overview / Wi-Fi / Downloads / Cloud & Remote); Overview D-pad left/right picks the four
  service cards, A opens Wi-Fi/Downloads/Cloud or the shared Not available yet toast; Wi-Fi
  D-pad list, A connect, Y scan, X disconnect, B Home; Downloads uses the shared queue;
  Cloud & Remote show the shared Not available yet presentation.
  System/Power: 2-column grid (D-pad), A activate, B Home;
  modals own input while active. Login uses the Spotlight Strip (S78): circular avatar
  carousel with Guest → existing users → Add User, selected user centred and scaled with
  double glow rings, neighbours faded, and the persisted `last_active_at` pill under the
  centred profile.
- Host tests (43 suites with `-DBUILD_TESTS=ON`; register new ones with the
  `add_shell_test()` CMake helper so `-UNDEBUG`/`-Werror`/sanitizers apply): `library_view theme timezone settings
  gallery update_flow transition downloads store_model store_icons shader_compat layout_math
  library_model shell_paths shell_probe fd_table render_math hold_confirm motion time_policy strings screen_registry
  installer_model user_name system_model storage_model input_script json_util
  shell_state home_model hud_model icons sdf_math svg screen_wiring dev_model bt_model
  settings_hub cloud_models cloud_data cloud_worker perf_stats account_qr`. Run
  `tools/check-screen-wiring.sh` before adding/changing screens; it validates
  `src/shell_screens.def` (one row per enum, unique names/aliases, handler prototypes and
  definitions) and the state reset hooks. Debug names resolve through `shell_screens.def`
  canonical names + plain aliases, plus the stateful presets (`login`, `downloads`,
  `store-detail`, `store-downloads`, `detail`, `settings` tab aliases, `recovery`,
  `games_search`/`games_nomatch`, `installer_confirm`, `recovery_logs`/`recovery_confirm`);
  unknown names log and leave the initial screen unchanged. Stitch labels are aligned via
  `docs/stitch-screen-contract.md`. Store dev mock is selected only when
  `PLAYOS_STORE_MOCK=1` and `/etc/playos/devd.enable` exist; production uses the real API.
- Boot splash: `screen_splash.c` draws the overlay on top of the `SCREEN_USERS` picker; the
  picker is already entered so the fade reveals it. While `s->splash.active`, main routes
  update to `screen_splash_update()` (A starts fade), marks the loop busy, and draws the
  splash after the current screen. `shell_debug_screen_present()` skips splash for debug
  runs; recovery and normal picker flow are unchanged. Under reduce-motion
  `screen_splash_enter()` leaves `active=false` (splash skipped) and
  `shell_effects_draw_splash()` freezes its phase. Logo is `assets/xmb/boot/playos-logo.svg`.
- **State ownership (S70/S71):** screen/input controller state lives in plain-C structs in
  `include/shell_screen_state.h` embedded in `struct playos_shell` (`home`, `library_view`,
  `system_view`, `network`, `users`, `gallery`, `about`, `time`, `input`) with reset hooks in
  `src/shell_screen_state.c`; Gallery GPU texture handles stay in a local `gallery_resources`.
  `shell_network_state_reset()` restores scan-child sentinels (`scan_pid/scan_fd = -1`);
  `net_enter(s)` cancels/reaps an in-flight scan before resetting. The `net_*` API takes
  `struct playos_shell *`. Navigation goes through `shell_switch_screen()` (which owns the
  0.7 s full-rate change window; only the early `main()` HOME/recovery defaults write
  `current_screen` directly). JSON field/object/array parsing uses the shared tolerant
  `src/json_util.c/.h`; do not add hand-rolled readers.
- Screenshot albums (S61): album directories under the active profile's `screenshots/`
  folder; `gallery_scan.c` scans All (recursive) or one album, validates names and owns the P3-S1 pure path helpers (`gallery_entry_path`/`gallery_album_path`/`gallery_trim_name`);
  `screen_gallery.c` uses X for the Albums menu (A select, Y rename OSK, START delete album),
  START for Move to Album (including New Album via OSK), Y delete screenshot, B back.

## Rendering (Sprint 5.5 — Raylib 6.0)

Rendering is done by **vendored Raylib 6.0** through a custom PlayOS platform backend, `external/raylib/src/platforms/rcore_playos.c` (registered as `PLATFORM_PLAYOS`). The shell no longer manages EGL surfaces/contexts directly.

The backend owns:
- Wayland connection + `wl_compositor`/`xdg_wm_base`/`playos_manager_v1` globals
- A fullscreen `xdg_toplevel` surface (no decorations, no resize)
- `wl_egl_window` + EGL/GLES2 context (made current before raylib's `rlgl` init)
- Frame pacing and buffer swap

`render_util.c` wraps raylib draw calls (`BeginDrawing`/`ClearBackground`, `DrawTextEx`/`MeasureTextEx`, line/rect primitives) and owns the cached analytic SDF shader used for rounded rectangles/capsules, circles, rings/sectors and arcs (S75). SDF shader failure is detected by comparing against `rlGetShaderIdDefault()` and falls back to Raylib primitives. Shader init validates uniform locations via `src/render_math.[ch]` (`render_uniforms_valid`) and releases an owned shader before zeroing its id (never the raylib default); the gradient text shader clamps its range span (`render_gradient_range_span`, GLSL `max(..., 1.0)`). Text, wave ribbons (`render_draw_line`) and procedural icon fallbacks remain on Raylib paths; there is no raw-GL screen renderer.

OpenXMB screens draw over `xmb_ui.c`'s shared backdrop/waves (`xmb_draw_home_backdrop`) using
design-unit fractions (`u = H/720`), Space Grotesk/Ubuntu derivative PlayOS/Space Mono faces and the `XMB_*`
tokens from `shell_tokens.h`. Classic panels (Game Detail/About/Time/Gallery/Recovery/Installer)
draw over `shell_background.c` with `shell_theme` colours, `UI_FONT_*` roles and semantic
`SHELL_COLOR_*` tokens; Recovery/Installer stay on `shell_background_static_draw` with
`render_*` primitives only (no xmb glow/waves/textures/direct Raylib). Game icons come from
`screen_library.c`; category icons resolve through `shell_icons.c`/`icon_registry.c`, with
`assets/media_bar/icons/` only as a fallback when an xmb PNG is missing.

## Settings and UI Feedback (Sprint 32)

- Persisted options live in the versioned `/data/config/settings.json` store (S37); the legacy `theme`, `status-bar`, `reduce-motion` and `ui-sounds` files are migrated on first load.
- **Palette-driven XMB tokens (S80):** `shell_tokens.h` color macros now resolve through
  `xmb_colors()` (built from the active `shell_theme` palette table in `shell_theme.c`);
  palette and accent changes immediately recolor OpenXMB screens as well as classic screens.
  Geometry/layout constants stay fixed.
- **Waves & stars (S80):** `shell_effects.c/.h` owns the XMB wave/particle renderer,
  classic ribbon background and splash waves/stars. One per-user flag `waves_stars`
  (default true, Appearance → `Waves & stars` On/Off) gates all of them; base gradients and
  static glows remain. `xmb_draw_backdrop()`, `shell_background_draw()` and the splash call
  the component.
- **Unified Shell Bar (S80):** `shell_bar_draw_status()` is the single renderer and
  visibility model for Time, Wi-Fi, Battery, Profile and Hz across Login, the XMB top bar
  and classic screens; `shell_hud_draw()`/`shell_hud_draw_login()` and `xmb_draw_topbar()`
  all call it. `status_bar_mode == SHELL_STATUS_BAR_OFF` hides the whole cluster everywhere;
  per-item `status_time/status_wifi/status_battery/status_profile/status_hz` flags persist in
  the profile settings JSON and are edited in Settings → Appearance (checkboxes).
- **Power → Performance** is adjustable with D-pad Left/Right or A (Balanced → Performance → Power Save). It calls `playos_power_request_profile()`; the shell applies the `PerfProfileChanged` event immediately and shows the active profile in the status bar. Battery and temperatures stay read-only.
- Appearance (Settings tab) edits them with the controller: Up/Down selects a row, Left/Right or A changes it. The `Text size` row cycles Compact/Standard/Large (100/110/120%) and applies immediately through `ui_metrics_set_text_scale()`.
- UI sounds synthesise four tones at runtime (`shell_make_tone`): move 880 Hz, confirm 1320 Hz, back 660 Hz, error 220 Hz, each with a 2 ms attack/release and a −16..−20 dBFS peak. They play through Raylib's audio device, which is **closed before a game starts** and re-acquired afterwards (ADR-0007). Do not add a second playback path.
- **Motion policy (P2-S3):** `shell_motion_enabled()` (`include/shell.h`) gates animation (the boot splash logs `boot splash skipped (reduce motion)` and skips when disabled) and
  `shell_motion_ease()` (`src/motion.c`, pure, host-tested) does the exponential easing.
  Home/Media/Users ease through it (busy helpers return false when disabled); the shared
  background phase is frozen in `main.c:2067`; the boot splash is skipped. Bars, modals and
  toasts stay immediate. Reduce motion disables easing and the focus scale while keeping
  focus alpha and glow.
- Screenshots show a bottom-right thumbnail for ~3 s; the toast sits top-centre so it clears screen headings.

## Frame Callback Vsync

The shell enables opt-in frame pacing with `platform_playos_set_frame_pacing(1, 60.0)`
and `SetTargetFPS(0)`. `rcore_playos.c`'s `SwapScreenBuffer()` then:
1. Requests a `wl_surface_frame` callback before swapping, so it is tied to the
   commit of the buffer just rendered.
2. Calls `eglSwapBuffers()` (non-blocking, swap interval 0).
3. Polls the Wayland fd for the callback up to the absolute 60 Hz deadline; if
   the surface is hidden or the callback stalls, the deadline timeout proceeds
   without deadlocking. Remaining time to the deadline is slept with
   `clock_nanosleep(TIMER_ABSTIME)`.
4. Advances the deadline by 1/60 s, so steady-state frames land every second
   vblank on a 120 Hz panel (Ally) and every vblank on 60 Hz panels.

The pacing is opt-in so `playos-overlay` and `playos-installer`, which share
this backend, keep the unpaced swap path.

`src/main.c` is event-driven between renders: when idle it blocks in `poll()`
on the gamepad, reserved-key, inotify, lifecycle and shell-listener fds (idle
redraw ticks at 1 fps), and while a game is foreground (`is_suspended`) it
blocks the same way instead of spinning. A button press wakes the loop
immediately; no `usleep` polling loop remains.

**PERF telemetry (S62/S73):** on dev images (`/etc/playos/devd.enable`) the shell emits
`PERF {json}` lines from rendered frame intervals. Each emitted window is single-scene:
`scene` is derived from `current_screen` (`users`, `home`, `library`, `settings`, `gallery`,
`game_detail`, `store`, `store_detail`, `store_sources`, `store_downloads`,
`network`, `system`, `recovery`, `installer`, `about`, `time`, `account`,
`account_register`, `trophies`, `leaderboard`, `developer`); a screen change
discards partial intervals and restarts the ≥5 s window (`perf_window_reset`). Production
images emit nothing; keep the human `fps (...)` line unchanged.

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

**Device recovery (S97/P1-S2):** reserved nodes are stored in `reserved_fds` as a path-keyed table (`src/fd_table.[ch]`, one fd per unique `/dev/input/eventN`); the touch path is kept in `s->touch_path`. On `ENODEV`/`EBADF`/`EIO` the gamepad re-discovers, reserved nodes reopen by stored path and the touch node reopens/rediscover at the 2 s rescan cadence; `shell_input_open_reserved_nodes()` closes any existing reserved fds before clearing the table.

**Device OSK flows (P4-S5):** headless `--no-overlay` sessions have no OSK, so Users
add/rename, Library search and Store source add are covered on the Ally by
`tools/device-osk-flows.py` (devd virtual gamepad + screenshots). The overlay latches
gamepad key edges into a queue and emits one PRESSED→RELEASED pair per key
(`playos-refdistro` `0182474`) so LVGL's ~33 ms keypad poll never drops short presses;
without that fix keypad navigation is intermittent.

**Scripted input (P4-S4):** `PLAYOS_DEBUG_INPUT_SCRIPT=<file>` (dev/session only, unset in production) is parsed once in `shell_input_init()` into a fixed 256-event array (`src/input_script.[ch]`): lines are `<t_ms> press|release <BUTTON>` (comments `#`, timestamps absolute ms from the first `shell_input_poll()`, tokens `SOUTH/EAST/WEST/NORTH`, `DPAD_*`, `L1/R1/L3/R3`, `START/SELECT`, `SYSTEM/QUICK_MENU`; `POWER` excluded; bad lines warn/skip). `shell_input_poll()` injects due events (sets both the held bit and the `buttons_pressed` edge; logs `input: script press|release NAME`) even with no gamepad device, and the idle poll timeout is capped at the next event. `shell_switch_screen()` logs `shell: screen -> <scene>`; the dev SIGUSR1 screenshot waits until all scripted events plus `SHELL_INPUT_SCRIPT_SETTLE_MS` (300 ms) have run. `smoke-session.py --input-script FILE` sets the env, `--seed-screenshot`/`--seed-game` seed fixtures; flow scripts live in `tools/input-scripts/`.

## Code Conventions

- C99. Link against libplayos and the vendored Raylib 6.0 static library (which itself links libwayland-client, libwayland-egl, libEGL, libGLESv2).
- Screen modules expose `screen_NAME_enter()`, `screen_NAME_update()`, `screen_NAME_draw()`; OpenXMB/Users screens that draw their own top chrome also expose `screen_NAME_hud_owns()` (and `screen_home_busy()`/`screen_users_busy()` where animation needs full rate).
- Global shell state is in a single `struct playos_shell` — no global mutable variables outside it (signal-handler flags `g_shell`/`g_screenshot_request`/`g_exit_signal` in `main.c` are the documented exception).
- Builds compile with `-Wall -Wextra` (no `-Wno-unused-parameter` since P2-S6); keep zero warnings and use `(void)param;` for intentionally unused callback parameters. Store logger callbacks forward through `PLAYOS_LOG_*` (no direct `fprintf(stderr)`).
- Asset loading happens at startup (`screen_NAME_enter`), not per-frame. Account-link QR is encoded once on `AccountLinkStart` into `shell_account_state.qr_buf` and drawn as module rectangles each frame (no per-frame encode; white quiet-zone card for phone cameras).
- UI dimensions are specified as fractions of `GetScreenWidth()`/`GetScreenHeight()` — never hardcoded pixel values.

## Build Commands

```sh
cmake -B build
cmake --build build
# Host tests + guards (add_shell_test() registers them with -UNDEBUG automatically)
cmake -B build -DBUILD_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build && ctest --test-dir build --output-on-failure
bash tools/check-screen-wiring.sh && bash tools/check-strings.sh
bash tools/check-test-flags.sh build/compile_commands.json
# Optional: -DPLAYOS_WERROR=ON (CI `werror` job) and -DPLAYOS_SANITIZE=ON (CI `sanitize` job)
# Dev: run inside a nested Wayland session (see playos-spec/src/dev-environment.md)
WAYLAND_DISPLAY=wayland-1 ./build/playos-shell
# Dev: start on a named screen for screenshots (no controller input needed)
PLAYOS_DEBUG_SCREEN=system ./build/playos-shell
# Debug screen names: every canonical SHELL_SCREEN name in src/shell_screens.def, plain
# aliases, and the stateful presets (login, downloads, store-detail, detail, settings tab
# aliases, recovery, games_search, installer_confirm, recovery_logs/recovery_confirm). On a
# dev unit the same names can be written to /data/config/shell-debug-screen; absent in
# production.
# Headless shell smoke (P3-S2, CI `smoke` job): boots the real shell in session mode under
# headless Weston, captures the 10-screen matrix and validates PNGs/logs (`--json` report);
# needs the host session payload (build-host-session.sh) and `weston`; missing prerequisites
# park with `PARKED:` and exit 0. Input injection/uinput is unavailable, so screens are
# selected with PLAYOS_DEBUG_SCREEN (not navigation); smoke-artifacts/ is gitignored.
python3 tools/smoke-session.py --playos ../playos-tools/sdk/bin/playos \
  --sdk-root ../playos-tools/sdk --out smoke-artifacts
# Resume-sim capture (P3-S4): sets PLAYOS_DEBUG_RESUME_S and requires the resume log marker.
python3 tools/smoke-session.py --screens home --resume-sim 30 --out smoke-artifacts/resume
# Pseudo-locale overflow check (P3-S5, dev-only; PLAYOS_PSEUDO_LOCALE=1 accents, =2 stress)
PLAYOS_PSEUDO_LOCALE=1 python3 tools/smoke-session.py --screens about --out smoke-artifacts/pseudo
# P4-S1 extended coverage / reduce-motion / game lifecycle: see README smoke section; examples:
python3 tools/smoke-session.py --extended --out smoke-artifacts/extended
python3 tools/smoke-session.py --reduce-motion --screens splash,users,home,media --out smoke-artifacts/reduce-motion
# P4-S4 scripted input flows (--input-script -> PLAYOS_DEBUG_INPUT_SCRIPT):
python3 tools/smoke-session.py --screens home --input-script tools/input-scripts/nav-home-library.txt \
  --expect-log 'screen -> library' --out smoke-artifacts/input-nav
python3 tools/smoke-session.py --screens library --seed-game \
  --input-script tools/input-scripts/nav-library-detail-back.txt \
  --expect-log 'screen -> game_detail' --out smoke-artifacts/input-library-detail
python3 tools/smoke-session.py --screens gallery --seed-screenshot \
  --input-script tools/input-scripts/gallery-hold-complete.txt \
  --expect-log 'screenshot deleted' --out smoke-artifacts/input-hold-complete
python3 tools/smoke-session.py --screens gallery --seed-screenshot \
  --input-script tools/input-scripts/gallery-hold-cancel.txt \
  --expect-log 'delete cancelled' --out smoke-artifacts/input-hold-cancel
# P4-S5 localization (fr seed + scripted Language switch):
python3 tools/smoke-session.py --screens about,storage,home,appearance \
  --seed-settings tools/seed-locale-fr.json --expect-log 'language: fr' \
  --out smoke-artifacts/locale-fr
python3 tools/smoke-session.py --screens appearance \
  --input-script tools/input-scripts/settings-language-fr.txt \
  --expect-log 'language -> fr' --out smoke-artifacts/input-language
python3 tools/smoke-session.py --game ../playos-samples/sdk-reference --game-build-dir /tmp/sdkref-build \
  --terminate-after 0.5 --expect-log 'async: game started' --expect-log 'async: game exited' \
  --expect-compositor-log '-> SHELL_FOREGROUND' --out smoke-artifacts/game-lifecycle
# Soak harness (P3-S4): cycles screens, samples /proc CPU/RSS + PERF/fps, checks thresholds
# (clean exit, p95 <= 1500 ms, idle fps 0.5-2.5, RSS growth <= 8 MB after 15 s warm-up);
# soak-artifacts/ is gitignored.
python3 tools/soak-session.py --duration 120 --out soak-artifacts \
  --playos ../playos-tools/sdk/bin/playos --sdk-root ../playos-tools/sdk
```

## What NOT to Do

- Do not read game metadata from arbitrary paths — the shell scans the games directory returned by `playos_storage_get_games_path()` for `<id>/manifest.json` on startup/refresh (`screen_library.c`, `library_live.c`); manifest validation and sandboxed launch belong to init.
- Do not launch games by exec()-ing directly — call `playos_trusted_launch_game()` (trusted control IPC).
- Do not draw the overlay UI here — that is `playos-overlay`'s job.
- Do not reintroduce LVGL into the shell. The LVGL shell path was retired in Sprint 28;
  `playos-lvgl` is only for the overlay OSK (ADR-0014).
- Do not add a web browser, terminal emulator, or any non-gaming UI surface.
- Do not add mouse/keyboard navigation for production — controller-first. Touch taps
  mirror controller targets on the topbar/Library and the S119 Store screens via the shared
  `shell_input_touch_tap()` one-frame latch; OSK owns input while open.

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
- `src/screen_system.c` sends the IPC calls, owns the modal (A/B per phase) and provides
  `screen_system_item_{count,label,value}` / `screen_power_item_{count,label,value}`;
  `src/screen_system_view.c` renders the grid from those helpers; `src/main.c` parses
  `UpdateCheckResult`, `UpdateProgress`, `DownloadComplete`, `UpdateComplete`, `UpdateError`.
- A local `/data/updates` bundle is always scanned first, so the offline/USB path survives a
  failed or absent network. A successful online `update_available` clears the old local offer;
  a `staged` result rescans.
- Apply while a game runs is refused by init; `_ex()` surfaces `game_running` as a sentence.
  Do not add a second apply path.

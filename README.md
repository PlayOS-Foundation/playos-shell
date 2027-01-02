# PlayOS Shell

> Controller-first OpenXMB console UI rendered with Raylib 6.0 (vendored PlayOS Wayland/EGL/GLES2 backend). The persistent UI shown from boot onward, and while games are not in the foreground.

**Dependency position:** `playos-shell` depends on `playos-platform-api` (public `libplayos` API + the `playos_store_*` client) and uses `playos-runtime` (`libplayos-trusted`, `libplayos-store`) for trusted control-socket requests such as game launch and system actions.

## What This Repository Owns

- The persistent console UI application and controller-only navigation (D-pad, A/B/X/Y, L1/R1, reserved SYSTEM/QUICK_MENU via evdev)
- Local user picker/profiles, Home, Game Library, Game Detail
- Store client screens (catalog, detail, sources, downloads) over the S24 `playos_store_*` API
- Settings, Network, System/Power, Account, Trophies, Leaderboards, Profile, Media, Gallery, Storage and Developer screens
- Recovery and Installer scenes, plus the boot splash overlay
- Launch/terminate requests through `playos_trusted_launch_game()` and the lifecycle-event consumer
- Rendering with the vendored Raylib PlayOS backend (`external/raylib/src/platforms/rcore_playos.c`)
- UI state preservation and playtime accounting across game sessions

## Screens

24 enum screens (`include/shell.h`) plus the boot splash overlay; the detailed map, routing and
aliases live in [`AGENTS.md`](AGENTS.md) and [`docs/stitch-screen-contract.md`](docs/stitch-screen-contract.md).

| Screen | Opened from / notes |
|---|---|
| Users (Login) | Boot picker ("Who's using this console?"); Start/West opens the console power menu |
| Home | After sign-in; top-nav Games / Media / Network / User / Settings; Store and Library tiles |
| Game Detail | A on a game from Home recent/tile or Library |
| Library | Home Library tile (All / Installed / Demos) |
| Store | Home Store tile (catalog; A detail, X downloads, Y sources, B Home) |
| Store Detail | A on a Store item (install/update/play/uninstall; Play launches directly) |
| Store Downloads | X in Store (shared download queue and actions) |
| Store Sources | Y in Store (select/add/remove store sources) |
| Settings | Home Settings pill (9-card hub → Display, Appearance, Audio, Controller, Bluetooth, Performance & Power, Network, Storage, System & Updates) |
| System & Power | Settings → System & Updates (11 System rows + 3 Power rows; Developer row on dev images) |
| About | System → About |
| Date & Time | System → Date & Time |
| Trophies | System → Trophies or Game Detail → Trophies |
| Leaderboard | Game Detail → Leaderboards |
| Account | System → Account (PlayOSUniverse link, device-code QR) |
| Account Registration | Account → Create account (on-device registration wizard) |
| Profile | Top-bar user pill |
| Media | Home Media pill (app tile strip/hero; Captures opens Gallery) |
| Gallery | Media → Captures (screenshots and albums) |
| Network | Home Network pill (connection card, Wi-Fi, Downloads and Cloud & Remote tabs) |
| Storage | Settings → Storage & Saves (internal storage and microSD) |
| Developer | System → Developer (dev images only) |
| Recovery | Boot mode `PLAYOS_RECOVERY=1` (rail-less scene) |
| Installer | System/Installer action (rail-less install flow) |

The boot splash is an overlay drawn over the picker (1.8 s hold + 0.55 s fade; A skips).

## Controller Navigation

Navigation is controller-only; mouse/keyboard are not used in production.

| Button | Action |
|---|---|
| D-pad / L / R | Navigate focus / change values |
| A | Select / confirm; destructive and power confirms require **holding A** (`shell_hold_confirm`) |
| B | Back / cancel (always returns to the logical parent) |
| X / Y | Screen actions (e.g. Store downloads/sources, uninstall, refresh) |
| L1 / R1 | Switch tabs or pages |

## Building and Testing

```bash
# Host dependencies and the libplayos/playos-runtime build order are in CONTRIBUTING.md
cmake -B build -DBUILD_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure          # 42 host suites
bash tools/check-screen-wiring.sh
bash tools/check-strings.sh
bash tools/check-test-flags.sh build/compile_commands.json
```

Optional flags: `-DPLAYOS_WERROR=ON` (CI `werror` job) and `-DPLAYOS_SANITIZE=ON` (ASan+UBSan
CI `sanitize` job). CI is `.github/workflows/shell-verify.yml`; see
[`CONTRIBUTING.md`](CONTRIBUTING.md) for dependency setup, flags and the `add_shell_test()` helper.

### Headless smoke harness

`tools/smoke-session.py` boots the real shell in session mode under headless Weston and
captures a 10-screen matrix (`splash`, `users`, `home`, `library`, `settings`, `store`,
`network`, `system`, `about`, `storage`), validating PNG structure/dimensions/non-blank and
distinct hashes plus shell.log markers (`--json` report in `smoke-artifacts/report.json`).
It needs the host session payload (`playos-refdistro/scripts/build-host-session.sh`) and
`weston`; missing prerequisites park with `PARKED:` and exit 0. Screens are selected with
`PLAYOS_DEBUG_SCREEN`; P4-S4 adds dev-only scripted button injection (`--input-script`) for
navigation and interaction flows without uinput.

```bash
python3 tools/smoke-session.py \
  --playos ../playos-tools/sdk/bin/playos \
  --sdk-root ../playos-tools/sdk \
  --out smoke-artifacts
python3 tools/smoke-session.py --screens home --resume-sim 30 --out smoke-artifacts/resume
```

`--resume-sim S` sets `PLAYOS_DEBUG_RESUME_S=S` (P3-S4) so the session exercises the
suspend/resume path and asserts the `system resumed after` log marker.

P4-S1 adds extended state coverage:
`--extended` captures 25 extra presets (settings tabs, gallery, time, profile, media, store
sub-screens, installer/recovery confirm states, trophies/leaderboard, account, developer,
search/detail/login/downloads); `--reduce-motion` seeds `reduce_motion: true` in the isolated
profile (splash logs `boot splash skipped (reduce motion)`); `--seed-settings FILE` seeds any
profile settings JSON; `--expect-log TEXT` / `--expect-compositor-log TEXT` assert log text.
`--game DIR [--game-build-dir DIR]` runs the lifecycle flow: launch the session-built game,
send `TerminateGame`, assert `async: game started`/`async: game exited` and the compositor's
`-> SHELL_FOREGROUND`, then trigger a `SIGUSR1` screenshot and validate it:

```bash
python3 tools/smoke-session.py --extended --out smoke-artifacts/extended
python3 tools/smoke-session.py --reduce-motion --screens splash,users,home,media \
  --out smoke-artifacts/reduce-motion
python3 tools/smoke-session.py --game ../playos-samples/sdk-reference \
  --game-build-dir /tmp/sdkref-build --terminate-after 0.5 \
  --expect-log 'async: game started' --expect-log 'async: game exited' \
  --expect-compositor-log '-> SHELL_FOREGROUND' --out smoke-artifacts/game-lifecycle
```

P4-S4 adds scripted controller input for interactive flows. `--input-script FILE` sets the
dev-only `PLAYOS_DEBUG_INPUT_SCRIPT` environment variable (one event per line:
`<t_ms> press|release <BUTTON>`, absolute milliseconds from the shell's first poll, `#`
comments, `POWER` excluded). `--seed-screenshot` writes a valid PNG into the isolated default
profile's `screenshots/` directory; `--seed-game` writes a manifest-only `smoke-fixture` game
(game id `smoke-fixture`, name `Smoke Fixture`). Every screen transition logs
`screen -> <scene>`, and the session SIGUSR1 screenshot is deferred until all scripted events
plus a 300 ms settle have run:

```bash
python3 tools/smoke-session.py --screens home \
  --input-script tools/input-scripts/nav-home-library.txt \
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
```

P4-S5 completes localization: `shell_strings.h` now carries a locale registry
(`en` + partial `fr`, `shell_strings_lang_count()`/`shell_strings_lang_at()`), `shell_str()`
resolves the active locale before pseudo expansion, and Settings → Appearance has a
`Language` row (A opens the dropdown, Up/Down selects, A applies; Left/Right cycles directly).
Seed `{"v":1,"language":"fr"}` via `tools/seed-locale-fr.json` and capture sample screens; the
scripted Language flow can also switch at runtime. `tools/check-strings.allowlist` is empty
and all 40 audited files route UI text through `shell_str()`:

```bash
python3 tools/smoke-session.py --screens about,storage,home,appearance \
  --seed-settings tools/seed-locale-fr.json --expect-log 'language: fr' \
  --out smoke-artifacts/locale-fr
python3 tools/smoke-session.py --screens appearance \
  --input-script tools/input-scripts/settings-language-fr.txt \
  --expect-log 'language -> fr' --out smoke-artifacts/input-language
```

Device-only OSK text-entry flows (P4-S5) use the dev companion's virtual gamepad to drive
the overlay's LVGL keyboard on the ROG Ally: `tools/device-osk-flows.py --host <ally-ip>
--flow users-add|users-rename|library-search|store-source-add`. The flows need the latched
OSK keypad input from `playos-refdistro` `0182474` (short presses are queued and delivered as
PRESSED+RELEASED so LVGL's 33 ms poll never drops them) in the running image/overlay. The
Users add flow stops at the colour picker and cancels (no profile created), users-rename
renames and restores the name, and store-source-add fills the first two OSK fields then
cancels; screenshots land in `--out`. Headless `--no-overlay` sessions still have no OSK.

For long-run evidence, `tools/soak-session.py` cycles screens under headless Weston,
sampling shell CPU/RSS from `/proc` and `PERF`/`fps` records from `shell.log` (the session-only
`PLAYOS_PERF_FORCE=1` gate), and validates the documented thresholds (clean exit, p95 frame
≤ 1000 ms, steady-state idle fps 0.5–2.5, RSS growth ≤ 8 MB after a 15 s warm-up):

```bash
python3 tools/soak-session.py --duration 120 --out soak-artifacts \
  --playos ../playos-tools/sdk/bin/playos --sdk-root ../playos-tools/sdk
```

The CI `smoke` job builds the host deps + session payload, builds the session sample, runs the
10-screen smoke, the resume-sim capture, the extended (35-capture) smoke, reduce-motion
captures, the scripted input flows (navigation, settings, library detail, hold-confirm
complete/cancel), the game lifecycle flow and a 120 s soak, and uploads `smoke-artifacts/` +
`soak-artifacts/` (screenshots, logs, `report.json`). Both artifact dirs are gitignored.

### Localization seam (P3-S5)

Audited modules and screens fetch user-visible text via `shell_str()` (`src/shell_strings.h`,
English defaults); `tools/check-strings.sh` guards the audited set against literal UI text and
lists pending screens in `tools/check-strings.allowlist`. The per-profile `language` setting
defaults to `en` and falls back to English for unsupported ids. `PLAYOS_PSEUDO_LOCALE=1`
(dev/session only) expands strings with accented glyphs (`2` = extra-wide overflow stress;
the `_clipped` renderer logs `pseudo-locale clip:`); run the smoke harness with it to capture
pseudo-locale screenshots. Shipped fonts cover 291 codepoints (`tools/font-codepoints.txt`,
`src/shell_font_codepoints.h`), regenerated with `tools/subset-fonts.sh --update`.

## Documentation

- Full specification: [`playos-spec/src/playos-shell-spec.md`](https://github.com/PlayOS-Foundation/playos-spec/blob/main/src/playos-shell-spec.md)
- Agent/contributor guide: [`AGENTS.md`](AGENTS.md)
- Stitch → shell contract: [`docs/stitch-screen-contract.md`](docs/stitch-screen-contract.md)
- Contributing and local build/test setup: [`CONTRIBUTING.md`](CONTRIBUTING.md)

The maintained shell module pages and status live in the `playos-memorymap` repository
(`MODULES/shell/index.md`, `architecture.md`, `devquality.md`, `maturity*.md`).

## License

Licensed under **MIT** — see [`LICENSE`](LICENSE): Vendored external libraries, fonts, icons and assets keep their own licenses; see THIRD_PARTY_NOTICES.md and license files under `external/` and `assets/`.

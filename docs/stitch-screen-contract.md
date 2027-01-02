# Stitch → PlayOS Shell Screen Contract (Sprint 78)

Stitch project: `projects/7127596099266794835` (“Raylib OpenGL Console Shell”).
Stitch labels were aligned with shell names on 2026-12-19. Use this contract for every new
Stitch screen implementation; the memory-map recipe
`playos-memorymap/RECIPES/18-stitch-to-shell.md` is the operational procedure.

## Canonical screen map

| Stitch label | Shell screen / debug | Module | PERF scene | State reset | Status |
|---|---|---|---|---|---|
| Boot Splash | overlay (normal boot; debug overrides skip) | `screen_splash.c` | n/a (overlay) | `shell_splash_state_reset` | implemented |
| Login | `SCREEN_USERS` / `users` (alias `login`) | `screen_users.c` | `users` | `shell_users_state_reset` | implemented (Spotlight Strip) |
| Home | `SCREEN_HOME` / `home` | `screen_home.c` | `home` | `shell_home_state_reset` | implemented |
| Game Library | `SCREEN_LIBRARY` / `library` (alias `game-library`) | `screen_library_view.c` + `library_live.c` | `library` | `shell_library_view_state_reset` | implemented (real `/data/games` provider, S119) |
| Game Detail | `SCREEN_GAME_DETAIL` / `detail` (`game_detail`) | `screen_game_detail.c` | `game_detail` | n/a | implemented, no dedicated Stitch design |
| Media | `SCREEN_GALLERY` / `gallery` (alias `media`) | `screen_gallery.c` | `gallery` | `shell_gallery_state_reset` | partial: screenshot gallery/albums, not full Media |
| Store | `SCREEN_STORE` / `store` | `screen_store.c` | `store` | `shell_store_state_reset` | implemented (S119 catalog over S24 API; dev mock seam) |
| Store Detail | `SCREEN_STORE_DETAIL` / `store-detail` | `screen_store_detail.c` | `store_detail` | `shell_store_detail_state_reset` | implemented (S119; no dedicated Stitch design) |
| Store Sources | `SCREEN_STORE_SOURCES` / `store-sources` | `screen_store_sources.c` | `store_sources` | `shell_store_sources_state_reset` | implemented (S119 list/add OSK/remove; no dedicated Stitch design) |
| Store Downloads | `SCREEN_STORE_DOWNLOADS` / `store-downloads` | `screen_store_downloads.c` | `store_downloads` | `shell_store_downloads_state_reset` | implemented (S119 shared queue + actions; no dedicated Stitch design) |
| Network | `SCREEN_NETWORK` / `network` | `screen_network_view.c` | `network` | `shell_network_state_reset` | implemented (card-driven: selecting the Wi-Fi & Ethernet, Downloads or Cloud Saves card opens that detail view; B returns to the cards; Wi-Fi live) |
| Settings | `SCREEN_SETTINGS` / `settings`, tab aliases `display`/`audio`/`power`/`input`/`appearance` | `screen_settings.c` | `settings` | n/a | implemented (Stitch hub + 5 detail areas, S78) |
| System & Power | `SCREEN_SYSTEM` / `system` | `screen_system_view.c` + `screen_system.c` | `system` | `shell_system_view_state_reset` | implemented, no dedicated Stitch design |
| Account (PlayOSUniverse) | `SCREEN_ACCOUNT` / `account` (alias `identity`) | `screen_account.c` | `account` | `shell_account_state_reset` | implemented (Sprint 101 OpenXMB redesign; inline A/Y/X/B labels; device-code view shows a scannable QR; no dedicated Stitch design) |
| Trophies | `SCREEN_TROPHIES` / `trophies` (alias `achievements`) | `screen_trophies.c` | `trophies` | `shell_trophy_state_reset` | implemented (Sprint 113 OpenXMB; local-first, worker refresh, offline/unlinked CTA; no dedicated Stitch design) |
| Leaderboards | `SCREEN_LEADERBOARD` / `leaderboard` (alias `leaderboards`) | `screen_leaderboard.c` | `leaderboard` | `shell_leaderboard_state_reset` | implemented (Sprint 113 OpenXMB; manifest boards, top-N/me, local best; no dedicated Stitch design) |
| Account Registration | `SCREEN_ACCOUNT_REGISTER` / `account-register` | `screen_account_register.c` | `account_register` | `shell_account_register_state_reset` | implemented (Sprint 101 on-device wizard; no dedicated Stitch design) |
| About | `SCREEN_ABOUT` / `about` | `screen_about.c` | `about` | `shell_about_state_reset` | implemented, no dedicated Stitch design |
| Date & Time | `SCREEN_TIME` / `time` | `screen_time.c` | `time` | `shell_time_state_reset` | implemented, no dedicated Stitch design |
| Recovery | `SCREEN_RECOVERY` / `recovery` | `screen_recovery.c` | `recovery` | n/a | implemented, no dedicated Stitch design |
| Installer | `SCREEN_INSTALLER` / `installer` | `screen_installer.c` | `installer` | n/a | implemented, no dedicated Stitch design |
| Cloud & Remote | folded into `SCREEN_NETWORK` Cloud & Remote tab | `screen_network_view.c` | `network` | `shell_network_state_reset` | Not available yet tab (no backend) |
| Wi-Fi (standalone) | folded into `SCREEN_NETWORK` Wi-Fi tab | `screen_network_view.c` | `network` | `shell_network_state_reset` | mapped/merged (two-column parity) |
| Downloads | `SCREEN_STORE_DOWNLOADS` / `store-downloads`; also `SCREEN_NETWORK` Downloads tab | `screen_store_downloads.c` + `screen_network_view.c` | `store_downloads` / `network` | `shell_store_downloads_state_reset` | implemented (S119 shared persisted queue; actions shared via `downloads_ui.c`) |
| Login — Concentric Halo / Perspective Arc | — | — | — | — | alternate concepts, not implemented |

Unknown debug-screen names log `unknown debug screen override` and leave the initial screen
unchanged; existing tab aliases remain supported.

## Token and layout mapping

Stitch is a 1280×884 HTML/Tailwind design; the shell renders 1920×1080 using the OpenXMB
reference canvas `u = H / 720`. Never paste CSS pixels or Tailwind classes; translate through
`shell_tokens.h` / `shell_theme.h`:

| Stitch token | Shell token / helper |
|---|---|
| `backdrop-deep` `#06142E` | `XMB_BG_DEEP_R/G/B` |
| `backdrop-mid` `#0B2550` | `XMB_BG_MID_R/G/B` |
| `glass-pill` `#0D2448` | `XMB_GLASS_PILL_R/G/B` |
| `glow-cyan` `#38B6FF` | `XMB_GLOW_CYAN_R/G/B` |
| `focus-bracket` `#E6F2FF` | `XMB_FOCUS_R/G/B` |
| `dark-primary` `#90CFFF` | `XMB_PRIMARY_R/G/B` |
| `dark-on-surface` / `variant` | `XMB_ON_SURF_*` / `XMB_ON_SURF_VAR_*` |
| `dark-surface-container-*` | `XMB_SURF_LOW_*` / `XMB_SURF_CONT_*` / `XMB_SURF_HIGH_*` |
| `dark-outline` / `variant` | `XMB_OUTLINE_*` / `XMB_OUTLINE_VAR_*` |
| Space Grotesk display/headline | `render_draw_text_face(RENDER_FONT_DISPLAY[_SEMIBOLD], ...)` |
| Ubuntu body/label | `RENDER_FONT_BODY` / `RENDER_FONT_BODY_MEDIUM` |
| Space Mono mono | `RENDER_FONT_MONO` |
| CSS type sizes | `xmb_font_scale(design_px, u)` (e.g. title 34, body 17, meta 13, mono 11); S79 adds a <17px design boost and a per-user 100/110/120% text scale |
| `px-safe-x` / `px-safe-y` (48/32) | `XMB_SAFE_X * u` / `XMB_SAFE_Y * u` |
| `rounded-full` capsules | capsule fills and outlines are intentionally omitted around buttons/info bars; keep text/icon + focus colors (cards may keep outlines) |
| radii 12/16/24 | `12 * u`, `16 * u`, `24 * u` (`XMB_CARD_RADIUS` for cards) |
| glass panel | `render_draw_rect_rounded` + `render_draw_rect_rounded_lines` on `XMB_SURF_LOW`, or `ui_glass_panel` only in classic panels |
| top bar / nav / telemetry | `xmb_draw_topbar(s, u, selected_nav)` (no brand capsule); the selected nav item, user pill and Settings icon get a soft rectangular glow backfill (`xmb_draw_selection_backfill`: fixed cyan bloom + stacked fading rounded layers, no outline or solid fill) behind bright white bold text + `xmb_draw_text_glow_face()`; status items come from the unified `shell_bar_draw_status()` (Off hides Time/Wi-Fi/Battery/Profile/Hz everywhere) |
| footer hints | removed in P1-S4 (retired in S79/S80; no-op plumbing deleted); layouts use the bottom space |
| icons | `shell_icons_draw_icon` + `icon_registry` (SVG cache via `shell_svg`) |
| Stitch SVGs / logo | `assets/xmb/...` + `shell_svg_rasterize` (straight-alpha cached texture) |

Colors for themes/accents come from `shell_accent_rgb(SHELL_THEME_SLOT_...)` and
`shell_theme` palette descriptors; the fixed OpenXMB palette uses `XMB_*` tokens. S75 SDF
primitives are the preferred drawing API (`render_draw_rect_rounded*`,
`render_draw_circle*`, `render_draw_ring`, `render_draw_circle_sector`).

## Screen implementation checklist

1. **Design**: fetch Stitch screen via MCP (`list_projects` → `list_screens` → `get_screen` /
   `download_file`); record the label and note it in the map above.
2. **Name/routing**: add `SCREEN_<NAME>` to `include/shell.h`; declare
   `screen_<name>_enter/update/draw` (+ `busy`/`hud_owns` when needed); add all cases in
   `src/main.c` (`shell_switch_screen`, update switch, draw switch, `shell_perf_scene`); add
   `shell_switch_screen` enter case; add debug route in `shell_debug_screen_override`;
   preserve existing names/aliases.
3. **State**: add `struct shell_<name>_state` to `include/shell_screen_state.h` and a
   `shell_<name>_state_reset()` hook in `src/shell_screen_state.c` if the screen owns mutable
   state (no state needed for purely static screens).
4. **Render**: use `render_begin_frame(XMB_BG_DEEP_*)` + `xmb_draw_home_backdrop`/`xmb_draw_backdrop`
   + `xmb_draw_topbar`; keep all drawing in `render_*`/SDF helpers; no
   classic `ui_chrome`/`shell_background` calls on OpenXMB screens.
5. **Behavior**: controller-only, B always back to the logical parent, A select/confirm;
   destructive/power confirms require holding A (`shell_hold_confirm`) with a hold bar and cue;
   toasts use the shared `shell_toast_push()`; keep actions free of blocking I/O on the render
   thread.
6. **Wiring check**: run `tools/check-screen-wiring.sh` (also a ctest). It must pass clean and
   fail if any enum screen loses a prototype, definition, switch case, PERF scene, debug route
   or state reset.
7. **Docs/tests**: update `AGENTS.md`, this contract/gap register, and host tests/pure models
   when logic is added; add debug-screen name and PERF scene to the map.
8. **Verify**: host clean build + `ctest` (35 suites) + `tools/check-screen-wiring.sh` +
   `tools/check-test-flags.sh`; Buildroot `playos-shell-rebuild`;
   Ally hot-swap with debug-screen screenshot/OCR; restore debug files and physical controller.

## Copy-paste screen skeleton

```c
/* src/screen_NAME.c */
#include "shell.h"
#include "shell_tokens.h"
#include "xmb_ui.h"
#include "raylib.h"

void
screen_NAME_enter(struct playos_shell *s)
{
    (void)s;
}

void
screen_NAME_update(struct playos_shell *s)
{
    if (shell_input_button_pressed(s, PLAYOS_BUTTON_EAST)) {
        shell_switch_screen(s, SCREEN_HOME);
        return;
    }
}

bool
screen_NAME_hud_owns(const struct playos_shell *s)
{
    (void)s;
    return true;
}

void
screen_NAME_draw(struct playos_shell *s)
{
    float w = (float)s->output_width;
    float h = (float)s->output_height;
    float u = h / 720.0f;
    if (w <= 0.0f || h <= 0.0f)
        return;
    render_begin_frame(XMB_BG_DEEP_R, XMB_BG_DEEP_G, XMB_BG_DEEP_B, 1.0f);
    xmb_draw_home_backdrop(s, u);
    xmb_draw_topbar(s, u, -1);
    /* ... content using XMB_* tokens, xmb_font_scale and render_draw_* ... */
    /* no bottom hint row: screens use the reclaimed vertical space */
}
```

## Gap register (after Sprint 78)

- **Implemented with Stitch design**: Boot Splash, Login, Home, Game Library, Settings,
  Store (catalog), Network (Overview, Wi-Fi, and structured Downloads; Cloud & Remote are
  labelled Not available yet).
- **Store family (S119, no dedicated Stitch design)**: Store, Store Detail, Store Sources
  and Store Downloads follow the OpenXMB Store language; dev mock is gated on
  `PLAYOS_STORE_MOCK=1` + `/etc/playos/devd.enable`. Store rows and Store Detail render
  real catalog icons from the S121 device icon cache (`store_icon_model`, `store_icon_cache`,
  `store_ui_draw_icon`) with fallback cached Store icon → installed Library icon → Lucide
  `package`/`store` glyph; missing icons never block navigation or refresh.
- **Mapped/merged**: Media → `SCREEN_GALLERY` (screenshot gallery/albums; full Media design
  is future work); Wi-Fi, Downloads, Cloud & Remote → `SCREEN_NETWORK` tabs (Cloud/Remote
  show the shared Not available yet presentation).
- **Future only (no dead screens added)**: full Media library, Media search, Profile editing,
  Library sort options and the two remaining alternate Login concepts; Cloud & Remote backend
  is pending. Add navigation and backends together in a later sprint rather than creating
  non-navigable surfaces.
- **Shell-only utility screens** (no Stitch design): Game Detail, System & Power, About,
  Date & Time, Recovery, Installer; they remain in the classic panel family with shared
  tokens until dedicated Stitch designs exist.

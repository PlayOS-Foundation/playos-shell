# Third-party notices — playos-shell

`playos-shell` is MIT-licensed PlayOS code (see `LICENSE`). The following
third-party components and assets are bundled/vendored and remain under their
own licenses; the root MIT license does not apply to them.

## Vendored libraries (`external/`)

- **raylib 6.0** (`external/raylib/`) — zlib/libpng license, `external/raylib/LICENSE`
  (Copyright (c) 2013-2026 Ramon Santamaria and contributors). Includes vendored
  sub-components (e.g. rlgl, stb, jar_mod/jar_xm, glad) carrying their own
  license headers/files; see the files in `external/raylib/`.
- **LVGL** (`external/lvgl/`) — MIT license, `external/lvgl/LICENCE.txt`; bundled
  sub-libraries and font assets under `external/lvgl/` keep their own license
  files (`src/libs/*`, `scripts/built_in_font/font_license/*`).
- **PlutoVG** (`external/plutovg/`) — MIT license, `external/plutovg/LICENSE`;
  bundled FreeType fragments carry the FTL (`external/plutovg/source/FTL.TXT`).
- **PlutoSVG** (`external/plutosvg/`) — MIT license, `external/plutosvg/LICENSE`.
- `CMakeLists.txt` installs these license files to
  `/usr/share/playos-shell/assets/licenses/`.

## Icons and fonts (`assets/`)

- **Lucide / Feather icons** (`assets/xmb/icons/lucide/`, `assets/media_bar/icons/`)
  — ISC license (Lucide) and MIT (Feather-derived icons); see
  `assets/xmb/icons/lucide/LICENSE` and `assets/media_bar/icons/LICENSE`.
- **PlayOS XMB icons** (`assets/xmb/icons/`) — original artwork, MIT; see
  `assets/xmb/icons/LICENSE`.
- **Fonts**: IBM Plex Sans/Mono (OFL), Inter (OFL), Silkscreen (OFL), Space
  Grotesk (OFL), Space Mono (OFL), Ubuntu (Ubuntu Font License) — license files
  `assets/fonts/LICENSE-*.txt`; `assets/Silkscreen-Bold.ttf` and
  `assets/Silkscreen-Regular.ttf` are covered by `assets/fonts/LICENSE-Silkscreen.txt`.
- **Placeholder library covers** (`assets/xmb/library/*.png`) — original
  PlayOS-generated artwork, MIT; see `assets/xmb/library/LICENSE` and
  `assets/xmb/library/README.md`. No commercial game cover art is bundled.

## Brand assets (not third-party, not MIT-licensed)

- The PlayOS name, wordmark, play-button mark and boot logo
  (`assets/xmb/boot/playos-logo.svg`) are reserved brand assets under the PlayOS
  brand/trademark policy (`TRADEMARKS.md` in `playos-foundation`). The MIT
  license for the repository does not grant trademark/brand rights; see
  `playos-spec/src/licensing.md`.

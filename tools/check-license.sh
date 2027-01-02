#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-license.sh — verify this repository's license files and SPDX headers (Sprint 154).
set -euo pipefail
cd "$(dirname "$0")/.."
fail=0
err() { echo "license-check: $*" >&2; fail=1; }

[ -f LICENSE ] || err "missing LICENSE"
[ -f NOTICE ] || err "missing NOTICE"
[ "$(grep -c 'Permission is hereby granted, free of charge' LICENSE || true)" -gt 0 ] || err "LICENSE is not MIT"
[ -f THIRD_PARTY_NOTICES.md ] || err "missing THIRD_PARTY_NOTICES.md"

# ── Asset licences and attribution (P3-S3) ─────────────────────────────
asset_file() { [ -s "$1" ] || err "missing asset license/doc: $1"; }
asset_text() { grep -qi -- "$2" "$1" 2>/dev/null || err "$1 does not mention $2"; }

asset_file assets/xmb/library/LICENSE
asset_text assets/xmb/library/LICENSE "MIT License"
asset_file assets/xmb/library/README.md
asset_file assets/xmb/icons/LICENSE
asset_text assets/xmb/icons/LICENSE "MIT License"
asset_file assets/xmb/icons/README
asset_file assets/xmb/icons/lucide/LICENSE
asset_text assets/xmb/icons/lucide/LICENSE "ISC License"
asset_file assets/media_bar/icons/LICENSE
asset_text assets/media_bar/icons/LICENSE "ISC License"

font_license() {
    case "$(basename "$1")" in
        Inter-*) echo "LICENSE-Inter.txt" ;;
        Ubuntu-*) echo "LICENSE-Ubuntu.txt" ;;
        IBMPlex*|PlayOSSans-*|PlayOSMono-*) echo "LICENSE-IBMPlex.txt" ;;
        SpaceGrotesk-*) echo "LICENSE-SpaceGrotesk.txt" ;;
        SpaceMono-*) echo "LICENSE-SpaceMono.txt" ;;
        Silkscreen-*) echo "LICENSE-Silkscreen.txt" ;;
        *) return 1 ;;
    esac
}

font_count=0
shopt -s nullglob
for f in assets/fonts/*.ttf assets/Silkscreen-*.ttf; do
    font_count=$((font_count + 1))
    lic="$(font_license "$f" || true)"
    if [ -z "$lic" ]; then
        err "no font licence mapping: $f"
    else
        asset_file "assets/fonts/$lic"
    fi
done
shopt -u nullglob
[ "$font_count" -gt 0 ] || err "no shipped fonts found"

for legacy in assets/bg-concept.png assets/PressStart2P-Regular.ttf \
              assets/VT323-Regular.ttf assets/fonts/PressStart2P-Regular.ttf \
              assets/fonts/VT323-Regular.ttf; do
    [ ! -e "$legacy" ] || err "legacy asset must stay removed: $legacy"
done

exts='\.c$|\.h$|\.go$|\.py$|\.sh$|\.cpp$|\.hpp$|\.js$|\.mjs$|\.css$|\.html$'
exclude='^external/'
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    list="$(git ls-files)"
else
    list="$(find . -type f | sed 's|^\./||')"
fi
while IFS= read -r f; do
    [ -n "$f" ] || continue
    printf '%s\n' "$f" | grep -Eq "$exts" || continue
    if [ -n "$exclude" ] && printf '%s\n' "$f" | grep -Eq "$exclude"; then continue; fi
    [ -f "$f" ] || continue
    if ! grep -q 'SPDX-License-Identifier' "$f"; then
        err "missing SPDX header: $f"
        continue
    fi
    grep -q 'SPDX-License-Identifier: MIT' "$f" || err "expected SPDX MIT: $f"
done <<< "$list"

if [ "$fail" -ne 0 ]; then
    echo "license-check: FAILED" >&2
    exit 1
fi
echo "license-check: OK"

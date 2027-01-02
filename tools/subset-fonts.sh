#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# subset-fonts.sh — deterministic subset TTFs for the shipped UI fonts (P3-S3).
#
# Usage: tools/subset-fonts.sh --check | --update
# Requires fonttools==4.46.0 (python3 -m fontTools.subset).
#
# Full upstream TTFs live in tools/fonts/full/ (never installed); the subset
# output is what ships under assets/ (layout features dropped; hinting tables
# and glyph instructions retained so rendering matches the upstream fonts).
# Renamed families follow the licence
# terms: LICENSE-IBMPlex.txt declares Reserved Font Name "Plex" (OFL clause 3)
# and the Ubuntu Font Licence 1.0 condition 2(c) requires "derivative X".
set -euo pipefail
cd "$(dirname "$0")/.."

if [ $# -ne 1 ]; then
    echo "usage: tools/subset-fonts.sh --check|--update" >&2
    exit 2
fi
mode="$1"
case "$mode" in
    --check|--update) ;;
    *) echo "usage: tools/subset-fonts.sh --check|--update" >&2; exit 2 ;;
esac

python3 - "$mode" <<'PY'
import os
import subprocess
import sys
import tempfile
from pathlib import Path

try:
    import fontTools
except ImportError as exc:
    raise SystemExit(f"subset-fonts: fonttools missing ({exc}); "
                     f"install fonttools==4.46.0")
from fontTools.ttLib import TTFont

REQUIRED = "4.46.0"
if fontTools.version != REQUIRED:
    raise SystemExit(f"subset-fonts: fonttools {fontTools.version} != pinned "
                     f"{REQUIRED}")

MODE = sys.argv[1]
FULL = Path("tools/fonts/full")
UNICODES = Path("tools/font-codepoints.txt")

# (source under tools/fonts/full, shipped path, naming)
# naming is None (keep upstream names/files) or
# (family, subfamily, full name, PostScript name).
JOBS = [
    ("Inter-Regular.ttf", "assets/fonts/Inter-Regular.ttf", None),
    ("Inter-SemiBold.ttf", "assets/fonts/Inter-SemiBold.ttf", None),
    ("SpaceGrotesk-Bold.ttf", "assets/fonts/SpaceGrotesk-Bold.ttf", None),
    ("SpaceGrotesk-SemiBold.ttf", "assets/fonts/SpaceGrotesk-SemiBold.ttf", None),
    ("SpaceMono-Regular.ttf", "assets/fonts/SpaceMono-Regular.ttf", None),
    ("Silkscreen-Regular.ttf", "assets/Silkscreen-Regular.ttf", None),
    ("Silkscreen-Bold.ttf", "assets/Silkscreen-Bold.ttf", None),
    ("IBMPlexSans-Regular.ttf", "assets/fonts/PlayOSSans-Regular.ttf",
     ("PlayOS Sans", "Regular", "PlayOS Sans", "PlayOSSans-Regular")),
    ("IBMPlexSans-Medium.ttf", "assets/fonts/PlayOSSans-Medium.ttf",
     ("PlayOS Sans", "Medium", "PlayOS Sans Medium", "PlayOSSans-Medium")),
    ("IBMPlexSans-SemiBold.ttf", "assets/fonts/PlayOSSans-SemiBold.ttf",
     ("PlayOS Sans", "SemiBold", "PlayOS Sans SemiBold", "PlayOSSans-SemiBold")),
    ("IBMPlexMono-Regular.ttf", "assets/fonts/PlayOSMono-Regular.ttf",
     ("PlayOS Mono", "Regular", "PlayOS Mono", "PlayOSMono-Regular")),
    ("Ubuntu-Regular.ttf", "assets/fonts/Ubuntu-derivative-PlayOS-Regular.ttf",
     ("Ubuntu derivative PlayOS", "Regular", "Ubuntu derivative PlayOS",
      "UbuntuDerivativePlayOS-Regular")),
    ("Ubuntu-Medium.ttf", "assets/fonts/Ubuntu-derivative-PlayOS-Medium.ttf",
     ("Ubuntu derivative PlayOS", "Medium", "Ubuntu derivative PlayOS Medium",
      "UbuntuDerivativePlayOS-Medium")),
]


def fail(msg):
    print(f"subset-fonts: {msg}", file=sys.stderr)
    raise SystemExit(1)


def rename_font(path, family, subfamily, full_name, ps_name):
    tt = TTFont(str(path), recalcTimestamp=False)
    name = tt["name"]
    version = name.getDebugName(5) or "Version 1.0"
    for name_id in (1, 2, 3, 4, 6, 16, 17):
        name.removeNames(nameID=name_id)
    values = {
        1: family,
        2: subfamily,
        3: f"{version};{ps_name}",
        4: full_name,
        6: ps_name,
        16: family,
        17: subfamily,
    }
    for name_id, value in values.items():
        for platform_id, encoding_id, lang_id in ((3, 1, 0x409), (1, 0, 0)):
            name.setName(value, name_id, platform_id, encoding_id, lang_id)
    tt.save(str(path))


def render(src, dst, naming):
    cmd = [
        sys.executable, "-m", "fontTools.subset", str(src),
        f"--unicodes-file={UNICODES}",
        "--layout-features=",
        f"--output-file={dst}",
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        fail(f"pyftsubset failed for {src}: {res.stderr.strip()}")
    if naming is not None:
        rename_font(dst, *naming)


if not UNICODES.is_file():
    fail(f"missing codepoint list {UNICODES}")

for src_name, _, _ in JOBS:
    if not (FULL / src_name).is_file():
        fail(f"missing source font {FULL / src_name}")

expected = {Path(dst) for _, dst, _ in JOBS}
actual = set(Path("assets/fonts").glob("*.ttf")) | set(Path("assets").glob("Silkscreen-*.ttf"))
extra = sorted(actual - expected)
if extra:
    fail("unexpected shipped TTF(s): " + ", ".join(str(p) for p in extra))

if MODE == "--update":
    with tempfile.TemporaryDirectory(prefix="playos-subset-") as td:
        tmp = Path(td)
        total_before = total_after = 0
        for src_name, dst_rel, naming in JOBS:
            src = FULL / src_name
            out = tmp / f"{src_name}.subset"
            render(src, out, naming)
            dst = Path(dst_rel)
            dst.parent.mkdir(parents=True, exist_ok=True)
            os.replace(out, dst)
            total_before += src.stat().st_size
            total_after += dst.stat().st_size
            print(f"  {dst_rel}: {src.stat().st_size} -> {dst.stat().st_size} bytes")
    print(f"subset-fonts: updated {len(JOBS)} faces, "
          f"{total_before} -> {total_after} bytes")
else:
    bad = []
    with tempfile.TemporaryDirectory(prefix="playos-subset-") as td:
        tmp = Path(td)
        for src_name, dst_rel, naming in JOBS:
            out = tmp / f"{src_name}.subset"
            render(FULL / src_name, out, naming)
            dst = Path(dst_rel)
            if not dst.is_file():
                bad.append(f"missing {dst_rel}")
            elif dst.read_bytes() != out.read_bytes():
                bad.append(f"out of date {dst_rel}")
    if bad:
        for line in bad:
            print(f"subset-fonts: {line}", file=sys.stderr)
        fail("run tools/subset-fonts.sh --update")
    print(f"subset-fonts: OK ({len(JOBS)} subset faces match sources)")
PY

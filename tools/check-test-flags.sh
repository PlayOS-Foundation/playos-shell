#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-test-flags.sh — assert every host test target is built with -UNDEBUG.
#
# Reads compile_commands.json (configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)
# and verifies each executable test_* target compiles with -UNDEBUG, so
# Release's -DNDEBUG cannot silently turn assert() into a no-op. The
# screen_wiring ctest is a bash script and has no compile target.
#
# Usage: tools/check-test-flags.sh [path/to/compile_commands.json]

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
JSON="${1:-$ROOT/build/compile_commands.json}"

if [ ! -f "$JSON" ]; then
    echo "check-test-flags: missing $JSON" >&2
    echo "check-test-flags: configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON" >&2
    exit 1
fi

python3 - "$JSON" <<'PY'
import json
import re
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as f:
    entries = json.load(f)

targets = {}
for entry in entries:
    args = entry.get("arguments")
    cmd = " ".join(args) if args is not None else entry.get("command", "")
    m = re.search(r"CMakeFiles/(test_[A-Za-z0-9_]+)\.dir/", cmd)
    if not m:
        continue
    targets.setdefault(m.group(1), []).append(cmd)

if not targets:
    print("check-test-flags: no test_* targets found in " + path, file=sys.stderr)
    sys.exit(1)

missing = []
for target in sorted(targets):
    for cmd in targets[target]:
        if not re.search(r"(^|\s)-UNDEBUG(\s|$)", cmd):
            missing.append(target)
            break

if missing:
    print("check-test-flags: targets without -UNDEBUG: " + ", ".join(missing),
          file=sys.stderr)
    sys.exit(1)

print(f"check-test-flags: OK ({len(targets)} executable test targets with -UNDEBUG)")
PY

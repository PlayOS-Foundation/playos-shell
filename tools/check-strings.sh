#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# check-strings.sh — localization seam coverage guard (P3-S5).
#
# Audited modules/screens must pass user-visible text through shell_str().
# Files that still contain literals are recorded in tools/check-strings.allowlist.
set -euo pipefail
cd "$(dirname "$0")/.."

python3 - <<'PY'
import re
import sys
from pathlib import Path

AUDITED = [
    "src/downloads_ui.c",
    "src/installer_model.c",
    "src/main.c",
    "src/render_util.c",
    "src/screen_about.c",
    "src/screen_account.c",
    "src/screen_account_register.c",
    "src/screen_developer.c",
    "src/screen_gallery.c",
    "src/screen_game_detail.c",
    "src/screen_home.c",
    "src/screen_installer.c",
    "src/screen_leaderboard.c",
    "src/screen_library.c",
    "src/screen_library_view.c",
    "src/screen_media.c",
    "src/screen_network_view.c",
    "src/screen_profile.c",
    "src/screen_recovery.c",
    "src/screen_settings.c",
    "src/screen_splash.c",
    "src/screen_storage.c",
    "src/screen_store.c",
    "src/screen_store_detail.c",
    "src/screen_store_downloads.c",
    "src/screen_store_sources.c",
    "src/screen_system.c",
    "src/screen_system_view.c",
    "src/screen_time.c",
    "src/screen_trophies.c",
    "src/screen_users.c",
    "src/shell_bar.c",
    "src/shell_fonts.c",
    "src/shell_probes.c",
    "src/storage_model.c",
    "src/store_runtime.c",
    "src/store_ui.c",
    "src/system_model.c",
    "src/ui_chrome.c",
    "src/xmb_ui.c",
]
CALL_RE = re.compile(
    r"\b(?:render_draw_text\w*|ui_header_draw|shell_toast_push|"
    r"shell_set_toast|ui_unavailable_toast|store_ui_hints|about_row|"
    r"storage_row)\s*\(")

allowlist = set()
allow_path = Path("tools/check-strings.allowlist")
if allow_path.is_file():
    for raw in allow_path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if line and not line.startswith("#"):
            allowlist.add(line)

failures = []


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def call_args(text, open_idx):
    """Return the argument text inside a balanced (...) call."""
    depth = 0
    i = open_idx
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == '"':
                    break
                i += 1
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[open_idx + 1:i]
        i += 1
    return text[open_idx + 1:]


for path in sorted(Path("src").glob("*.c")):
    key = str(path)
    text = path.read_text(encoding="utf-8")
    if not CALL_RE.search(text):
        continue
    if key in AUDITED:
        stripped = strip_comments(text)
        for match in CALL_RE.finditer(stripped):
            open_idx = match.end() - 1
            args = call_args(stripped, open_idx)
            if '"' in args:
                line_no = stripped[:match.start()].count("\n") + 1
                failures.append(
                    f"{key}:{line_no}: literal user text (use shell_str())")
        if "shell_str(" not in text:
            failures.append(f"{key}: audited file does not call shell_str()")
    elif key not in allowlist:
        failures.append(
            f"{key}: has UI text calls but is neither audited nor allowlisted")

for entry in sorted(allowlist):
    if not Path(entry).is_file():
        failures.append(f"allowlist entry missing: {entry}")

if failures:
    for line in failures:
        print(f"check-strings: {line}", file=sys.stderr)
    sys.exit(1)
print(f"check-strings: OK ({len(AUDITED)} audited, "
      f"{len(allowlist)} allowlisted)")
PY

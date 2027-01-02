#!/usr/bin/env python3
"""Device-side OSK text-entry flows for the ROG Ally (P4-S5).

Drives the overlay's LVGL on-screen keyboard through the dev companion's
virtual gamepad (`playos-dev input`/`seq`, uinput) for the OSK flows that
headless `--no-overlay` sessions cannot reach: Users add, Users rename,
Library search and Store source add (first two OSK fields + cancel).

The flows require the latched OSK keypad input from refdistro `0182474`
(each gamepad press is queued and delivered to LVGL as PRESSED+RELEASED, so
a short tap is never lost between LVGL's 33 ms keypad polls).

Usage (device online, playos-dev CLI available):
  python3 tools/device-osk-flows.py --host 192.168.0.115 --flow users-add
  python3 tools/device-osk-flows.py --host 192.168.0.115 --flow library-search
  python3 tools/device-osk-flows.py --host 192.168.0.115 --flow store-source-add
  python3 tools/device-osk-flows.py --host 192.168.0.115 --flow users-rename \
      --profile-index 3 --old-name evgena --new-name eva

Screenshots land in --out (default ./device-osk-artifacts). The Users add
flow stops at the colour picker and cancels so no profile is created; the
rename flow renames back to --old-name; Store source add cancels before any
source is written. Standard library only; preconditions: profiles exist
(default active) and `input.basic` is supported.
"""

# SPDX-License-Identifier: MIT

import argparse
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

KEYMAP_LOWER = {
    'q': 1, 'w': 2, 'e': 3, 'r': 4, 't': 5, 'y': 6, 'u': 7, 'i': 8,
    'o': 9, 'p': 10, 'a': 13, 's': 14, 'd': 15, 'f': 16, 'g': 17,
    'h': 18, 'j': 19, 'k': 20, 'l': 21, 'z': 25, 'x': 26, 'c': 27,
    'v': 28, 'b': 29, 'n': 30, 'm': 31, '.': 32, ',': 33, ':': 34,
    '_': 23, '-': 24, ' ': 37,
}
OK_INDEX = 39
KEY_COUNT = 40


class FlowError(Exception):
    pass


class Device:
    def __init__(self, host, playos_dev, out_dir):
        self.host = host
        self.cli = [sys.executable, str(playos_dev), "--host", host, "--json"]
        self.out_dir = Path(out_dir)
        self.out_dir.mkdir(parents=True, exist_ok=True)
        self.seq_file = Path(tempfile.mkstemp(prefix="osk-seq-", suffix=".json")[1])

    def request(self, args):
        res = subprocess.run(self.cli + args, capture_output=True, text=True)
        if res.returncode != 0:
            raise FlowError(f"playos-dev {' '.join(args)} failed: {res.stderr[-300:]}")
        try:
            return json.loads(res.stdout)
        except ValueError:
            return {}

    def seq(self, steps, settle_ms=0):
        self.seq_file.write_text(json.dumps({"steps": steps}))
        self.request(["seq", str(self.seq_file)])
        if settle_ms:
            time.sleep(settle_ms / 1000.0)

    def shot(self, name):
        path = self.out_dir / f"{name}.png"
        try:
            path.unlink()
        except OSError:
            pass
        self.request(["shot", "--out", str(path)])
        if not path.is_file():
            raise FlowError(f"screenshot missing: {path}")
        return path

    def attach_and_reset_shell(self):
        self.request(["input", "attach"])
        self.request(["restart", "shell"])
        time.sleep(2.0)
        self.restart_overlay()

    def restart_overlay(self):
        self.request(["restart", "overlay"])
        time.sleep(1.2)


def tap(code, n=1, gap=120, hold=70):
    steps = []
    for _ in range(n):
        steps += [{"code": code, "hold_ms": hold}, {"op": "wait", "ms": gap}]
    return steps


def move_to(sel, target):
    """Moves the keyboard focus from sel (None=NONE) to target index."""
    if sel is None:
        if target + 1 <= KEY_COUNT - target:
            return tap("DPAD_RIGHT", target + 1, gap=100), target
        return tap("DPAD_LEFT", KEY_COUNT - target, gap=100), target
    if target >= sel:
        return tap("DPAD_RIGHT", target - sel, gap=100), target
    return tap("DPAD_LEFT", sel - target, gap=100), target


def type_text(dev, text, sel=None):
    steps = []
    for ch in text:
        if ch not in KEYMAP_LOWER:
            raise FlowError(f"unsupported OSK character: {ch!r}")
        mv, sel = move_to(sel, KEYMAP_LOWER[ch])
        steps += mv + tap("SOUTH", 1, gap=140)
    if not steps:
        return
    dev.seq(steps)


def commit(dev, sel):
    mv, sel = move_to(sel, OK_INDEX)
    dev.seq(mv + tap("SOUTH", 1, gap=200))
    return sel


def flow_users_add(dev, args):
    """Picker -> Add User -> type name -> colour screen -> cancel."""
    dev.attach_and_reset_shell()
    # Active profile is tile 1; Add User is the last tile (profiles + 1).
    dev.seq(tap("DPAD_RIGHT", args.profiles) + tap("SOUTH", 1), settle_ms=1000)
    type_text(dev, args.name, sel=None)
    commit(dev, KEYMAP_LOWER[args.name[-1]])
    time.sleep(0.7)
    shot = dev.shot("users-add-colour")
    dev.seq(tap("EAST", 1), settle_ms=600)  # cancel colour -> no profile created
    dev.shot("users-add-cancelled")
    return {"typed": args.name, "colour_screenshot": str(shot)}


def flow_users_rename(dev, args):
    dev.attach_and_reset_shell()
    # Active default is tile 1; move right to the target profile tile.
    dev.seq(tap("DPAD_RIGHT", args.profile_index - 1) + tap("NORTH", 1) +
            tap("SOUTH", 1), settle_ms=1000)
    type_text(dev, args.new_name, sel=None)
    commit(dev, KEYMAP_LOWER[args.new_name[-1]])
    time.sleep(0.8)
    dev.shot("users-rename-new")
    dev.restart_overlay()
    dev.seq(tap("NORTH", 1) + tap("SOUTH", 1), settle_ms=1000)
    type_text(dev, args.old_name, sel=None)
    commit(dev, KEYMAP_LOWER[args.old_name[-1]])
    time.sleep(0.8)
    dev.shot("users-rename-restored")
    return {"renamed_to": args.new_name, "restored_to": args.old_name}


def flow_library_search(dev, args):
    dev.attach_and_reset_shell()
    dev.seq(tap("SOUTH", 1), settle_ms=1200)  # sign in active default -> Home
    dev.restart_overlay()
    dev.seq(tap("SELECT", 1), settle_ms=1000)  # Home search -> OSK
    type_text(dev, args.query, sel=None)
    time.sleep(0.3)
    dev.shot("library-search-typed")
    commit(dev, KEYMAP_LOWER[args.query[-1]])
    time.sleep(0.8)
    dev.shot("library-search-result")
    return {"query": args.query}


def flow_store_source_add(dev, args):
    dev.attach_and_reset_shell()
    dev.seq(tap("SOUTH", 1), settle_ms=1200)       # sign in default -> Home
    dev.restart_overlay()
    dev.seq(tap("SOUTH", 1), settle_ms=900)        # Home tile 0 -> Store
    dev.seq(tap("NORTH", 1), settle_ms=900)        # Y -> Store Sources
    dev.seq(tap("WEST", 1), settle_ms=1000)        # X -> add store OSK field 0
    type_text(dev, args.store_id, sel=None)
    sel = commit(dev, KEYMAP_LOWER[args.store_id[-1]])
    time.sleep(0.8)
    dev.shot("store-field-name")
    type_text(dev, args.store_name, sel=sel)
    sel = commit(dev, KEYMAP_LOWER[args.store_name[-1]])
    time.sleep(0.8)
    dev.shot("store-field-url")
    dev.seq(tap("EAST", 1), settle_ms=700)          # cancel remaining fields
    dev.shot("store-cancelled")
    return {"store_id": args.store_id, "store_name": args.store_name}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", required=True, help="Ally IP / devd target")
    parser.add_argument("--playos-dev", default=str(
        Path(__file__).resolve().parent.parent.parent /
        "playos-tools/tools/playos-dev/playos_dev.py"))
    parser.add_argument("--out", default="device-osk-artifacts")
    parser.add_argument("--flow", required=True,
                        choices=["users-add", "users-rename", "library-search",
                                 "store-source-add"])
    parser.add_argument("--profiles", type=int, default=4,
                        help="users-add: number of local profiles before Add User")
    parser.add_argument("--name", default="ada", help="users-add: name to type")
    parser.add_argument("--profile-index", type=int, default=3,
                        help="users-rename: picker tile index (Guest=0)")
    parser.add_argument("--old-name", default="evgena")
    parser.add_argument("--new-name", default="eva")
    parser.add_argument("--query", default="zzz", help="library-search query")
    parser.add_argument("--store-id", default="zz")
    parser.add_argument("--store-name", default="z")
    args = parser.parse_args(argv)
    dev = Device(args.host, args.playos_dev, args.out)
    try:
        if args.flow == "users-add":
            out = flow_users_add(dev, args)
        elif args.flow == "users-rename":
            out = flow_users_rename(dev, args)
        elif args.flow == "library-search":
            out = flow_library_search(dev, args)
        else:
            out = flow_store_source_add(dev, args)
        print(f"PASS {args.flow}: {json.dumps(out)}")
        return 0
    except FlowError as exc:
        print(f"FAIL {args.flow}: {exc}", file=sys.stderr)
        return 1
    finally:
        try:
            dev.seq_file.unlink()
        except OSError:
            pass


if __name__ == "__main__":
    raise SystemExit(main())

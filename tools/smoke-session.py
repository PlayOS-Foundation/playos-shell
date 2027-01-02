#!/usr/bin/env python3
"""Headless shell smoke harness (P3-S2; resume-sim P3-S4; extended P4-S1; input P4-S4).

Boots the real shell via the S135 desktop-hosted session under headless
Weston, captures a screen matrix through `playos session --screenshot`, and
validates the PNGs + logs. P4-S1 adds --extended presets, reduce-motion
seeding, and a --game lifecycle flow (launch -> TerminateGame -> SIGUSR1
screenshot). P4-S4 adds --input-script (dev-only PLAYOS_DEBUG_INPUT_SCRIPT),
--seed-screenshot and --seed-game fixtures for scripted navigation flows.
Standard library only; no device dependency.
"""

# SPDX-License-Identifier: MIT

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from session_harness import (  # noqa: E402
    DEFAULT_SIZE,
    HarnessError,
    Parked,
    Weston,
    _parse_cli_json,
    _pid_alive,
    _read_text,
    _tail,
    _terminate_group,
    parse_size,
    prepare_session,
    send_control_json,
    session_pids,
)

SmokeFailure = HarnessError

SCHEMA = "playos-shell-smoke-v1"
DEFAULT_TIMEOUT = 20.0
MIN_PNG_BYTES = 4096

# (capture name, PLAYOS_DEBUG_SCREEN value or None for a normal launch).
DEFAULT_MATRIX = [
    ("splash", None),
    ("users", "users"),
    ("home", "home"),
    ("library", "library"),
    ("settings", "settings"),
    ("store", "store"),
    ("network", "network"),
    ("system", "system"),
    ("about", "about"),
    ("storage", "storage"),
]

# Extended-screen pairs that legitimately render the same frame in a fresh
# session (alias login == users picker; empty-library search == no-match).
ALLOWED_DUPLICATES = {
    frozenset(("login", "users")),
    frozenset(("games_search", "games_nomatch")),
}

# P4-S1 extended captures (stateful presets + canonical debug screens).
EXTRA_MATRIX = [
    ("appearance", "appearance"),
    ("display", "display"),
    ("audio", "audio"),
    ("power", "power"),
    ("input", "input"),
    ("bluetooth", "bluetooth"),
    ("gallery", "gallery"),
    ("time", "time"),
    ("profile", "profile"),
    ("media", "media"),
    ("store-detail", "store-detail"),
    ("store-downloads", "store-downloads"),
    ("installer_confirm", "installer_confirm"),
    ("recovery_logs", "recovery_logs"),
    ("recovery_confirm", "recovery_confirm"),
    ("trophies", "trophies"),
    ("leaderboard", "leaderboard"),
    ("account", "account"),
    ("account_register", "account_register"),
    ("developer", "developer"),
    ("games_search", "games_search"),
    ("games_nomatch", "games_nomatch"),
    ("detail", "detail"),
    ("login", "login"),
    ("downloads", "downloads"),
]


def validate_png(path, width, height):
    """Validate PNG structure/dimensions and a non-blank byte heuristic."""
    p = Path(path)
    if not p.is_file():
        raise SmokeFailure("screenshot file was not created")
    try:
        data = p.read_bytes()
    except OSError as exc:
        raise SmokeFailure(f"cannot read screenshot: {exc}")
    if len(data) < MIN_PNG_BYTES:
        raise SmokeFailure(f"PNG too small ({len(data)} < {MIN_PNG_BYTES} bytes)")
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SmokeFailure("invalid PNG signature")

    pos = 8
    ihdr = None
    idat = []
    saw_iend = False
    while pos + 12 <= len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        end = pos + 8 + length
        if end + 4 > len(data):
            raise SmokeFailure("truncated PNG chunk")
        payload = data[pos + 8:end]
        stored_crc = struct.unpack(">I", data[end:end + 4])[0]
        calc_crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        if stored_crc != calc_crc:
            raise SmokeFailure(f"PNG chunk CRC mismatch ({ctype!r})")
        if ctype == b"IHDR":
            if length != 13 or ihdr is not None:
                raise SmokeFailure("invalid IHDR chunk")
            (ihdr_w, ihdr_h, depth, color, comp, filt,
             interlace) = struct.unpack(">IIBBBBB", payload)
            ihdr = {
                "width": ihdr_w,
                "height": ihdr_h,
                "bit_depth": depth,
                "color_type": color,
                "interlace": interlace,
            }
            if comp != 0 or filt != 0 or interlace != 0:
                raise SmokeFailure("unsupported PNG compression/filter/interlace")
            if depth != 8 or color not in (2, 6):
                raise SmokeFailure("unsupported PNG bit depth/color type")
        elif ctype == b"IDAT":
            idat.append(payload)
        elif ctype == b"IEND":
            saw_iend = True
            break
        pos = end + 4

    if ihdr is None or not idat or not saw_iend:
        raise SmokeFailure("PNG missing IHDR/IDAT/IEND")
    if ihdr["width"] != width or ihdr["height"] != height:
        raise SmokeFailure(
            f"PNG dimensions {ihdr['width']}x{ihdr['height']} != expected {width}x{height}")
    channels = 3 if ihdr["color_type"] == 2 else 4
    try:
        raw = zlib.decompress(b"".join(idat))
    except zlib.error as exc:
        raise SmokeFailure(f"PNG IDAT inflate failed: {exc}")
    expected = height * (1 + width * channels)
    if len(raw) != expected:
        raise SmokeFailure(f"PNG inflated length {len(raw)} != expected {expected}")
    distinct = len(set(raw))
    if distinct < 16:
        raise SmokeFailure(f"PNG looks blank (only {distinct} distinct bytes)")
    return {
        "width": ihdr["width"],
        "height": ihdr["height"],
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "distinct_bytes": distinct,
    }


def _copy_logs(root, out_dir, name):
    log_dir = Path(root) / "data" / "log"
    dst = out_dir / "logs" / name
    dst.mkdir(parents=True, exist_ok=True)
    copied = {}
    for leaf in ("session.log", "compositor.log", "shell.log"):
        src = log_dir / leaf
        if src.is_file():
            try:
                shutil.copy2(str(src), str(dst / leaf))
                copied[leaf] = str((dst / leaf).relative_to(out_dir))
            except OSError:
                pass
    return copied


def _png_chunk(ctype, payload):
    return (struct.pack(">I", len(payload)) + ctype + payload +
            struct.pack(">I", zlib.crc32(ctype + payload) & 0xFFFFFFFF))


def _write_fixture_png(path, width=8, height=8):
    """Write a tiny valid RGB PNG fixture (gallery delete-confirm seed)."""
    rows = []
    for y in range(height):
        row = bytearray([0])
        for x in range(width):
            row.extend(((x * 31 + y * 17) & 0xFF,
                        (x * 13 + y * 53) & 0xFF,
                        (x * 7 + y * 29) & 0xFF))
        rows.append(bytes(row))
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    data = (b"\x89PNG\r\n\x1a\n" +
            _png_chunk(b"IHDR", ihdr) +
            _png_chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) +
            _png_chunk(b"IEND", b""))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def _seed_fixtures(root, args):
    """P4-S4: seed gallery/game fixtures in the isolated session root."""
    if getattr(args, "seed_screenshot", False):
        _write_fixture_png(
            Path(root) / "data" / "profiles" / "default" / "screenshots" /
            "playos-1700000000.000.png")
    if getattr(args, "seed_game", False):
        gdir = Path(root) / "data" / "games" / "smoke-fixture"
        (gdir / "bin").mkdir(parents=True, exist_ok=True)
        exe = gdir / "bin" / "game"
        exe.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        exe.chmod(0o755)
        manifest = {
            "id": "smoke-fixture",
            "name": "Smoke Fixture",
            "version": "1.0.0",
            "executable": "bin/game",
            "api_version": 1,
            "graphics": "raylib",
            "architecture": platform.machine(),
            "controllers": ["gamepad"],
            "network": False,
            "description": "Headless navigation fixture (P4-S4)",
        }
        (gdir / "manifest.json").write_text(
            json.dumps(manifest), encoding="utf-8")


def _seed_settings(root, args):
    """Seed the isolated default profile settings before the session starts."""
    seed = getattr(args, "seed_settings", None)
    reduce_motion = bool(getattr(args, "reduce_motion", False))
    if not seed and not reduce_motion:
        return
    path = Path(root) / "data" / "profiles" / "default" / "settings" / "settings.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    if seed:
        text = Path(seed).read_text(encoding="utf-8")
        json.loads(text)
        path.write_text(text, encoding="utf-8")
    else:
        path.write_text(json.dumps({
            "v": 1,
            "reduce_motion": True,
            "waves_stars": False,
        }), encoding="utf-8")


def _check_expectations(args, shell_log, compositor_log):
    for text in getattr(args, "expect_log", None) or []:
        if text not in shell_log:
            raise SmokeFailure(f"shell.log missing expected text {text!r}")
    for text in getattr(args, "expect_compositor_log", None) or []:
        if text not in compositor_log:
            raise SmokeFailure(f"compositor.log missing expected text {text!r}")


def _session_env(args, base_env, sdk_root, root, debug):
    env = dict(base_env)
    env["PLAYOS_SDK"] = str(sdk_root)
    env["PLAYOS_SESSION_ROOT"] = str(root)
    env.pop("PLAYOS_SESSION_BIN", None)
    if debug:
        env["PLAYOS_DEBUG_SCREEN"] = debug
    else:
        env.pop("PLAYOS_DEBUG_SCREEN", None)
    resume_sim = float(getattr(args, "resume_sim", 0.0) or 0.0)
    if resume_sim > 0.0:
        env["PLAYOS_DEBUG_RESUME_S"] = f"{resume_sim:g}"
    else:
        env.pop("PLAYOS_DEBUG_RESUME_S", None)
    input_script = getattr(args, "input_script", None)
    if input_script:
        env["PLAYOS_DEBUG_INPUT_SCRIPT"] = str(
            Path(input_script).expanduser().resolve())
    else:
        env.pop("PLAYOS_DEBUG_INPUT_SCRIPT", None)
    return env


def _cleanup_root(args, out_dir, root, name, result):
    if args.keep:
        keep_dst = out_dir / "session-roots" / name
        try:
            if keep_dst.exists():
                shutil.rmtree(str(keep_dst), ignore_errors=True)
            shutil.copytree(str(root), str(keep_dst))
            result["session_root"] = str(keep_dst.relative_to(out_dir))
        except OSError as exc:
            result["session_root_error"] = str(exc)
    shutil.rmtree(str(root), ignore_errors=True)


def run_capture(args, out_dir, playos_cmd, sdk_root, base_env, weston,
                name, debug, width, height):
    start = time.monotonic()
    png = out_dir / "screenshots" / f"{name}.png"
    png.parent.mkdir(parents=True, exist_ok=True)
    try:
        png.unlink()
    except OSError:
        pass
    root = Path(tempfile.mkdtemp(prefix=f"playos-smoke-{name}-"))
    resume_sim = float(getattr(args, "resume_sim", 0.0) or 0.0)
    result = {
        "name": name,
        "debug": debug,
        "ok": False,
        "error": None,
        "png": None,
        "logs": {},
    }
    try:
        env = _session_env(args, base_env, sdk_root, root, debug)
        _seed_settings(root, args)
        _seed_fixtures(root, args)
        cmd = list(playos_cmd) + [
            "session",
            "--size", args.size,
            "--no-overlay",
            "--screenshot", str(png),
            "--screenshot-timeout", f"{args.screenshot_timeout:g}",
            "--json",
        ]
        proc = subprocess.Popen(
            cmd, env=env, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            start_new_session=True,
        )
        hard_timeout = float(args.screenshot_timeout) + 60.0
        try:
            stdout, stderr = proc.communicate(timeout=hard_timeout)
        except subprocess.TimeoutExpired:
            _terminate_group(proc)
            try:
                proc.communicate(timeout=2.0)
            except Exception:
                pass
            raise SmokeFailure(f"session timed out after {hard_timeout:g}s")

        payload = None
        try:
            payload = _parse_cli_json(stdout, stderr)
        except SmokeFailure as exc:
            if proc.returncode != 0:
                raise SmokeFailure(
                    f"session CLI exited {proc.returncode}: {_tail(stderr, 8) or exc}")
            raise
        if proc.returncode != 0 or not payload.get("ok"):
            err = payload.get("error") if isinstance(payload, dict) else None
            detail = ""
            if isinstance(err, dict):
                detail = err.get("message") or err.get("code") or ""
            raise SmokeFailure(
                f"session CLI failed (rc={proc.returncode}): "
                f"{detail or _tail(stderr, 6) or 'ok=false'}")

        meta = payload.get("screenshot")
        if not isinstance(meta, dict):
            raise SmokeFailure("session JSON missing screenshot metadata")
        info = validate_png(png, width, height)
        if meta.get("width") != width or meta.get("height") != height:
            raise SmokeFailure(
                f"CLI screenshot metadata dims {meta.get('width')}x{meta.get('height')} "
                f"!= {width}x{height}")
        if meta.get("sha256") and meta["sha256"] != info["sha256"]:
            raise SmokeFailure("CLI screenshot sha256 does not match the PNG")
        result.update(info)
        result["png"] = str(png.relative_to(out_dir))

        logs = _copy_logs(root, out_dir, name)
        result["logs"] = logs
        shell_log = _read_text(root / "data" / "log" / "shell.log")
        compositor_log = _read_text(root / "data" / "log" / "compositor.log")
        if "entering main loop" not in shell_log:
            raise SmokeFailure("shell.log missing 'entering main loop'")
        if debug:
            if f"debug screen override: {debug}" not in shell_log:
                raise SmokeFailure(f"shell.log missing debug marker for {debug!r}")
        elif "debug screen override:" in shell_log:
            raise SmokeFailure("splash run unexpectedly used a debug screen")
        if resume_sim > 0.0 and "system resumed after" not in shell_log:
            raise SmokeFailure("shell.log missing resume-sim marker")
        if getattr(args, "reduce_motion", False) and debug is None:
            if "boot splash skipped (reduce motion)" not in shell_log:
                raise SmokeFailure("shell.log missing reduce-motion splash marker")
        if "screenshot -> " not in shell_log or "(ok=1)" not in shell_log:
            raise SmokeFailure("shell.log missing successful screenshot marker")
        _check_expectations(args, shell_log, compositor_log)

        if (root / "run" / "session.pid").exists():
            raise SmokeFailure("session.pid was left behind")

        pids = payload.get("pids") or {}
        deadline = time.monotonic() + 2.0
        lingering = [int(p) for p in pids.values()
                     if isinstance(p, int) and _pid_alive(int(p))]
        while lingering and time.monotonic() < deadline:
            time.sleep(0.05)
            lingering = [p for p in lingering if _pid_alive(p)]
        if lingering:
            raise SmokeFailure(f"lingering session processes: {lingering}")

        result["ok"] = True
    except (SmokeFailure, OSError, ValueError) as exc:
        result["error"] = str(exc)
        if not result.get("logs"):
            result["logs"] = _copy_logs(root, out_dir, name)
    finally:
        _cleanup_root(args, out_dir, root, name, result)
    result["duration_ms"] = int((time.monotonic() - start) * 1000)
    return result


def _wait_log(proc, path, predicate, timeout, desc):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = _read_text(path)
        if predicate(text):
            return text
        if proc.poll() is not None:
            text = _read_text(path)
            if predicate(text):
                return text
            raise SmokeFailure(
                f"session exited (rc={proc.returncode}) while waiting for {desc}")
        time.sleep(0.05)
    raise SmokeFailure(f"timed out waiting for {desc}")


def run_lifecycle(args, out_dir, playos_cmd, sdk_root, base_env, weston,
                  width, height):
    """P4-S1: launch a session game, terminate it, capture the shell again.

    The CLI's --launch fires immediately after "entering main loop", which can
    race the shell's first presented frame (a game foreground transition while
    the shell is still on its first swap stalls the shell). The driver therefore
    starts the session without --launch, confirms the shell is presenting via a
    baseline SIGUSR1 screenshot, then sends LaunchGame itself over control.sock.
    """
    start = time.monotonic()
    name = "game-lifecycle"
    png = out_dir / "screenshots" / f"{name}.png"
    png.parent.mkdir(parents=True, exist_ok=True)
    try:
        png.unlink()
    except OSError:
        pass
    game_dir = Path(args.game).expanduser()
    if not game_dir.is_dir():
        raise SmokeFailure(f"--game directory not found: {game_dir}")
    if args.game_build_dir:
        bdir = Path(args.game_build_dir).expanduser()
        if not bdir.is_dir():
            raise SmokeFailure(f"--game-build-dir not found: {bdir}")
    try:
        manifest = json.loads((game_dir / "manifest.json").read_text(encoding="utf-8"))
        game_id = manifest.get("id", "")
    except (OSError, ValueError) as exc:
        raise SmokeFailure(f"cannot read game manifest: {exc}")
    if not game_id:
        raise SmokeFailure("game manifest has no id")

    root = Path(tempfile.mkdtemp(prefix="playos-smoke-game-"))
    result = {
        "name": name,
        "debug": None,
        "game": str(game_dir),
        "game_id": game_id,
        "ok": False,
        "error": None,
        "png": None,
        "logs": {},
    }
    proc = None
    try:
        env = _session_env(args, base_env, sdk_root, root, None)
        _seed_settings(root, args)
        _seed_fixtures(root, args)
        cmd = list(playos_cmd) + ["session", str(game_dir), "--no-build"]
        if args.game_build_dir:
            cmd += ["--build-dir", str(Path(args.game_build_dir).expanduser())]
        cmd += [
            "--size", args.size,
            "--no-overlay",
            "--json",
        ]
        proc = subprocess.Popen(
            cmd, env=env, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            start_new_session=True,
        )
        shell_log_path = root / "data" / "log" / "shell.log"
        comp_log_path = root / "data" / "log" / "compositor.log"

        _wait_log(proc, shell_log_path,
                  lambda t: "entering main loop" in t, 20.0,
                  "shell entering main loop")

        # Find the shell pid (direct child of the CLI).
        shell_pid = None
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline:
            pids = session_pids(proc.pid).get("playos-shell", set())
            if pids:
                shell_pid = sorted(pids)[0]
                break
            time.sleep(0.05)
        if shell_pid is None:
            raise SmokeFailure("could not find the playos-shell child pid")

        # Confirm the shell is presenting before any game transition.
        shell_log = _read_text(shell_log_path)
        base_ok = shell_log.count("(ok=1)")
        try:
            os.kill(shell_pid, signal.SIGUSR1)
        except OSError as exc:
            raise SmokeFailure(f"cannot signal shell for baseline screenshot: {exc}")
        _wait_log(proc, shell_log_path,
                  lambda t: t.count("(ok=1)") > base_ok, 20.0,
                  "baseline shell screenshot")

        sock_path = root / "run" / "control.sock"
        deadline = time.monotonic() + 5.0
        while not sock_path.exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        if not sock_path.exists():
            raise SmokeFailure("session control.sock not found")
        send_control_json(root, {"v": 1, "type": "LaunchGame", "game_id": game_id,
                                 "manifest_path": ""})
        _wait_log(proc, shell_log_path,
                  lambda t: "async: game started" in t, 30.0,
                  "game start (async: game started)")
        if args.terminate_after > 0.0:
            time.sleep(args.terminate_after)
        comp_before = _read_text(comp_log_path)
        send_control_json(root, {"v": 1, "type": "TerminateGame"})

        shell_log = _wait_log(proc, shell_log_path,
                              lambda t: ("async: game exited" in t or
                                         "async: game crashed" in t),
                              15.0, "game exit (async: game exited)")
        if "async: game exited" not in shell_log:
            raise SmokeFailure("game crashed instead of exiting cleanly")
        _wait_log(proc, comp_log_path,
                  lambda t: "-> SHELL_FOREGROUND" in t[len(comp_before):],
                  15.0, "compositor SHELL_FOREGROUND transition")

        # Capture the shell again after the game exits.
        ok_before = _read_text(shell_log_path).count("(ok=1)")
        try:
            os.kill(shell_pid, signal.SIGUSR1)
        except OSError as exc:
            raise SmokeFailure(f"cannot signal shell for screenshot: {exc}")
        shell_log = _wait_log(
            proc, shell_log_path,
            lambda t: t.count("(ok=1)") > ok_before, 20.0,
            "shell SIGUSR1 screenshot")
        matches = re.findall(r"screenshot -> (.+?) \(ok=1\)", shell_log)
        if not matches:
            raise SmokeFailure("shell.log missing screenshot path marker")
        source_png = Path(matches[-1])
        deadline = time.monotonic() + 5.0
        while not source_png.is_file() and time.monotonic() < deadline:
            time.sleep(0.05)
        if not source_png.is_file():
            raise SmokeFailure(f"screenshot file missing: {source_png}")
        shutil.copy2(str(source_png), str(png))
        info = validate_png(png, width, height)
        result.update(info)
        result["png"] = str(png.relative_to(out_dir))

        result["logs"] = _copy_logs(root, out_dir, name)
        _check_expectations(args, shell_log, _read_text(comp_log_path))
        if "entering main loop" not in shell_log:
            raise SmokeFailure("shell.log missing 'entering main loop'")

        # Stop the session CLI cleanly, then read its JSON + check cleanup.
        proc.send_signal(signal.SIGTERM)
        try:
            stdout, stderr = proc.communicate(timeout=10.0)
        except subprocess.TimeoutExpired:
            _terminate_group(proc)
            stdout, stderr = proc.communicate(timeout=5.0)
        payload = _parse_cli_json(stdout, stderr)
        if not payload.get("ok"):
            raise SmokeFailure("session CLI reported ok=false after SIGTERM")
        if (root / "run" / "session.pid").exists():
            raise SmokeFailure("session.pid was left behind")
        pids = payload.get("pids") or {}
        deadline = time.monotonic() + 2.0
        lingering = [int(p) for p in pids.values()
                     if isinstance(p, int) and _pid_alive(int(p))]
        while lingering and time.monotonic() < deadline:
            time.sleep(0.05)
            lingering = [p for p in lingering if _pid_alive(p)]
        if lingering:
            raise SmokeFailure(f"lingering session processes: {lingering}")
        result["shell_exit"] = (payload.get("exit_codes") or {}).get("shell")
        result["ok"] = True
    except (SmokeFailure, OSError, ValueError) as exc:
        result["error"] = str(exc)
        if proc is not None and proc.poll() is None:
            _terminate_group(proc)
        if not result.get("logs"):
            result["logs"] = _copy_logs(root, out_dir, name)
    finally:
        _cleanup_root(args, out_dir, root, name, result)
    result["duration_ms"] = int((time.monotonic() - start) * 1000)
    return result


def _select_matrix(value, extended):
    catalog = DEFAULT_MATRIX + EXTRA_MATRIX
    wanted = None
    if value:
        wanted = []
        for item in value.split(","):
            item = item.strip()
            if item and item not in wanted:
                wanted.append(item)
        known = {name for name, _ in catalog}
        unknown = [w for w in wanted if w not in known]
        if unknown:
            raise SmokeFailure(f"unknown --screens entries: {', '.join(unknown)}")
    if wanted is not None:
        return [(n, d) for n, d in catalog if n in wanted]
    return catalog if extended else DEFAULT_MATRIX


def _write_report(out_dir, report):
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / "report.json").write_text(
            json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    except OSError as exc:
        print(f"smoke-session: cannot write report: {exc}", file=sys.stderr)


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Boot the PlayOS shell under headless Weston and smoke-test screens.")
    parser.add_argument("--out", default="smoke-artifacts",
                        help="artifact directory (default: smoke-artifacts)")
    parser.add_argument("--size", default=DEFAULT_SIZE,
                        help="session output size WxH (default: 1920x1080)")
    parser.add_argument("--screenshot-timeout", type=float, default=DEFAULT_TIMEOUT,
                        help="per-capture ready/screenshot timeout in seconds")
    parser.add_argument("--screens", "--per-screen", dest="screens", default=None,
                        help="comma-separated capture subset")
    parser.add_argument("--extended", action="store_true",
                        help="capture the 25 extra stateful/canonical presets (P4-S1)")
    parser.add_argument("--reduce-motion", action="store_true",
                        help="seed reduce_motion=true in the isolated profile (P4-S1)")
    parser.add_argument("--seed-settings", default=None, metavar="FILE",
                        help="seed default profile settings JSON before launch")
    parser.add_argument("--input-script", default=None, metavar="FILE",
                        help="dev-only scripted button events "
                             "(PLAYOS_DEBUG_INPUT_SCRIPT; P4-S4)")
    parser.add_argument("--seed-screenshot", action="store_true",
                        help="seed one valid PNG in the default profile "
                             "screenshots dir (P4-S4)")
    parser.add_argument("--seed-game", action="store_true",
                        help="seed a manifest-only fixture game in the session "
                             "games dir (P4-S4)")
    parser.add_argument("--game", default=None, metavar="DIR",
                        help="lifecycle mode: launch the session-built game in DIR, "
                             "terminate it and capture the shell (P4-S1)")
    parser.add_argument("--game-build-dir", default=None, metavar="DIR",
                        help="--build-dir for --game (with --no-build)")
    parser.add_argument("--terminate-after", type=float, default=0.5, metavar="SECONDS",
                        help="seconds after game start before TerminateGame (default 0.5)")
    parser.add_argument("--expect-log", action="append", default=[], metavar="TEXT",
                        help="require TEXT in shell.log (repeatable)")
    parser.add_argument("--expect-compositor-log", action="append", default=[],
                        metavar="TEXT", help="require TEXT in compositor.log (repeatable)")
    parser.add_argument("--resume-sim", type=float, default=0.0, metavar="SECONDS",
                        help="simulate a suspend/resume in the session "
                             "(PLAYOS_DEBUG_RESUME_S; P3-S4)")
    parser.add_argument("--keep", action="store_true",
                        help="keep per-capture session roots under the out dir")
    parser.add_argument("--playos", default=None,
                        help="path to the playos CLI launcher")
    parser.add_argument("--sdk-root", default=None,
                        help="SDK root containing session/ (default: PLAYOS_SDK or sibling)")
    parser.add_argument("--use-parent-display", action="store_true",
                        help="use the existing WAYLAND_DISPLAY instead of headless Weston")
    args = parser.parse_args(argv)

    out_dir = Path(args.out).expanduser()
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
    except OSError as exc:
        print(f"smoke-session: cannot create out dir: {exc}", file=sys.stderr)
        return 1

    report = {
        "schema": SCHEMA,
        "status": "failed",
        "size": args.size,
        "resume_sim": args.resume_sim,
        "extended": args.extended,
        "reduce_motion": args.reduce_motion,
        "seed_settings": args.seed_settings,
        "input_script": args.input_script,
        "seed_screenshot": args.seed_screenshot,
        "seed_game": args.seed_game,
        "game": args.game,
        "terminate_after": args.terminate_after,
        "expect_log": args.expect_log,
        "expect_compositor_log": args.expect_compositor_log,
        "screens": [],
        "failures": [],
        "parked_reason": None,
    }
    weston = None
    try:
        if args.game and (args.screens or args.extended):
            raise SmokeFailure("--game cannot be combined with --screens/--extended")
        if args.input_script:
            script = Path(args.input_script).expanduser()
            if not script.is_file():
                raise SmokeFailure(f"--input-script file not found: {script}")
            args.input_script = str(script.resolve())
        width, height = parse_size(args.size)
        rows = [] if args.game else _select_matrix(args.screens, args.extended)
        playos, playos_cmd, sdk_root = prepare_session(args.playos, args.sdk_root)
        report["playos"] = str(playos)
        report["sdk_root"] = str(sdk_root)
        weston = Weston(out_dir, width, height, args.use_parent_display)
        weston.start()
        report["mode"] = weston.mode
        report["weston_log"] = ("weston.log" if weston.mode == "headless" else None)

        base_env = dict(weston.child_env)
        if args.game:
            res = run_lifecycle(args, out_dir, playos_cmd, sdk_root, base_env,
                                weston, width, height)
            report["screens"].append(res)
            if res["ok"]:
                print(f"PASS {res['name']}: {res['width']}x{res['height']} "
                      f"{res['bytes']} bytes sha256={res['sha256'][:12]} "
                      f"distinct={res['distinct_bytes']} ({res['duration_ms']} ms)")
            else:
                print(f"FAIL {res['name']}: {res['error']}")
                report["failures"].append(f"{res['name']}: {res['error']}")
        else:
            for name, debug in rows:
                res = run_capture(args, out_dir, playos_cmd, sdk_root, base_env,
                                  weston, name, debug, width, height)
                report["screens"].append(res)
                if res["ok"]:
                    print(f"PASS {name}: {res['width']}x{res['height']} "
                          f"{res['bytes']} bytes sha256={res['sha256'][:12]} "
                          f"distinct={res['distinct_bytes']} ({res['duration_ms']} ms)")
                else:
                    print(f"FAIL {name}: {res['error']}")
                    report["failures"].append(f"{name}: {res['error']}")

        passed = [r for r in report["screens"] if r["ok"]]
        seen = {}
        for res in passed:
            other = seen.get(res["sha256"])
            if other:
                if frozenset((res["name"], other)) in ALLOWED_DUPLICATES:
                    print(f"NOTE duplicate screenshot expected: "
                          f"{res['name']} == {other}")
                elif not args.reduce_motion:
                    msg = f"duplicate screenshot for {res['name']} and {other}"
                    report["failures"].append(msg)
                    print(f"FAIL distinct: {msg}")
            else:
                seen[res["sha256"]] = res["name"]

        if report["failures"] or len(passed) != len(report["screens"]):
            report["status"] = "failed"
        else:
            report["status"] = "passed"
        _write_report(out_dir, report)
        if report["status"] == "passed":
            print(f"SMOKE: passed ({len(passed)} captures) -> {out_dir}")
            return 0
        print(f"SMOKE: failed ({len(report['failures'])} failure(s)) -> {out_dir}")
        return 1
    except Parked as exc:
        report["status"] = "parked"
        report["parked_reason"] = str(exc)
        _write_report(out_dir, report)
        print(f"PARKED: {exc}")
        return 0
    except SmokeFailure as exc:
        report["failures"].append(str(exc))
        report["status"] = "failed"
        _write_report(out_dir, report)
        print(f"SMOKE: failed: {exc}")
        return 1
    except KeyboardInterrupt:
        report["failures"].append("interrupted")
        _write_report(out_dir, report)
        return 1
    finally:
        if weston is not None:
            weston.stop()


if __name__ == "__main__":
    raise SystemExit(main())

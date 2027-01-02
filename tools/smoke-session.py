#!/usr/bin/env python3
"""Headless shell smoke harness (P3-S2).

Boots the real shell via the S135 desktop-hosted session under headless
Weston, captures a screen matrix through `playos session --screenshot`, and
validates the PNGs + logs. Standard library only; no device dependency.
"""

# SPDX-License-Identifier: MIT

import argparse
import hashlib
import json
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

SCHEMA = "playos-shell-smoke-v1"
DEFAULT_SIZE = "1920x1080"
DEFAULT_TIMEOUT = 20.0
MIN_PNG_BYTES = 4096
WESTON_TIMEOUT = 10.0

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

REQUIRED_SESSION_BINS = ("playos-session", "playos-compositor", "playos-shell")


class SmokeFailure(Exception):
    pass


class Parked(Exception):
    pass


def _script_paths():
    repo = Path(__file__).resolve().parent.parent
    workspace = repo.parent
    return repo, workspace


def _default_playos(workspace):
    env = os.environ.get("PLAYOS_BIN")
    if env:
        return Path(env).expanduser()
    candidate = workspace / "playos-tools" / "sdk" / "bin" / "playos"
    if candidate.is_file():
        return candidate
    found = shutil.which("playos")
    return Path(found) if found else None


def _default_sdk_root(workspace):
    env = os.environ.get("PLAYOS_SDK")
    if env:
        return Path(env).expanduser()
    return workspace / "playos-tools" / "sdk"


def _parse_size(value):
    raw = value.strip().lower().replace("x", "x")
    if "x" not in raw:
        raise SmokeFailure(f"invalid --size {value!r}; use WxH")
    try:
        w_s, h_s = raw.split("x", 1)
        w, h = int(w_s), int(h_s)
    except ValueError:
        raise SmokeFailure(f"invalid --size {value!r}; use WxH")
    if w <= 0 or h <= 0:
        raise SmokeFailure(f"invalid --size {value!r}; dimensions must be positive")
    return w, h


def _pid_alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    except OSError:
        return False


def _terminate_group(proc, grace=5.0):
    if proc is None or proc.poll() is not None:
        return
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except OSError:
        try:
            proc.terminate()
        except OSError:
            pass
    try:
        proc.wait(timeout=grace)
        return
    except Exception:
        pass
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except OSError:
        try:
            proc.kill()
        except OSError:
            pass
    try:
        proc.wait(timeout=2.0)
    except Exception:
        pass


def _read_text(path):
    try:
        return Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def _tail(text, max_lines=20):
    lines = text.splitlines()[-max_lines:]
    return "\n".join(lines)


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


class Weston:
    def __init__(self, out_dir, width, height, use_parent):
        self.out_dir = out_dir
        self.width = width
        self.height = height
        self.use_parent = use_parent
        self.proc = None
        self.runtime_dir = None
        self.log_fh = None
        self.child_env = None
        self.mode = None

    def start(self):
        if self.use_parent:
            display = os.environ.get("WAYLAND_DISPLAY")
            if not display:
                raise SmokeFailure("--use-parent-display requires WAYLAND_DISPLAY")
            self.mode = "parent"
            self.child_env = dict(os.environ)
            return self

        weston = shutil.which("weston")
        if not weston:
            raise Parked("weston not found on PATH")
        self.runtime_dir = Path(tempfile.mkdtemp(prefix="playos-smoke-wl-"))
        try:
            os.chmod(str(self.runtime_dir), 0o700)
        except OSError:
            pass
        log_path = self.out_dir / "weston.log"
        try:
            self.log_fh = open(log_path, "wb")
        except OSError as exc:
            shutil.rmtree(str(self.runtime_dir), ignore_errors=True)
            raise SmokeFailure(f"cannot open weston log: {exc}")
        env = dict(os.environ)
        env["XDG_RUNTIME_DIR"] = str(self.runtime_dir)
        env["WLR_BACKENDS"] = "headless"
        env.pop("WAYLAND_DISPLAY", None)
        try:
            self.proc = subprocess.Popen(
                [weston, "--backend=headless-backend.so", "--socket=wayland-0",
                 f"--width={self.width}", f"--height={self.height}",
                 "--idle-time=0"],
                env=env, stdin=subprocess.DEVNULL,
                stdout=self.log_fh, stderr=self.log_fh,
                start_new_session=True,
            )
        except OSError as exc:
            self.stop()
            raise SmokeFailure(f"cannot start headless weston: {exc}")
        socket_path = self.runtime_dir / "wayland-0"
        deadline = time.monotonic() + WESTON_TIMEOUT
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                rc = self.proc.returncode
                tail = _tail(_read_text(log_path))
                self.stop()
                raise SmokeFailure(f"headless weston exited {rc}: {tail}")
            if socket_path.exists():
                break
            time.sleep(0.05)
        else:
            tail = _tail(_read_text(log_path))
            self.stop()
            raise SmokeFailure(f"headless weston socket not ready: {tail}")
        child = dict(os.environ)
        child["XDG_RUNTIME_DIR"] = str(self.runtime_dir)
        child["WAYLAND_DISPLAY"] = "wayland-0"
        self.child_env = child
        self.mode = "headless"
        return self

    def stop(self):
        _terminate_group(self.proc)
        self.proc = None
        if self.log_fh is not None:
            try:
                self.log_fh.close()
            except OSError:
                pass
            self.log_fh = None
        if self.runtime_dir is not None:
            shutil.rmtree(str(self.runtime_dir), ignore_errors=True)
            self.runtime_dir = None


def _parse_cli_json(stdout, stderr):
    text = stdout.strip()
    if text:
        try:
            obj = json.loads(text)
            if isinstance(obj, dict):
                return obj
        except ValueError:
            pass
    for line in reversed(stdout.splitlines()):
        line = line.strip()
        if line.startswith("{") and line.endswith("}"):
            try:
                obj = json.loads(line)
                if isinstance(obj, dict):
                    return obj
            except ValueError:
                continue
    raise SmokeFailure(
        f"session CLI produced no JSON (stderr: {_tail(stderr, 6) or 'empty'})")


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
    result = {
        "name": name,
        "debug": debug,
        "ok": False,
        "error": None,
        "png": None,
        "logs": {},
    }
    try:
        env = dict(base_env)
        env["PLAYOS_SDK"] = str(sdk_root)
        env["PLAYOS_SESSION_ROOT"] = str(root)
        env.pop("PLAYOS_SESSION_BIN", None)
        if debug:
            env["PLAYOS_DEBUG_SCREEN"] = debug
        else:
            env.pop("PLAYOS_DEBUG_SCREEN", None)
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
        if "entering main loop" not in shell_log:
            raise SmokeFailure("shell.log missing 'entering main loop'")
        if debug:
            if f"debug screen override: {debug}" not in shell_log:
                raise SmokeFailure(f"shell.log missing debug marker for {debug!r}")
        elif "debug screen override:" in shell_log:
            raise SmokeFailure("splash run unexpectedly used a debug screen")
        if "screenshot -> " not in shell_log or "(ok=1)" not in shell_log:
            raise SmokeFailure("shell.log missing successful screenshot marker")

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
        # Preserve logs even when a capture fails midway.
        if not result.get("logs"):
            result["logs"] = _copy_logs(root, out_dir, name)
    finally:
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
    result["duration_ms"] = int((time.monotonic() - start) * 1000)
    return result


def _prepare(args, out_dir):
    repo, workspace = _script_paths()
    playos = Path(args.playos).expanduser() if args.playos else _default_playos(workspace)
    sdk_root = (Path(args.sdk_root).expanduser() if args.sdk_root
                else _default_sdk_root(workspace))
    if playos is None or not Path(playos).is_file():
        raise Parked(f"playos CLI not found ({playos or 'no candidate'})")
    if not sdk_root.is_dir():
        raise Parked(f"session SDK root missing ({sdk_root})")
    for leaf in REQUIRED_SESSION_BINS:
        binary = sdk_root / "session" / "bin" / leaf
        if not binary.is_file() or not os.access(str(binary), os.X_OK):
            raise Parked(f"session payload binary missing ({binary})")
    assets = sdk_root / "session" / "share" / "playos-shell" / "assets"
    if not assets.is_dir():
        raise Parked(f"session shell assets missing ({assets})")
    if args.playos:
        playos_cmd = [str(playos)]
    elif os.access(str(playos), os.X_OK):
        playos_cmd = [str(playos)]
    else:
        playos_cmd = [sys.executable, str(playos)]
    return repo, playos, playos_cmd, sdk_root


def _select_matrix(value):
    wanted = None
    if value:
        wanted = []
        for item in value.split(","):
            item = item.strip()
            if item and item not in wanted:
                wanted.append(item)
        known = {name for name, _ in DEFAULT_MATRIX}
        unknown = [w for w in wanted if w not in known]
        if unknown:
            raise SmokeFailure(f"unknown --screens entries: {', '.join(unknown)}")
    rows = DEFAULT_MATRIX
    if wanted is not None:
        rows = [(n, d) for n, d in DEFAULT_MATRIX if n in wanted]
    return rows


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
        "screens": [],
        "failures": [],
        "parked_reason": None,
    }
    weston = None
    try:
        width, height = _parse_size(args.size)
        rows = _select_matrix(args.screens)
        repo, playos, playos_cmd, sdk_root = _prepare(args, out_dir)
        report["playos"] = str(playos)
        report["sdk_root"] = str(sdk_root)
        weston = Weston(out_dir, width, height, args.use_parent_display)
        weston.start()
        report["mode"] = weston.mode
        report["weston_log"] = ("weston.log" if weston.mode == "headless" else None)

        base_env = dict(weston.child_env)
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

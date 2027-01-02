#!/usr/bin/env python3
"""Shared headless Weston + PlayOS session harness helpers (P3-S2/P3-S4).

Used by tools/smoke-session.py and tools/soak-session.py. Standard library
only; no device dependency.
"""

# SPDX-License-Identifier: MIT

import json
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

DEFAULT_SIZE = "1920x1080"
WESTON_TIMEOUT = 10.0
REQUIRED_SESSION_BINS = ("playos-session", "playos-compositor", "playos-shell")


class HarnessError(Exception):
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


def parse_size(value):
    raw = value.strip().lower()
    if "x" not in raw:
        raise HarnessError(f"invalid --size {value!r}; use WxH")
    try:
        w_s, h_s = raw.split("x", 1)
        w, h = int(w_s), int(h_s)
    except ValueError:
        raise HarnessError(f"invalid --size {value!r}; use WxH")
    if w <= 0 or h <= 0:
        raise HarnessError(f"invalid --size {value!r}; dimensions must be positive")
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
                raise HarnessError("--use-parent-display requires WAYLAND_DISPLAY")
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
            raise HarnessError(f"cannot open weston log: {exc}")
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
            raise HarnessError(f"cannot start headless weston: {exc}")
        socket_path = self.runtime_dir / "wayland-0"
        deadline = time.monotonic() + WESTON_TIMEOUT
        while time.monotonic() < deadline:
            if self.proc.poll() is not None:
                rc = self.proc.returncode
                tail = _tail(_read_text(log_path))
                self.stop()
                raise HarnessError(f"headless weston exited {rc}: {tail}")
            if socket_path.exists():
                break
            time.sleep(0.05)
        else:
            tail = _tail(_read_text(log_path))
            self.stop()
            raise HarnessError(f"headless weston socket not ready: {tail}")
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
    raise HarnessError(
        f"session CLI produced no JSON (stderr: {_tail(stderr, 6) or 'empty'})")


def prepare_session(playos_arg=None, sdk_root_arg=None):
    repo, workspace = _script_paths()
    playos = Path(playos_arg).expanduser() if playos_arg else _default_playos(workspace)
    sdk_root = (Path(sdk_root_arg).expanduser() if sdk_root_arg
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
    if playos_arg:
        playos_cmd = [str(playos)]
    elif os.access(str(playos), os.X_OK):
        playos_cmd = [str(playos)]
    else:
        playos_cmd = [sys.executable, str(playos)]
    return playos, playos_cmd, sdk_root


def proc_children(pid):
    out = []
    task_dir = Path(f"/proc/{pid}/task")
    try:
        for task in task_dir.iterdir():
            try:
                out.extend(int(x) for x in (task / "children").read_text().split())
            except (OSError, ValueError):
                pass
    except OSError:
        pass
    return out


def session_pids(root_pid):
    """Return {comm: set(pid)} for the CLI's direct session children.

    Only direct children are classified: the shell forks short-lived helpers
    (e.g. the Network scan child) that briefly inherit its comm before exec.
    """
    found = {}
    for pid in proc_children(root_pid):
        try:
            comm = Path(f"/proc/{pid}/comm").read_text().strip()
        except OSError:
            continue
        if comm in ("playos-session", "playos-compositor", "playos-shell"):
            found.setdefault(comm, set()).add(pid)
    return found


def send_control_json(session_root, payload, timeout=2.0):
    """Send one PLOS control frame to <session_root>/run/control.sock.

    Wire header: u32 little-endian magic 0x504C4F53 + u32 LE body length,
    followed by the JSON body (PLAYOS_IPC_MAGIC via le32_encode).
    Returns the parsed JSON reply when one arrives, else None.
    """
    sock_path = Path(session_root) / "run" / "control.sock"
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    frame = struct.pack("<II", 0x504C4F53, len(body)) + body
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    try:
        sock.settimeout(timeout)
        sock.connect(str(sock_path))
        sock.sendall(frame)
        try:
            reply = sock.recv(65536)
        except OSError:
            return None
        if reply and len(reply) >= 8:
            magic, length = struct.unpack("<II", reply[:8])
            if magic == 0x504C4F53 and len(reply) >= 8 + length:
                try:
                    return json.loads(reply[8:8 + length].decode("utf-8",
                                                                  errors="replace"))
                except ValueError:
                    return None
        return None
    finally:
        sock.close()

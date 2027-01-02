#!/usr/bin/env python3
"""Headless shell soak harness (P3-S4).

Runs the real shell in session mode under headless Weston across a screen
cycle, sampling shell CPU/RSS from /proc and PERF/fps records from shell.log,
and validates documented long-run thresholds. Standard library only.
"""

# SPDX-License-Identifier: MIT

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from session_harness import (  # noqa: E402
    DEFAULT_SIZE,
    HarnessError,
    Parked,
    Weston,
    _parse_cli_json,
    _read_text,
    _tail,
    _terminate_group,
    parse_size,
    prepare_session,
)

SCHEMA = "playos-shell-soak-v1"
DEFAULT_SCREENS = (
    "home", "library", "settings", "store",
    "network", "system", "about", "storage",
)
THRESHOLDS = {
    "p95_ms": 1500.0,
    "idle_fps_min": 0.5,
    "idle_fps_max": 2.5,
    "rss_growth_mb": 8.0,
    "warmup_s": 15.0,
}
ALLOWED_SHELL_EXITS = (0, -15, -2, None)
PAGE_SIZE = os.sysconf("SC_PAGE_SIZE")
CLK_TCK = os.sysconf("SC_CLK_TCK")

_FPS_RE = re.compile(r"([0-9]+(?:\.[0-9]+)?) fps \(")


def _proc_children(pid):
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


def _session_pids(root_pid):
    """Return {comm: set(pid)} for the CLI's direct session children.

    Only direct children are classified: the shell forks short-lived helpers
    (e.g. the Network scan child) that briefly inherit its comm before exec.
    """
    found = {}
    for pid in _proc_children(root_pid):
        try:
            comm = Path(f"/proc/{pid}/comm").read_text().strip()
        except OSError:
            continue
        if comm in ("playos-session", "playos-compositor", "playos-shell"):
            found.setdefault(comm, set()).add(pid)
    return found


def _proc_rss_mb(pid):
    try:
        parts = Path(f"/proc/{pid}/statm").read_text().split()
        return int(parts[1]) * PAGE_SIZE / (1024.0 * 1024.0)
    except (OSError, ValueError, IndexError):
        return None


def _proc_cpu_ticks(pid):
    try:
        data = Path(f"/proc/{pid}/stat").read_text()
        rest = data[data.rfind(")") + 2:].split()
        return int(rest[11]) + int(rest[12])
    except (OSError, ValueError, IndexError):
        return None


def _parse_shell_log(text):
    perf = []
    fps_lines = []
    for line in text.splitlines():
        if line.startswith("PERF "):
            try:
                obj = json.loads(line[5:])
                if isinstance(obj, dict) and obj.get("kind") == "perf":
                    perf.append(obj)
            except ValueError:
                pass
        match = _FPS_RE.search(line)
        if match:
            try:
                fps_lines.append(float(match.group(1)))
            except ValueError:
                pass
    return perf, fps_lines, text.count("entering main loop")


def _copy_logs(root, out_dir, label):
    log_dir = Path(root) / "data" / "log"
    dst = out_dir / "logs" / label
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


def _run_segment(args, out_dir, playos_cmd, sdk_root, base_env, weston,
                 index, screen, seconds, width, height, thresholds):
    start = time.monotonic()
    label = f"{index:02d}-{screen}"
    root = Path(tempfile.mkdtemp(prefix=f"playos-soak-{screen}-"))
    result = {
        "index": index,
        "screen": screen,
        "seconds": round(seconds, 2),
        "ok": False,
        "error": None,
        "perf_records": 0,
        "frames": 0,
        "fps_avg": None,
        "fps_last": None,
        "p50_ms": None,
        "p95_ms": None,
        "cpu_avg_pct": None,
        "rss_baseline_mb": None,
        "rss_max_mb": None,
        "rss_growth_mb": None,
        "rss_samples": [],
        "shell_exit": None,
        "main_loop_count": 0,
        "log": None,
    }
    try:
        env = dict(base_env)
        env["PLAYOS_SDK"] = str(sdk_root)
        env["PLAYOS_SESSION_ROOT"] = str(root)
        env["PLAYOS_DEBUG_SCREEN"] = screen
        env["PLAYOS_PERF_FORCE"] = "1"
        env.pop("PLAYOS_SESSION_BIN", None)
        cmd = list(playos_cmd) + [
            "session",
            "--size", args.size,
            "--no-overlay",
            "--timeout", f"{seconds:g}",
            "--json",
        ]
        proc = subprocess.Popen(
            cmd, env=env, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            start_new_session=True,
        )
        t0 = time.monotonic()
        hard_timeout = seconds + 60.0
        samples = []          # (t, rss_mb)
        cpu_samples = []      # (t, ticks)
        shell_pids = set()
        while proc.poll() is None:
            now = time.monotonic()
            if now - t0 > hard_timeout:
                _terminate_group(proc)
                raise HarnessError(f"session timed out after {hard_timeout:g}s")
            pids = _session_pids(proc.pid)
            shell_set = pids.get("playos-shell", set())
            shell_pids.update(shell_set)
            if shell_set:
                shell_pid = sorted(shell_set)[0]
                rss = _proc_rss_mb(shell_pid)
                if rss is not None:
                    samples.append((round(now - t0, 2), round(rss, 2)))
                ticks = _proc_cpu_ticks(shell_pid)
                if ticks is not None:
                    cpu_samples.append((round(now - t0, 2), ticks))
            time.sleep(1.0)

        try:
            stdout, stderr = proc.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            _terminate_group(proc)
            raise HarnessError("session did not exit after --timeout")
        payload = _parse_cli_json(stdout, stderr)
        if proc.returncode != 0 or not payload.get("ok"):
            err = payload.get("error") if isinstance(payload, dict) else None
            detail = ""
            if isinstance(err, dict):
                detail = err.get("message") or err.get("code") or ""
            raise HarnessError(
                f"session CLI failed (rc={proc.returncode}): "
                f"{detail or _tail(stderr, 6) or 'ok=false'}")
        exits = payload.get("exit_codes") or {}
        result["shell_exit"] = exits.get("shell")
        if result["shell_exit"] not in ALLOWED_SHELL_EXITS:
            raise HarnessError(f"shell exited abnormally: {result['shell_exit']}")
        if len(shell_pids) > 1:
            raise HarnessError(f"shell restarted during segment: {sorted(shell_pids)}")

        log_path = out_dir / "logs" / label / "shell.log"
        result["logs"] = _copy_logs(root, out_dir, label)
        result["log"] = str(Path("logs") / label / "shell.log")
        shell_log = _read_text(log_path)
        perf, fps_lines, main_loops = _parse_shell_log(shell_log)
        result["main_loop_count"] = main_loops
        if main_loops != 1:
            raise HarnessError(f"expected 1 'entering main loop', saw {main_loops}")
        result["perf_records"] = len(perf)
        if not perf:
            raise HarnessError("no PERF records in shell.log "
                               "(PLAYOS_PERF_FORCE / segment length)")
        frames = sum(int(p.get("frames", 0)) for p in perf)
        window_ms = sum(int(p.get("window_ms", 0)) for p in perf)
        if frames <= 0 or window_ms <= 0:
            raise HarnessError("PERF records contained no rendered frames")
        result["frames"] = frames
        result["fps_avg"] = round(frames / (window_ms / 1000.0), 2)
        result["fps_last"] = round(float(perf[-1].get("fps_avg", 0.0)), 2)
        p50s = [float(p.get("frame_ms", {}).get("p50", 0.0)) for p in perf]
        p95s = [float(p.get("frame_ms", {}).get("p95", 0.0)) for p in perf]
        result["p50_ms"] = round(sum(p50s) / len(p50s), 2) if p50s else None
        result["p95_ms"] = round(max(p95s), 2) if p95s else None

        if samples:
            result["rss_samples"] = samples
            warmup = float(thresholds["warmup_s"])
            baseline = next((rss for t, rss in samples if t >= warmup), samples[0][1])
            post = [rss for t, rss in samples if t >= warmup] or [r[1] for r in samples]
            result["rss_baseline_mb"] = round(baseline, 2)
            result["rss_max_mb"] = round(max(post), 2)
            result["rss_growth_mb"] = round(max(0.0, max(post) - baseline), 2)
        if len(cpu_samples) >= 2:
            (t_a, c_a), (t_b, c_b) = cpu_samples[0], cpu_samples[-1]
            if t_b > t_a:
                result["cpu_avg_pct"] = round(
                    (c_b - c_a) / CLK_TCK / (t_b - t_a) * 100.0, 2)

        problems = []
        if result["p95_ms"] is not None and result["p95_ms"] > thresholds["p95_ms"]:
            problems.append(f"p95 {result['p95_ms']}ms > {thresholds['p95_ms']}ms")
        fps = result["fps_last"]
        if fps is not None and not (thresholds["idle_fps_min"] <= fps <=
                                    thresholds["idle_fps_max"]):
            problems.append(f"idle fps {fps} (last PERF window) outside "
                            f"{thresholds['idle_fps_min']}-{thresholds['idle_fps_max']}")
        growth = result["rss_growth_mb"]
        if growth is not None and growth > thresholds["rss_growth_mb"]:
            problems.append(f"RSS growth {growth}MB > {thresholds['rss_growth_mb']}MB")
        if problems:
            raise HarnessError("; ".join(problems))
        result["ok"] = True
    except (HarnessError, OSError, ValueError) as exc:
        result["error"] = str(exc)
        if not result.get("logs"):
            try:
                result["logs"] = _copy_logs(root, out_dir, label)
            except OSError:
                pass
    finally:
        if args.keep:
            keep_dst = out_dir / "session-roots" / label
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


def _write_report(out_dir, report):
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / "report.json").write_text(
            json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    except OSError as exc:
        print(f"soak-session: cannot write report: {exc}", file=sys.stderr)


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Run the PlayOS shell under headless Weston for a soak "
                    "duration and sample CPU/RSS/PERF.")
    parser.add_argument("--out", default="soak-artifacts",
                        help="artifact directory (default: soak-artifacts)")
    parser.add_argument("--duration", type=float, default=300.0,
                        help="total soak duration in seconds (default: 300)")
    parser.add_argument("--screens", default=",".join(DEFAULT_SCREENS),
                        help="comma-separated screen cycle")
    parser.add_argument("--screen-interval", type=float, default=20.0,
                        help="seconds per screen segment (default: 20)")
    parser.add_argument("--size", default=DEFAULT_SIZE,
                        help="session output size WxH (default: 1920x1080)")
    parser.add_argument("--keep", action="store_true",
                        help="keep per-segment session roots under the out dir")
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
        print(f"soak-session: cannot create out dir: {exc}", file=sys.stderr)
        return 1

    report = {
        "schema": SCHEMA,
        "status": "failed",
        "duration_s": args.duration,
        "screen_interval_s": args.screen_interval,
        "size": args.size,
        "thresholds": dict(THRESHOLDS),
        "segments": [],
        "failures": [],
        "parked_reason": None,
    }
    weston = None
    try:
        if args.duration < 15.0:
            raise HarnessError("--duration must be >= 15 s")
        if args.screen_interval < 15.0:
            raise HarnessError("--screen-interval must be >= 15 s")
        width, height = parse_size(args.size)
        screens = [s.strip() for s in args.screens.split(",") if s.strip()]
        if not screens:
            raise HarnessError("--screens must list at least one screen")
        playos, playos_cmd, sdk_root = prepare_session(args.playos, args.sdk_root)
        report["playos"] = str(playos)
        report["sdk_root"] = str(sdk_root)
        weston = Weston(out_dir, width, height, args.use_parent_display)
        weston.start()
        report["mode"] = weston.mode
        report["weston_log"] = ("weston.log" if weston.mode == "headless" else None)

        base_env = dict(weston.child_env)
        seg_count = max(1, int(args.duration // args.screen_interval))
        seg_len = args.duration / seg_count
        report["segments_planned"] = seg_count
        for i in range(seg_count):
            screen = screens[i % len(screens)]
            res = _run_segment(args, out_dir, playos_cmd, sdk_root, base_env,
                               weston, i, screen, seg_len, width, height,
                               THRESHOLDS)
            report["segments"].append(res)
            if res["ok"]:
                print(f"PASS {res['index']:02d} {res['screen']}: "
                      f"fps={res['fps_avg']}/{res['fps_last']} p50={res['p50_ms']}ms "
                      f"p95={res['p95_ms']}ms cpu={res['cpu_avg_pct']}% "
                      f"rss={res['rss_baseline_mb']}->{res['rss_max_mb']}MB "
                      f"({res['duration_ms']} ms)")
            else:
                print(f"FAIL {res['index']:02d} {res['screen']}: {res['error']}")
                report["failures"].append(
                    f"{res['index']}:{res['screen']}: {res['error']}")

        passed = [r for r in report["segments"] if r["ok"]]
        growths = [r["rss_growth_mb"] for r in passed
                   if r["rss_growth_mb"] is not None]
        p95s = [r["p95_ms"] for r in passed if r["p95_ms"] is not None]
        fps_vals = [r["fps_last"] for r in passed if r["fps_last"] is not None]
        report["summary"] = {
            "segments": len(report["segments"]),
            "passed": len(passed),
            "max_p95_ms": max(p95s) if p95s else None,
            "max_rss_growth_mb": max(growths) if growths else None,
            "fps_min": min(fps_vals) if fps_vals else None,
            "fps_max": max(fps_vals) if fps_vals else None,
        }
        if report["failures"] or len(passed) != len(report["segments"]):
            report["status"] = "failed"
        else:
            report["status"] = "passed"
        _write_report(out_dir, report)
        if report["status"] == "passed":
            print(f"SOAK: passed ({len(passed)} segments) -> {out_dir}")
            return 0
        print(f"SOAK: failed ({len(report['failures'])} failure(s)) -> {out_dir}")
        return 1
    except Parked as exc:
        report["status"] = "parked"
        report["parked_reason"] = str(exc)
        _write_report(out_dir, report)
        print(f"PARKED: {exc}")
        return 0
    except HarnessError as exc:
        report["failures"].append(str(exc))
        report["status"] = "failed"
        _write_report(out_dir, report)
        print(f"SOAK: failed: {exc}")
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

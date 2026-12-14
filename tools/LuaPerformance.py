"""Measure a single PZ:RE process. Summarize serial captures, including older harness-only logs."""
import argparse
import ctypes
import csv
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import time


def binary_hashes(fork):
    """Identify the actual fixture files. Older captures may lack this evidence."""
    result = {}
    for key, name in (("engine", "pz.exe"), ("launcher", "PZRE-Workshop-Bridge.exe"),
                      ("runtime", "PzreWorkshopRuntime.dll"), ("game", "pz-workshop.exe")):
        try:
            digest = hashlib.sha256()
            with (fork/name).open("rb") as stream:
                for chunk in iter(lambda: stream.read(1024*1024), b""):
                    digest.update(chunk)
        except OSError:
            continue
        result[key+"_sha256"] = digest.hexdigest()
    return result


def native_metrics(process):
    if os.name != "nt":
        return {}
    from ctypes import wintypes as win

    class Memory(ctypes.Structure):
        _fields_ = [("cb", win.DWORD), ("faults", win.DWORD)] + [
            (key, ctypes.c_size_t) for key in ("peak_ws", "ws", "peak_paged", "paged",
                                               "peak_nonpaged", "nonpaged", "commit", "peak_commit")]

    # Read kernel high-water counters while the waited process handle is still open.
    handle = win.HANDLE(int(process._handle))
    mem = Memory()
    mem.cb = ctypes.sizeof(mem)
    measurements = {}
    if ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(mem), mem.cb):
        measurements["peak_working_set_bytes"] = mem.peak_ws
        measurements["peak_commit_bytes"] = mem.peak_commit
    times = [ctypes.c_uint64() for _ in range(4)]
    if ctypes.windll.kernel32.GetProcessTimes(handle, *(ctypes.byref(value) for value in times)):
        measurements["kernel_cpu_ms"] = round(times[2].value / 10000, 2)
        measurements["user_cpu_ms"] = round(times[3].value / 10000, 2)
    return measurements


def engine_metrics(text):
    result = {}
    for name, line in re.findall(r"^harness: time (\w+) (.+)$", text, re.M):
        # The spawn report uses "own_grid ms 123", startup uses "first_frame_ms 123".
        values = re.findall(r"([\w/]+)\s+([0-9]+(?:\.[0-9]+)?)", line.replace(" ms ", "_ms "))
        result[name] = {key: float(value) for key, value in values}
    match = re.search(r"^harness: done, (\d+) frames, .*?chunks (\d+) frames", text, re.M)
    if match:
        result.update(frames=int(match[1]), chunk_wait_frames=int(match[2]))
    return result


def probe_results(text):
    for match in re.finditer(r"^PZRE-COVERAGE (.+?) (ok|fail|unavailable)(?: (.*))?$", text, re.M):
        yield match.groups()


def frame_windows(path, offset, pid):
    """The runtime appends all sessions to one file. Require both new bytes and the current PID."""
    if not path.is_file():
        return []
    with path.open("rb") as stream:
        header = stream.readline().decode("utf-8-sig").strip().split("\t")
        stream.seek(max(stream.tell(), offset))
        lines = stream.read().decode("utf-8", errors="replace").splitlines()
    result = []
    for row in csv.DictReader(lines, fieldnames=header, delimiter="\t", quoting=csv.QUOTE_NONE):
        if row["pid"] != str(pid):
            continue
        result.append({k: float(v) if re.fullmatch(r"\d+(?:\.\d+)?", v or "") else v
                       for k, v in row.items() if k != "pid"})
    return result


def summarize_windows(windows):
    elapsed = sum(row["elapsed_ms"] for row in windows)
    frames = sum(row["frames"] for row in windows)
    if not frames or not elapsed:
        return {}
    stats = {"sampled_frames": int(frames), "sampled_fps": round(frames*1000/elapsed, 2),
             "worst_window_p95_ms": max(row["p95_ms"] for row in windows)}
    for field in ("bridge_frame_ms_per_frame", "lua_events_ms_per_frame", "lua_ui_ms_per_frame"):
        stats[field] = round(sum(row[field]*row["frames"] for row in windows)/frames, 3)
    return stats


def after_warmup(windows):
    # Use whole intervals only. Once the threshold is crossed, keep every
    # subsequent interval, including any later slow or stalled frames.
    frames = 0
    for i, row in enumerate(windows):
        frames += row["frames"]
        if frames >= 300:
            return summarize_windows(windows[i+1:])
    return {}


def run_measured(args, log, *, timeout, **options):
    """Save data even on a timeout or failed run. Never estimate interactive FPS from simulation ticks."""
    data = {"started_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "headless": "-headless" in args, "timed_out": False}
    timing = Path(options.get("cwd", "."))/"workshop-bridge"/"runtime"/"frame-timing.tsv"
    offset = timing.stat().st_size if timing.exists() else 0
    started = time.perf_counter()
    with log.open("xb") as output, subprocess.Popen(args, stdout=output, stderr=subprocess.STDOUT,
                                                  **options) as process:
        try:
            process.wait(timeout=timeout)
        except BaseException as exc:
            data["timed_out"] = isinstance(exc, subprocess.TimeoutExpired)
            process.kill()
            process.wait()
            raise
        finally:
            data.update(wall_ms=round(1000 * (time.perf_counter() - started), 2),
                        returncode=process.returncode, **native_metrics(process))
            # Hash after process exit so the reads don't warm up the timed launch.
            data.update(binary_hashes(Path(options.get("cwd", "."))))
            output.flush()
            data.update(engine_metrics(log.read_text(encoding="utf-8-sig", errors="replace")))
            if not data["headless"]:
                windows = frame_windows(timing, offset, process.pid)
                data["frame_windows"] = windows
                data.update(summarize_windows(windows))
            log.with_suffix(".perf.json").write_text(json.dumps(data, indent=2)+"\n", encoding="utf-8")
    return subprocess.CompletedProcess(args, process.returncode)


def callback_labels(text):
    """Leave raw traces on the test machine. Keep event, source leaf and timings in exports."""
    result = []
    for part in text.split(" | "):
        event, space, rest = part.partition(" ")
        source, sep, timing = rest.partition(" calls=")
        if space and sep and ("/" in source or "\\" in source):
            source = source.replace("\\", "/")
            leaf = source.rsplit("/", 1)[-1]
            part = event + space + leaf + sep + timing
        result.append(part)
    return " | ".join(result)


def summarize(root):
    for log in sorted(root.glob("*/*.log")):
        if log.stem not in ("boot", "create", "reopen"):
            continue
        record = log.with_suffix(".perf.json")
        text = log.read_text(encoding="utf-8-sig", errors="replace")
        data = json.loads(record.read_text(encoding="utf-8")) if record.exists() else engine_metrics(text)
        for window in data.get("frame_windows", []):
            if window.get("top_lua_callbacks"):
                window["top_lua_callbacks"] = callback_labels(window["top_lua_callbacks"])
        checks = list(probe_results(text))
        if checks:
            data["checks_passed"] = sum(status=="ok" for _,status,_ in checks)
            data["checks_unavailable"] = sum(status=="unavailable" for _,status,_ in checks)
            data["failed_checks"] = [{"name": name, "detail": detail} for name,status,detail in checks
                                     if status=="fail"]
            data["checks_failed"] = len(data["failed_checks"])
        profile = log.parent/"profile.tsv"
        if profile.exists():
            data["profile_sha256"] = hashlib.sha256(profile.read_bytes()).hexdigest()
        trace = log.with_suffix(".trace")
        data["traced"] = trace.exists()
        if trace.exists():
            data["trace_bytes"] = trace.stat().st_size
        if data.get("frame_windows"):
            data.update(summarize_windows(data["frame_windows"]))
            data["after_warmup"] = after_warmup(data["frame_windows"])
        status = log.with_suffix(".tsv")
        if status.exists():
            rows = status.read_text(encoding="utf-8-sig", errors="replace").splitlines()
            data["lua_failures"] = sum(r.startswith("lua\t") and "\tfail\t" in r for r in rows)
            data["ready"] = any(r.startswith("done\tready\tok") for r in rows)
        yield {"group": root.name, "profile": log.parent.name, "phase": log.stem, **data}


def write_table(path, runs):
    keys = ["group", "profile", "phase", "traced", "ready", "lua_failures",
            "checks_passed", "checks_failed", "checks_unavailable", "started_utc",
            "wall_ms", "kernel_cpu_ms", "user_cpu_ms", "peak_working_set_bytes", "peak_commit_bytes",
            "frames", "chunk_wait_frames", "startup_ms", "world_data_ms", "spawn_all_ms",
            "sampled_frames", "sampled_fps", "worst_window_p95_ms", "bridge_frame_ms_per_frame",
            "lua_events_ms_per_frame", "lua_ui_ms_per_frame", "profile_sha256",
            "engine_sha256", "launcher_sha256", "runtime_sha256", "game_sha256"]
    with path.open("w", newline="", encoding="utf-8-sig") as output:
        writer = csv.DictWriter(output, fieldnames=keys)
        writer.writeheader()
        for run in runs:
            row = {key: run.get(key) for key in keys[:keys.index("startup_ms")]}
            for key in ("profile", "group"):
                if row[key].lstrip().startswith(("=", "+", "-", "@")):
                    row[key] = "'"+row[key]
            for key in keys:
                if key.endswith("_sha256"):
                    row[key] = run.get(key)
            row["startup_ms"] = run.get("startup", {}).get("total_ms")
            row["world_data_ms"] = run.get("world_data", {}).get("total_ms")
            row["spawn_all_ms"] = run.get("spawn", {}).get("all_ms")
            row.update(run.get("after_warmup", {}))
            writer.writerow(row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--by-run", type=Path, help="CSV with frame stats after the 300-frame warmup")
    parser.add_argument("roots", nargs="+", type=Path)
    args = parser.parse_args()
    runs = [row for root in args.roots for row in summarize(root)]
    if not runs:
        parser.error("No captures found")
    if args.by_run:
        write_table(args.by_run, runs)
    args.out.write_text(json.dumps({"schema": 1,
        "scope": "Process counters cover launch through exit. Frame stats use complete timing intervals. "
                 "The after_warmup and CSV frame stats exclude intervals through frame 300. "
                 "Missing counters or intervals are unmeasured. Loader status is separate from behavior checks.",
        "runs": runs}, indent=2)+"\n", encoding="utf-8")
    print(f"{len(runs)} captures, {sum('wall_ms' in r for r in runs)} with process measurements")

"""One long graphical session on a disposable fork: create a world, run extra Lua probes for a while, save.

Used with tests/ProjectALifeSubsystemProbe.lua to drive Project A-Life's own admin actions one at a time.
Frame timing is on and call tracing off, so the session's timings are usable. Run one game process at a time.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import uuid

from LuaPerformance import run_measured


def sweep(fork, profile, dest, name, seconds, probes, drop, realtime=False, vsync_off=False, callbacks=True,
          mod_profiler=False):
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,22}", name):
        raise ValueError("Supply a fresh alphanumeric world name")
    world = fork/"out"/"harness"/"saves"/name
    if world.exists() or dest.exists():
        raise FileExistsError(name)
    runtime = fork/"workshop-bridge"/"runtime"
    source = runtime/"loaded.tsv"
    rows = profile.read_bytes().decode("utf-8").splitlines()
    if not rows or not rows[0].startswith("pzre-workshop-runtime\t"):
        raise ValueError("Expected a generated PZ:RE runtime profile")
    rows = [r for r in rows if not any(f"\t{stem}\t" in r for stem in drop)]
    for probe in probes:
        probe = probe.resolve(strict=True)
        rows.append(f"lua\t{probe.stem}\t{probe}")
    selected = ("\r\n".join(rows) + "\r\n").encode("utf-8")
    dest.mkdir(parents=True)
    (dest/"profile.tsv").write_bytes(selected)
    script = dest/"create.txt"
    setup = ("vsync off\n" if vsync_off else "") + ("frame_dt real\n" if realtime else "")
    script.write_text(setup + f"save_world {name}\nhour 12\nfog 0\nclouds 0\nwarp 8150.5 11738.5 0\nplay_mode on\n"
                      f"wait {seconds}\nsave\nwait 0.5\n", encoding="ascii")
    snapshot = runtime/("launch-" + uuid.uuid4().hex + ".tsv")
    env = dict(os.environ, PZRE_WORKSHOP_PROFILE=snapshot.name, PZRE_WORKSHOP_FRAME_TIMING="1",
               PZRE_WORKSHOP_NAMED_HARNESS="1",
               PZRE_WORKSHOP_MOD_PROFILER="1" if mod_profiler else "0",
               PZRE_WORKSHOP_FRAME_TIMING_HARNESS="1", PZRE_WORKSHOP_LUA_CALLBACK_TIMING="1" if callbacks else "0")
    for key in ("PZRE_WORKSHOP_LUA_TRACE", "PZRE_WORKSHOP_API_DUMP"):
        env.pop(key, None)
    before = source.stat().st_mtime_ns if source.exists() else None
    try:
        with snapshot.open("xb") as f:
            f.write(selected)
        game = run_measured([str(fork/"pz-workshop.exe"), "-run", str(script)], dest/"create.log",
                            cwd=fork, env=env, timeout=int(seconds) + 300)
    finally:
        snapshot.unlink(missing_ok=True)
    if not source.is_file() or before == source.stat().st_mtime_ns:
        raise RuntimeError("No fresh loaded.tsv for this session")
    shutil.copyfile(source, dest/"create.tsv")
    if mod_profiler:
        report = (runtime/"mod-profile.txt").read_bytes()
        with source.open("rb") as loaded:
            session = loaded.readline().split(b"\t")
        if len(session) < 2 or session[0] != b"session" or not report.partition(b"\n")[0].rstrip().endswith(b" |  PID " + session[1]):
            raise RuntimeError("Wrong profiler session")
        (dest/"mod-profile.txt").write_bytes(report)
    text = (dest/"create.log").read_text(encoding="utf-8-sig", errors="replace")
    if game.returncode or "harness: done" not in text or "Saved Workshop ModData" not in text:
        raise RuntimeError(f"Incomplete session. Inspect {dest/'create.log'}")
    print(f"{name} exited with a save after {seconds} s", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture", required=True, type=Path, help="Disposable PZ:RE install with this selection baked")
    parser.add_argument("--profile", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--world", required=True)
    parser.add_argument("--seconds", type=float, default=250)
    parser.add_argument("--realtime", action="store_true", help="Use the game harness real-time clock")
    parser.add_argument("--vsync-off", action="store_true", help="Request vsync off in the disposable harness session")
    parser.add_argument("--no-callback-timing", action="store_true", help="Collect frame and phase times without per-callback profiling")
    parser.add_argument("--mod-profiler", action="store_true", help="Collect a per-mod report independently of raw callback timing")
    parser.add_argument("--probe", type=Path, action="append", default=[], help="Extra Lua probe for this session")
    parser.add_argument("--drop", action="append", default=["ProjectALifeInteractionProbe"],
                        help="Lua stem in the profile to leave out (default: the scripted interaction probe)")
    args = parser.parse_args()
    sweep(args.fixture.resolve(), args.profile.resolve(), args.out.resolve()/args.world, args.world, args.seconds,
          args.probe, args.drop, args.realtime, args.vsync_off, not args.no_callback_timing, args.mod_profiler)

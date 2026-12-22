"""Check physical Bandits V2 in two processes on a disposable graphical fork."""
from argparse import ArgumentParser
import os
from pathlib import Path
import re
import shutil
import sys
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from LuaPerformance import run_measured
from LuaSweep import sweep


def verify(dest, phase, combat=False):
    log = (dest / (phase + ".log")).read_text(encoding="utf8", errors="replace")
    rows = (dest / (phase + ".tsv")).read_text(encoding="utf8", errors="replace").splitlines()
    errors = [r for r in rows if r.startswith("lua\t") and "\tfail\t" in r]
    if errors or "PZ: RE Lua UI " in log or "harness: done" not in log or "Saved Workshop ModData" not in log:
        raise RuntimeError(errors[:5] or f"Incomplete {phase}")
    if combat:
        if "BANDIT-MELEE health=" not in log:
            raise RuntimeError("No melee damage")
        print("Directed melee damage check passed")
        return
    if phase == "reopen" and f"harness: loaded {dest.name} (" not in log:
        raise RuntimeError("Wrong world on reload")
    label = "create" if phase == "create" else "reload"
    samples = re.findall(rf"BANDIT-WORLD {label} tick=\d+ linked=3 active=3 dressed=3 jobs=(\d+) moved=(\d+)", log)
    if not samples or not any(int(jobs) == 3 for jobs, _ in samples):
        raise RuntimeError(f"Missing linked, active and dressed actors with tasks in {phase}")
    if phase == "create" and not any(int(m) > 0 for _, m in samples):
        raise RuntimeError("No actor moved")
    print(phase, "three linked actors, active, dressed, tasks observed, moved", max(int(m) for _, m in samples))


def reopen(fork, dest):
    runtime = fork / "workshop-bridge/runtime"
    launch = runtime / f"launch-{uuid.uuid4().hex}.tsv"
    script = dest / "reopen.txt"
    script.write_text("vsync off\nframe_dt real\nhour 12\nplay_mode on\nwait 10\nsave\nwait 0.5\n", encoding="ascii")
    env = dict(os.environ, PZRE_WORKSHOP_PROFILE=launch.name, PZRE_WORKSHOP_NAMED_HARNESS="1",
               PZRE_WORKSHOP_FRAME_TIMING="1", PZRE_WORKSHOP_FRAME_TIMING_HARNESS="1",
               PZRE_WORKSHOP_LUA_CALLBACK_TIMING="0", PZRE_WORKSHOP_MOD_PROFILER="0")
    try:
        with launch.open("xb") as f:
            f.write((dest / "profile.tsv").read_bytes())
        game = run_measured([str(fork / "pz-workshop.exe"), "-world", dest.name, "-run", str(script)],
                            dest / "reopen.log", timeout=240, cwd=fork, env=env)
        game.check_returncode()
        shutil.copyfile(runtime / "loaded.tsv", dest / "reopen.tsv")
    finally:
        launch.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path)
    parser.add_argument("profile", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--combat", action="store_true", help="Also check damage in a second fresh world")
    args = parser.parse_args()
    fork = args.fork.resolve(strict=True)
    dest = args.out.resolve()
    sweep(fork, args.profile, dest, dest.name, 10, [Path(__file__).with_name("BanditsWorldProbe.lua")],
          [], realtime=True, vsync_off=True, callbacks=False)
    verify(dest, "create")
    reopen(fork, dest)
    verify(dest, "reopen")
    if args.combat:
        other = dest.with_name(dest.name + "Melee")
        sweep(fork, args.profile, other, other.name, 10, [Path(__file__).with_name("BanditsCombatProbe.lua")],
              [], realtime=True, vsync_off=True, callbacks=False)
        verify(other, "create", combat=True)

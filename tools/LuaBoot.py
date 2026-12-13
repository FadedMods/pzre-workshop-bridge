"""Capture one or more prepared profiles serially on a disposable, windowless PZ:RE install."""

import argparse
import math
import os
from pathlib import Path
import shutil
import subprocess
import uuid
from LuaPerformance import run_measured


def verify_checks(log, required):
    lines = log.splitlines()
    for name in required:
        prefix = f"PZRE-COVERAGE {name} "
        results = [line[len(prefix):].split() for line in lines if line.startswith(prefix)]
        if len(results) != 1 or not results[0] or results[0][0] != "ok":
            raise RuntimeError(f"Missing, duplicate or failed Lua check {name!r}: {results}")


def capture(fork, profile, destination, probes=(), seconds=0.25, required=()):
    runtime = fork/"workshop-bridge"/"runtime"
    source = runtime/"loaded.tsv"
    script = fork/"pz-workshop.exe"
    if not script.is_file() or not profile.is_file():
        raise FileNotFoundError(f"Missing test launcher {script} or prepared profile {profile}")
    destination.mkdir(parents=True)
    selected = profile.read_bytes()
    if not selected.startswith(b"pzre-workshop-runtime\t"):
        raise ValueError("Expected a generated PZ:RE runtime profile")
    for probe in probes:
        probe=probe.resolve(strict=True)
        if probe.suffix.lower()!=".lua" or any(c in str(probe) for c in "\t\r\n"):
            raise ValueError(f"Expected a Lua probe path: {probe}")
        selected=selected.rstrip(b"\r\n")+f"\nlua\t{probe.stem}\t{probe}\n".encode("utf-8")
    (destination/"profile.tsv").write_bytes(selected)
    commands = destination/"boot.txt"
    commands.write_text(f"wait {seconds}\n", encoding="ascii")
    snapshot = runtime/("launch-"+uuid.uuid4().hex+".tsv")
    environment = dict(os.environ, PZRE_WORKSHOP_PROFILE=snapshot.name,
                       PZRE_WORKSHOP_API_DUMP=str(destination/"api.tsv"),
                       PZRE_WORKSHOP_LUA_TRACE=str(destination/"boot.trace"))
    before = source.stat().st_mtime_ns if source.exists() else None
    try:
        with snapshot.open("xb") as f:
            f.write(selected)
        game = run_measured([str(script), "-headless", "-run", str(commands)], destination/"boot.log",
                            cwd=fork, env=environment, timeout=360,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    finally:
        snapshot.unlink(missing_ok=True)
    if not source.is_file() or source.stat().st_mtime_ns==before:
        raise RuntimeError("No fresh loaded.tsv for this run")
    shutil.copyfile(source,destination/"boot.tsv")
    log = (destination/"boot.log").read_text(encoding="utf-8-sig",errors="replace")
    rows = source.read_text(encoding="utf-8-sig",errors="replace").splitlines()
    if game.returncode or "harness: done" not in log or not any(r.startswith("done\tready\tok") for r in rows):
        raise RuntimeError(f"Incomplete boot. See {destination/'boot.log'}")
    verify_checks(log, required)
    failed = [r for r in rows if r.startswith("lua\t") and "\tfail\t" in r]
    print(f"{destination.name} completed with {len(failed)} Lua failure rows")
    return len(failed)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--fixture", required=True, type=Path, help="Disposable fork with this profile's baked assets")
    p.add_argument("--out", required=True, type=Path, help="Output folder. Each capture gets a new subfolder.")
    p.add_argument("--fail-on-lua-errors",action="store_true")
    p.add_argument("--require-check",action="append",default=[],help="Require one successful named PZRE-COVERAGE probe result")
    p.add_argument("--probe",type=Path,action="append",default=[],help="Extra Lua test file in the disposable snapshot")
    p.add_argument("--seconds",type=float,default=0.25,help="Simulation time per boot")
    p.add_argument("profiles",type=Path,nargs="+",help="Prepared profile.tsv paths in uniquely named directories")
    args=p.parse_args()
    if not math.isfinite(args.seconds) or not 0 < args.seconds <= 180:
        p.error("Expected a simulation duration up to 180 seconds")
    failures=0
    for profile in args.profiles:
        failures+=capture(args.fixture.resolve(),profile.resolve(),args.out.resolve()/profile.resolve().parent.name,
                          args.probe,args.seconds,args.require_check)
    if failures and args.fail_on_lua_errors:
        raise SystemExit(1)


if __name__=="__main__":
    main()

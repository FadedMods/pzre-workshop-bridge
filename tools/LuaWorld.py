"""Replay prepared actor or A-Life profiles one process at a time on a disposable fork."""
import argparse
import os
from pathlib import Path
import re
import shutil
from LuaPerformance import run_measured
import uuid

from LuaBoot import verify_checks

CREATE = """save_world {name}
hour 12
fog 0
clouds 0
warp 8150.5 11738.5 0
play_mode on
wait 1
vehicle CarNormal 8158.5 11738.5 0
wait 21
loot
wait 1
warp 8146.5 11735.5 0
wait 2
loot
wait 1
save
wait 0.5
"""
REOPEN = """warp 8150.5 11738.5 0
play_mode on
wait 29
save
wait 0.5
"""


ACTOR = """hour 12
warp 8066.5 11711.5 0
play_mode on
wait 1
{vehicle}wait 3
warp 8494.5 11560.5 0
wait 6
save
wait 1
"""


def capture(fork, profile, dest, name, actors=False, timing_only=False, armor=False):
    runtime = fork/"workshop-bridge"/"runtime"
    source = runtime/"loaded.tsv"
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,22}",name):
        raise ValueError("Supply a fresh alphanumeric fixture world name")
    world = fork/"out"/"harness"/"saves"/name
    if world.exists():
        raise FileExistsError(world)
    probe = Path(__file__).resolve().parents[1]/"tests"/"LuaTerrainProbe.lua"
    selected = profile.read_bytes()
    expected = b"WorkshopActorProbe" if actors else b"ProjectALifeInteractionProbe"
    if armor:
        if actors or b"\nactive\tArmorPk2" not in selected:
            raise ValueError("Armor checks require a prepared ArmorPk2 profile")
        expected = b"ArmorPackProbe"
        probe = probe.with_name("ArmorPackProbe.lua")
        selected = selected.rstrip(b"\r\n")+f"\nlua\tArmorPackProbe\t{probe}\n".encode("utf-8")
    if not selected.startswith(b"pzre-workshop-runtime\t") or b"\nlua\t"+expected+b"\t" not in selected:
        raise ValueError(f"Expected a prepared profile with {expected.decode()}")
    if armor:
        play = "hour 12\nwarp 8150.5 11738.5 0\nplay_mode on\nwait 8\nsave\nwait 1\n"
        create, reopen = f"save_world {name}\n" + play, play
    elif actors:
        create=f"save_world {name}\n"+ACTOR.format(vehicle="vehicle CarNormal 8071.5 11711.5 0\n")
        reopen=ACTOR.format(vehicle="")
    else:
        create, reopen = CREATE.format(name=name), REOPEN
        selected = selected.rstrip(b"\r\n")+f"\nlua\tLuaTerrainProbe\t{probe}\n".encode("utf-8")
    dest.mkdir(parents=True)
    (dest/"profile.tsv").write_bytes(selected)
    for phase, commands, flags in [
            ("create", create, []), ("reopen", reopen, ["-world", name])]:
        if phase=="reopen" and not any(world.glob("slot*.pzsv.cbor")):
            raise RuntimeError(f"Expected a saved world in {world}")
        snapshot = runtime/("launch-"+uuid.uuid4().hex+".tsv")
        env = dict(os.environ, PZRE_WORKSHOP_PROFILE=snapshot.name,
                   PZRE_WORKSHOP_NAMED_HARNESS="1",
                   PZRE_WORKSHOP_FRAME_TIMING="1", PZRE_WORKSHOP_FRAME_TIMING_HARNESS="1",
                   PZRE_WORKSHOP_LUA_CALLBACK_TIMING="1",
                   PZRE_WORKSHOP_LUA_TRACE=str(dest/(phase+".trace")))
        env.pop("PZRE_WORKSHOP_API_DUMP",None)
        if timing_only:
            env.pop("PZRE_WORKSHOP_LUA_TRACE",None)
        elif phase=="create":
            env["PZRE_WORKSHOP_API_DUMP"]=str(dest/"api.tsv")
        script = dest/(phase+".txt")
        script.write_text(commands,encoding="ascii")
        before = source.stat().st_mtime_ns if source.exists() else None
        log = dest/(phase+".log")
        try:
            with snapshot.open("xb") as f:
                f.write(selected)
            game = run_measured([str(fork/"pz-workshop.exe"),*flags,"-run",str(script)], log,
                                cwd=fork, env=env, timeout=420)
        finally:
            snapshot.unlink(missing_ok=True)
        if not source.is_file() or before==source.stat().st_mtime_ns:
            raise RuntimeError(f"No fresh status for {phase}")
        shutil.copyfile(source,dest/(phase+".tsv"))
        text = log.read_text(encoding="utf-8-sig",errors="replace")
        if game.returncode or "harness: done" not in text or "Saved Workshop ModData" not in text:
            raise RuntimeError(f"Incomplete process. Inspect {log}")
        if "not enough memory" in text.casefold():
            raise RuntimeError(f"Memory exhaustion. Inspect {log}")
        if phase=="reopen" and f"harness: loaded {name} (" not in text:
            raise RuntimeError(f"Wrong world loaded. Inspect {log}")
        print(f"{name} {phase} exited with a save",flush=True)
    if armor:
        for phase, action in (("create","created"), ("reopen","restored")):
            log = (dest/(phase+".log")).read_text(encoding="utf-8",errors="replace")
            rows = (dest/(phase+".tsv")).read_text(encoding="utf-8",errors="replace")
            if re.search(r"^lua\t.*\tfail\t",rows,re.M) or "PZRE-ARMOR fail" in log:
                raise RuntimeError(f"Armor Lua failures in {phase}")
            for check in ("catalog","inventory","optics","defense","wear","snapshot","measure","power","room","layout",action):
                if "PZRE-ARMOR ok "+check+" " not in log:
                    raise RuntimeError(f"Missing {check} in {phase}")
        return
    if not actors:
        for phase in ("create","reopen"):
            verify_checks((dest/(phase+".log")).read_text(encoding="utf-8",errors="replace"),
                          ["terrain", "grants "+phase, "event attribution"])
    from WorkshopRunReport import summarize
    summarize(dest,require_actors=actors,require_interactions=not actors)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture",required=True,type=Path,help="Disposable PZ:RE install with this selection baked")
    parser.add_argument("--profile",required=True,type=Path)
    parser.add_argument("--out",required=True,type=Path)
    parser.add_argument("--world",required=True)
    parser.add_argument("--armor",action="store_true")
    parser.add_argument("--actors",action="store_true",help="Exercise the native WorkshopActorProbe instead of Project A-Life")
    parser.add_argument("--timing-only",action="store_true",
                        help="Keep frame and Lua callback timers, disable call tracing and API dumps. Exclude from the coverage index.")
    args=parser.parse_args()
    capture(args.fixture.resolve(),args.profile.resolve(),args.out.resolve()/args.world,args.world,args.actors,
            args.timing_only,args.armor)

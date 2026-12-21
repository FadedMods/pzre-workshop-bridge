"""Run one visible disposable mixed-profile field observation, retaining raw logs and timing."""
import argparse
import os
from pathlib import Path
import re
import shutil
import uuid
from LuaPerformance import run_measured

def observe(fork, profile, dest, name, control, night):
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,22}",name):
        raise ValueError(name)
    runtime=fork/"workshop-bridge"/"runtime"
    if (fork/"out"/"harness"/"saves"/name).exists():
        raise FileExistsError(name)
    dest.mkdir(parents=True)
    probe=Path(__file__).resolve().parents[1]/"tests"/"ArmorFieldProbe.lua"
    selected=profile.read_bytes()
    if b"\nactive\tArmorPk2" not in selected:
        raise ValueError("No ArmorPk2 profile")
    selected=selected.rstrip(b"\r\n")+b"\n"
    if control:
        mode=dest/"ArmorControl.lua"
        mode.write_text("ARMOR_CONTROL=true\n",encoding="ascii")
        selected+=f"lua\tArmorControl\t{mode}\n".encode()
    selected+=f"lua\tArmorFieldProbe\t{probe}\n".encode()
    (dest/"profile.tsv").write_bytes(selected)
    script=dest/"field.txt"
    start_hour=1 if night else 12
    script.write_text(f"""hour {start_hour}
clock run
save_world {name}
fog 0
clouds 0
warp 8071.5 11711.5 0
play_mode on
wait 2
capture_window {name}start.png
wait 2
capture_window {name}dark.png
wait 3
capture_window {name}on.png
wait 4
capture_window {name}off.png
loot
wait 6
capture_window {name}fight.png
wait 4
loot
warp 8494.5 11560.5 0
wait 4
loot
warp 8146.5 11735.5 0
wait 4
loot
save
wait 1
""",encoding="ascii")
    snapshot=runtime/("launch-"+uuid.uuid4().hex+".tsv")
    env=dict(os.environ,PZRE_WORKSHOP_PROFILE=snapshot.name,
             PZRE_WORKSHOP_FRAME_TIMING="1",PZRE_WORKSHOP_FRAME_TIMING_HARNESS="1",
             PZRE_WORKSHOP_LUA_CALLBACK_TIMING="1")
    log=dest/"field.log"
    source=runtime/"loaded.tsv"
    before=source.stat().st_mtime_ns if source.exists() else None
    try:
        with snapshot.open("xb") as f:
            f.write(selected)
        game=run_measured([str(fork/"pz-workshop.exe"),"-run",str(script)],log,cwd=fork,env=env,timeout=300)
    finally:
        snapshot.unlink(missing_ok=True)
    if source.is_file() and source.stat().st_mtime_ns!=before:
        shutil.copyfile(source,dest/"field.tsv")
    text=log.read_text(encoding="utf-8",errors="replace")
    if game.returncode or "harness: done" not in text or not (dest/"field.tsv").exists():
        raise RuntimeError(f"Field run incomplete, inspect {log}")
    print("Observation complete. Review captures, failures and actual attack and loot events separately.")

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    for key in ("fixture","profile","out"):
        parser.add_argument("--"+key,required=True,type=Path)
    parser.add_argument("--world",required=True)
    parser.add_argument("--control",action="store_true")
    parser.add_argument("--night",action="store_true")
    args=parser.parse_args()
    observe(args.fixture.resolve(),args.profile.resolve(),args.out.resolve()/args.world,args.world,args.control,args.night)

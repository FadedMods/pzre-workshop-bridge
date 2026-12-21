"""Check native events from a matched pair of ArmorField runs. No inference from Lua stats."""
import re
import sys
from pathlib import Path

def read(directory):
    path=Path(directory)
    log=(path/"field.log").read_text(encoding="utf-8",errors="replace")
    rows=(path/"field.tsv").read_text(encoding="utf-8",errors="replace")
    for marker in ("harness: done","ARMOR-FIELD ok bindings","ARMOR-FIELD ok attacker"):
        if marker not in log:
            raise ValueError(f"{path}: missing {marker}")
    if "ISCharacterScreen.render:" in log or re.search(r"^lua\t[^\n]*ArmorPk2[^\n]*\tfail\t",rows,re.M):
        raise ValueError(f"{path}: Armor Pack or character screen failure")
    for method in ("getDir","getSafety","isTimedActionInstant","resetModelNextFrame"):
        if "translate\t"+method+"\tfail\t" in rows:
            raise ValueError(f"{path}: unbound {method}")
    return log

def compare(equipped,control):
    a,b=read(equipped),read(control)
    if "ARMOR-FIELD ok Wolf_Jacket" not in a or "ARMOR-FIELD ok Wolf_Jacket" in b:
        raise ValueError("Expected equipped and control trials in that order")
    # Newer catalogs report the item's display name in native damage events.
    if not re.search(r"^harness: clothing hole (?:APK_Wolf_Jacket|Hound Wolf Squad's Jacket) +condition \d+ \(-[1-9]\d*\)", a, re.M):
        raise ValueError("No jacket damage event")
    matches=[]
    for kind,body,step in re.findall(r"stopped by the clothes (\w+) (\w+) +health [\d.]+ +step (\d+)",a):
        if re.search(r"^harness: bite zombie .*?attackers 1 +"+kind+" "+body+r" [\d.]+ +health [\d.]+ +step "+step+"$",b,re.M):
            matches.append((kind,body,step))
    if not matches:
        raise ValueError("No matching unblocked injury in control")
    drops=set(re.findall(r"^ARMOR-FIELD loot .+ (Base\.APK_\w+)$",a,re.M))
    if not drops:
        raise ValueError("No APK item observed in a filled world container")
    print("Matched prevented injuries",matches)
    print("Observed world loot",sorted(drops))

def verify_night(directory):
    log=read(directory)
    for marker in ("ARMOR-FIELD ok character ", "ARMOR-FIELD ok vision running=true flag=true",
                   "ARMOR-FIELD ok vision running=false flag=false"):
        if marker not in log:
            raise ValueError("Missing "+marker)
    lighting={}
    for key in ("dark","on","off"):
        result=re.search(r"^harness: light \S+"+key+r"\.png .*?ambient ([\d.]+) +night ([\d.]+)",log,re.M)
        if not result or float(result[2]) < 0.5:
            raise ValueError("No nighttime render for "+key)
        lighting[key]=float(result[1])
    if lighting["on"]<=max(lighting["dark"],lighting["off"]) or abs(lighting["dark"]-lighting["off"])>0.05:
        raise ValueError(f"Inconsistent lighting {lighting}")
    print("Nighttime ambient",lighting)

if __name__=="__main__":
    compare(*sys.argv[1:3])
    if len(sys.argv)>3:
        verify_night(sys.argv[3])

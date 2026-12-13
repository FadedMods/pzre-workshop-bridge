"""Summarize paired PZ:RE create/reopen harness captures without distributing game files or local paths."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re


def read(path):
    return path.read_text(encoding="utf-8-sig", errors="replace")


def tsv(path):
    for line in read(path).splitlines():
        if line:
            yield line.split("\t")


def phase(folder, name, roots, stock, allow_early_save=False):
    log = read(folder / (name + ".log"))
    report = list(tsv(folder / (name + ".tsv")))
    counts = Counter((row[0], row[2]) for row in report if len(row) >= 3)
    finished = "harness: done" in log
    early_save = (allow_early_save and "Lua session closed after the final save" in log and
                  "harness: saved" in log and (name=="create" or "Read Workshop ModData" in log))
    if not counts["done", "ok"] or not (finished or early_save) or "Saved Workshop ModData" not in log:
        raise ValueError(f"{folder.name}/{name} did not finish a Workshop save")
    errors, seen, java = Counter(), set(), set()
    for kind, source, status, *_ in report:
        if kind == "java" and status == "fail":
            java.add(source)
        if kind != "lua":
            continue
        path = source.casefold().replace("/", "\\")
        owner = next((ident for root, ident in roots if root in path), None)
        if owner:
            seen.add(owner)
        if status == "fail":
            errors[owner or ("stock" if stock and stock in path else "other")] += 1
    result = {
        "harness_complete": finished,
        "early_clean_save": not finished and early_save,
        "mods_with_lua_rows": len(seen),
        "lua_failure_rows": counts["lua", "fail"],
        "coverage_checks": [line[len("PZRE-COVERAGE "):] for line in log.splitlines()
                            if line.startswith("PZRE-COVERAGE ")],
        "lua_failures_by_source": dict(sorted(errors.items())),
        "ui_diagnostics_by_callback": dict(sorted(Counter(re.findall(
            r"^PZ: RE Lua UI ([\w.]+): ", log, re.M)).items())),
        "java_ok_rows": counts["java", "ok"],
        "java_failures": sorted(java),
        "unbound_translations": counts["translate", "fail"],
        "api_fallback_rows": sum(1 for row in report if row[0] == "api-fallback"),
        "observed_probes": sorted(set(re.findall(
            r"^(PZRE-(?:INSTANCES|META|ACTOR) [^\r\n]+|8e26 (?:vehicle|grid) probe passed)", log, re.M))),
    }
    fills = re.findall(r"PZRE-PROBE fills@\d+ (\d+)", log)
    if fills:
        result["observed_container_fills"] = max(map(int, fills))
    if "ProjectALifeNPCs" in seen:
        catalog = re.search(r"PZRE-ALIFE ticking factions=(\d+) profiles=(\d+)", log)
        saves = re.findall(r"PZRE-ALIFE save started=true ticks=(\d+) faults=(\d+)", log)
        if not catalog or not saves:
            raise ValueError(f"{folder.name}/{name} lacks ProjectALifeProbe progression or save evidence")
        result["project_a_life"] = {
            "factions": int(catalog[1]), "profiles": int(catalog[2]),
            "last_save_ticks": int(saves[-1][0]), "runtime_faults": int(saves[-1][1]),
            "shell_creation_rollbacks": len(re.findall(r"spawn_rollback .*reason=shell_not_created", log)),
        }
    return result


def npc_evidence(folder, phases, strict, reload_name="reopen"):
    """Check identity across processes. A-Life parks bodies and assigns fresh native IDs."""
    cast = {}
    changes = {}
    for name in ("create", reload_name):
        log = read(folder / (name + ".log"))
        entries = re.findall(r"^PZRE-NPC enter uid=(\S+) profile=(\S+) gen=(\d+) id=(\d+) "
                             r"x=(\S+) y=(\S+) hp=(\S+) items=(\d+) skin=(\S+) hand=(\S+)", log, re.M)
        saves = re.findall(r"^PZRE-NPC save seen=(\d+) moved=(\d+) updates=(\d+) remaining=(\d+)", log, re.M)
        cast[name] = {entry[0]: entry for entry in entries}
        event = "marked" if name == "create" else "restored"
        suffix = "" if name == "create" else " carried=1"
        changes[name] = re.findall(rf"^PZRE-NPC {event} uid=(\S+) hp=(\S+){suffix}$", log, re.M)
        info = phases[name]["project_a_life"]
        info.update({
            "bound_npcs": len(cast[name]),
            "moved_one_tile": len(set(re.findall(r"^PZRE-NPC moved uid=(\S+)", log, re.M))),
            "occupied_square_outside_loaded_terrain": len(set(re.findall(r"^PZRE-NPC outside uid=(\S+)", log, re.M))),
            "equipped_on_entry": sum(row[9] != "empty" for row in entries),
            "owned_update_callbacks": int(saves[-1][2]) if saves else 0,
            "bodies_left_after_parking": max((int(row[3]) for row in saves), default=None),
            "lost_bindings": len(re.findall(r"\[ALIFE-LIFECYCLE\] lost uid=", log)),
            "spawn_rollbacks": len(re.findall(r"\[ALIFE-LIFECYCLE\] spawn_rollback ", log)),
            "parking_errors": log.count("save_park_failed"),
        })
        if strict and (not entries or not saves or not info["moved_one_tile"] or not info["owned_update_callbacks"]
                       or info["bodies_left_after_parking"] or info["lost_bindings"] or info["spawn_rollbacks"]
                       or info["parking_errors"] or info["runtime_faults"] or phases[name]["lua_failure_rows"]):
            raise ValueError(f"{folder.name}/{name} failed NPC progression, binding, movement or parking checks: {info}")
    before, after = cast["create"], cast[reload_name]
    matched = [uid for uid in before.keys() & after.keys()
               if before[uid][1] == after[uid][1] and int(after[uid][2]) > int(before[uid][2])]
    marker = changes["create"]
    restored = len(marker) == 1 and marker == changes[reload_name] and marker[0][0] in matched
    if strict and (not restored or len(matched) != len(before)):
        raise ValueError(f"{folder.name}/{reload_name} failed cross-process NPC identity, health or carried-item checks")
    return {"same_uid_and_profile_new_generation": len(matched),
            "same_skin": sum(before[k][8] == after[k][8] for k in matched),
            "same_hand_item": sum(before[k][9] == after[k][9] for k in matched),
            "marked_health_and_one_carried_item_restored": restored}


def actor_evidence(folder, phases, strict):
    required = {
        "create": {"PZRE-ACTOR created and swapped", "PZRE-ACTOR moved and held"},
        "reopen": {"PZRE-ACTOR retained square and occupancy beyond loaded terrain",
                   "PZRE-ACTOR restored identity, control, health, position and ModData"},
    }
    passed = True
    for name, expected in required.items():
        missing = expected.difference(phases[name]["observed_probes"])
        if missing or phases[name]["lua_failure_rows"]:
            if strict:
                raise ValueError(f"{folder.name}/{name} has Lua failures or missing actor probes: {sorted(missing)}")
            passed = False
    return passed


def interaction_evidence(folder, phases, strict):
    required = {"arrival", "prepare", "entrance", "fit", "visibility", "conversation", "boundary",
                "strike", "board", "route", "drive", "exit"}
    result = {}
    driven_id = None
    for name in ("create", "reopen"):
        log = read(folder / (name + ".log"))
        rows = re.findall(r"^PZRE-INTERACT (\w+) (ok|fail) (.*)$", log, re.M)
        passed = {k: detail for k, status, detail in rows if status == "ok"}
        missing = (required | ({"restored"} if name == "reopen" else set())).difference(passed)
        failures = [key for key, status, _ in rows if status == "fail"]
        metrics = {}
        for component, field in (("talk", "heard"), ("talk", "answered"), ("speech", "drawn"), ("bubbles", "shown")):
            values = re.findall(rf"^PZRE-INTERACT {component} .*\b{field}=(\d+)", log, re.M)
            metrics[field] = max(map(int, values), default=0)
        damage = passed.get("strike", "").split(" -> ")
        if len(damage) != 2 or not float(damage[0]) > float(damage[1]):
            failures.append("damage")
        vehicle_id = passed.get("drive", "").partition(" at ")[0]
        if name == "create":
            driven_id = vehicle_id
        elif not vehicle_id or vehicle_id != driven_id or passed.get("restored") != driven_id:
            failures.append("vehicle identity")
        phase = phases[name]
        if (phase.get("project_a_life", {}).get("runtime_faults") != 0 or
                phase["lua_failures_by_source"].get("ProjectALifeNPCs") or
                re.search(r"Cannot install (?:player support|zombie inventory|vehicle control)|"
                          r"ProjectALifeInteractionProbe\.lua:\d+: ", log)):
            failures.append("runtime")
        failures.extend(field for field, count in metrics.items() if not count)
        result[name] = dict(observed=passed, speech=metrics, missing=sorted(missing), failures=failures)
        if strict and (missing or failures):
            raise ValueError(f"{folder.name}/{name} interaction failures {failures}, missing {sorted(missing)}")
    return result


def summarize(folder, require_npcs=False, require_actors=False, require_interactions=False, allow_early_save=False):
    profile = list(tsv(folder / "profile.tsv"))
    roots = sorted(((row[2].casefold().replace("/", "\\") + "\\", row[1])
                    for row in profile if row[0] == "mod-root"), key=lambda pair: -len(pair[0]))
    stock = next((row[1].casefold().replace("/", "\\") for row in profile if row[0] == "stock-lua"), None)
    config = read(folder / "configure.log") if (folder / "configure.log").is_file() else None
    result = {
        "capture": folder.name,
        "profile_sha256": hashlib.sha256((folder / "profile.tsv").read_bytes()).hexdigest(),
        "active": [row[1] for row in profile if row[0] == "active"],
        "configuration_reported_failure": "failed" in config.casefold() if config is not None else None,
        **{name: phase(folder, name, roots, stock, allow_early_save) for name in ("create", "reopen")},
    }
    if any(row[:2] == ["lua", "ProjectALifeInteractionProbe"] for row in profile):
        result["interactions"] = interaction_evidence(folder, result, require_interactions)
    if any(row[:2] == ["lua", "ProjectALifePersistenceProbe"] for row in profile):
        result["npc_reload"] = npc_evidence(folder, result, require_npcs)
        for log in sorted(folder.glob("reopen[0-9]*.log")):
            if log.stem[6:].isdigit():
                result[log.stem] = phase(folder, log.stem, roots, stock)
                result["npc_reload" + log.stem[6:]] = npc_evidence(folder, result, require_npcs, log.stem)
    if any(row[:2] == ["lua", "WorkshopActorProbe"] for row in profile):
        result["actor_checks_passed"] = actor_evidence(folder, result, require_actors)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+", help="Folder with profile.tsv, configure.log, create/reopen .tsv and .log")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--require-npcs", action="store_true",
                        help="Require the A-Life NPC persistence probe to pass in every A-Life capture")
    parser.add_argument("--require-actors", action="store_true",
                        help="Require movement, occupancy outside loaded terrain and reload in each actor capture")
    parser.add_argument("--require-interactions", action="store_true",
                        help="Require A-Life conversation, damage and vehicle results on create and reload")
    parser.add_argument("--include-early-saves", action="store_true",
                        help="Also report clean quit saves before the harness finished, marked incomplete")
    args = parser.parse_args()
    captures = [summarize(folder, args.require_npcs, args.require_actors, args.require_interactions, args.include_early_saves)
                for folder in args.captures]
    if args.require_interactions and not any("interactions" in capture for capture in captures):
        parser.error("--require-interactions needs a ProjectALifeInteractionProbe capture")
    if args.require_npcs and not any("npc_reload" in capture for capture in captures):
        parser.error("--require-npcs needs an A-Life capture")
    if args.require_actors and not any("actor_checks_passed" in capture for capture in captures):
        parser.error("--require-actors needs a WorkshopActorProbe capture")
    body = json.dumps({
        "scope": "Lua failure rows come from loaded.tsv. UI diagnostics are counted separately from the game log. Zero failures alone do not prove feature compatibility.",
        "captures": captures,
    }, indent=2)
    if args.out:
        args.out.write_text(body + "\n", encoding="utf-8")
    else:
        print(body)

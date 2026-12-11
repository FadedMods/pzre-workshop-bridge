"""Exercise the packaged runtime on a disposable PZ: RE installation."""

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import tempfile
import time
import uuid
import zipfile
from collections import Counter
from pathlib import Path


REPO = Path(__file__).resolve().parents[1]
INSTALLER = REPO / "dist" / "PZRE-Workshop-Bridge.exe"
TOWN_LAYOUTS = {"de755460d", "ef4deb575"}
PINNED_EF4 = "a1555d25cfcfb74b077e9b3689cb94f7a2881f3e5002b76314be9ab21e6ef8b0"


def run(program, *args, cwd=REPO, timeout=50, retry_reopen=False):
    for attempt in range(2 if retry_reopen else 1):
        result = subprocess.run(
            [str(program), *map(str, args)],
            cwd=cwd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
        if not retry_reopen or attempt or result.returncode != 0xCFFFFFFF:
            break
        print("Graphical harness exited with 0xcfffffff during reopen. Retrying from the saved world.", flush=True)
    if result.returncode:
        raise RuntimeError(f"{program}: exit {result.returncode:#x}\n{result.stdout}")
    return result.stdout


def clone(source, target, graphical=False):
    target.mkdir()
    for filename in ["pz.exe", "SDL2.dll"]:
        shutil.copy2(source / filename, target / filename)
    shutil.copytree(source / "pzre", target / "pzre")
    if graphical:
        shutil.copytree(source / "spv", target / "spv")
    for child in (source / "data").iterdir():
        destination = target / "data" / child.name
        if child.is_dir() and child.name != "sound":
            shutil.copytree(child, destination)
        elif child.is_file():
            destination.parent.mkdir(exist_ok=True)
            shutil.copy2(child, destination)
    sound = target / "data" / "sound"
    sound.mkdir()
    for file in (source / "data" / "sound").glob("*.txt"):
        shutil.copy2(file, sound / file.name)


def sha(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def stage_source_linked_workshop(fork, image):
    receipt = json.loads(image.with_suffix(".build.json").read_text(encoding="utf-8"))
    hooks = receipt["workshop_source"]
    fingerprint = sha(image)
    if (fingerprint != receipt["candidate_sha256"] or receipt["source_overlay"]["remaining_entries"] != 0
            or hooks["verified_hook_sites"] != hooks["verified_code_fixups"]):
        raise ValueError("The Workshop candidate needs its complete source-link build receipt")
    if sha(fork / "pz.exe") != PINNED_EF4:
        raise ValueError("The source-linked Workshop image needs the pinned ef4deb575 installation")
    run(INSTALLER, "runtime-install", "--fork", fork)
    launcher = fork / "pz-workshop.exe"
    runtime = "PzreWorkshopRuntime.dll"
    if sha(fork / runtime) != sha(image.parent / runtime):
        raise ValueError("The test installer produced a different Workshop runtime DLL")
    installed = sha(launcher)
    if installed == fingerprint:
        return fingerprint
    if installed != hooks["workshop_reference_sha256"]:
        raise ValueError("The test installer produced a different Workshop reference image")
    with tempfile.TemporaryDirectory(prefix="source-linked-", dir=fork) as temporary:
        staged = Path(temporary) / launcher.name
        shutil.copyfile(image, staged)
        if sha(staged) != fingerprint:
            raise ValueError("The source-linked Workshop image changed while staging")
        staged.replace(launcher)
    return fingerprint


def verify(fork, work, java_home, stock=None):
    executable = fork / "pz.exe"
    items = fork / "data" / "items" / "items.txt"
    loot = items.with_name("loot.txt")
    original = (sha(executable), sha(items), sha(loot))
    run(INSTALLER, "runtime-install", "--fork", fork)
    launch = fork / "pz-workshop.exe"
    assert run(executable, "--version", cwd=fork) == run(launch, "--version", cwd=fork)
    commands = work / "spawn.txt"
    commands.write_text("give Hammer 1\nwait 0.1\n", encoding="ascii")
    workshop = work / "108600"
    mods = workshop / "1000000001" / "mods"
    shutil.copytree(REPO / "examples" / "RuntimeLua", mods / "RuntimeLua")

    java = mods / "RuntimeJava"
    (java / "common").mkdir(parents=True)
    (java / "common" / "mod.info").write_text("id=PZREJavaRuntimeExample\nname=Java Runtime Example\n", encoding="ascii")
    java_dir = java / "42" / "java"
    java_dir.mkdir(parents=True)
    classes = work / "classes"
    classes.mkdir()
    sdk = fork / "workshop-bridge" / "runtime" / "bridge.jar"
    sample = REPO / "examples" / "RuntimeJava"
    run("javac", "--release", "17", "-classpath", sdk, "-d", classes, sample / "HammerWeight.java")
    run("jar", "--create", "--file", java_dir / "HammerWeight.jar", "--manifest", sample / "MANIFEST.MF", "-C", classes, ".")
    assert "PZ: RE Java plugin" in run(INSTALLER, "scan", "--workshop", workshop)

    bad_lua = work / "Rollback.lua"
    bad_lua.write_text(
        'Events.OnGameBoot.Add(function()\n'
        '    getScriptManager():FindItem("Base.Hammer"):setActualWeight(25)\n'
        '    error("rollback-test")\n'
        'end)\n',
        encoding="ascii",
    )

    def play(weight, *profile):
        run(INSTALLER, "runtime-config", "--fork", fork, "--workshop", workshop, *profile)
        output = run(launch, "-headless", "-run", commands, cwd=fork)
        assert f"harness: give 1 Hammer  inventory 1 items, {weight} / 6" in output, output
        return output

    lua = "PZRELuaRuntimeExample"
    assert "RuntimeLua example: 1.50 -> 0.75" in play("0.75", "--mods", lua)
    assert "rollback-test" in play("0.75", "--mods", lua, "--lua", bad_lua)
    parent = work / "MissingDependency.lua"
    child = work / "ChildModuleWithLongName.lua"
    parent.write_text("return require 'ChildModuleWithLongName'\n", encoding="ascii")
    child.write_text("return require 'AbsentModuleWithLongName'\n", encoding="ascii")
    assert "missing Lua module: AbsentModuleWithLongName" in play(
        "0.75", "--mods", lua, "--lua", parent, "--lua", child
    )
    jvm = ["--java-home", java_home] if java_home else []
    output = play("0.60", "--mods", f"{lua},PZREJavaRuntimeExample", *jvm)
    assert "Embedded JVM started" in output
    assert "RuntimeJava example: 0.75 -> 0.60" in output
    assert "Java executed" in output

    bad_java = work / "Rollback.java"
    bad_java.write_text(
        'import pzre.bridge.*;\n'
        'public final class Rollback implements Mod {\n'
        '  public void onGameBoot() {\n'
        '    Game.setItemWeight("Base.Hammer", 25);\n'
        '    throw new IllegalStateException("java-rollback-test");\n'
        '  }\n'
        '}\n',
        encoding="ascii",
    )
    manifest = work / "rollback.mf"
    manifest.write_text("Manifest-Version: 1.0\nPzre-Entrypoint: Rollback\n\n", encoding="ascii")
    bad_jar = work / "Rollback.jar"
    run("javac", "--release", "17", "-classpath", sdk, "-d", classes, bad_java)
    run("jar", "--create", "--file", bad_jar, "--manifest", manifest, "-C", classes, "Rollback.class")
    output = play("0.60", "--mods", f"{lua},PZREJavaRuntimeExample", *jvm, "--java", bad_jar)
    assert "java-rollback-test" in output

    stock_loot = work / "StockLoot.lua"
    stock_loot.write_text(
        'require "Items/SuburbsDistributions"\n'
        'Events.OnInitWorld.Add(function()\n'
        '    local stock = SuburbsDistributions.all.inventorymale.items\n'
        '    table.insert(stock, "Base.Hammer")\n'
        '    table.insert(stock, 1)\n'
        '    ScriptManager.instance:getItem("Base.Hammer"):setActualWeight(0.42)\n'
        'end)\n',
        encoding="ascii",
    )
    assert "Native loader read stock loot edits" in play("0.42", "--lua", stock_loot)
    invalid_loot = work / "InvalidLoot.lua"
    invalid_loot.write_text(
        stock_loot.read_text(encoding="ascii").replace(
            'table.insert(stock, "Base.Hammer")', 'table.insert(stock, "Base.BridgeMissingItem")'
        ),
        encoding="ascii",
    )
    output = play("1.50", "--lua", invalid_loot)
    assert "Invalid or unsupported zombie loot edit" in output
    assert "Native loader read stock loot edits" not in output

    api_mod = mods / "VanillaApiProbe"
    lua_dir = api_mod / "42" / "media" / "lua" / "server"
    lua_dir.mkdir(parents=True)
    (api_mod / "42" / "mod.info").write_text(
        "id=PZREVanillaApiProbe\nname=Vanilla API Probe\nrequire=\\PZRELuaRuntimeExample\n", encoding="ascii"
    )
    shutil.copy2(REPO / "tests" / "VanillaApiProbe.lua", lua_dir)
    java_probe = []
    if stock:
        java_dir = api_mod / "42" / "media" / "java"
        java_dir.mkdir()
        plugin = work / "vanilla-item-plugin"
        metadata = plugin / "META-INF"
        metadata.mkdir(parents=True)
        (metadata / "faded-java-mod.json").write_text(json.dumps({
            "schemaVersion": 1,
            "id": "pzre.test.vanillaitem",
            "name": "Vanilla item API probe",
            "version": "1.0.0",
            "environment": "CLIENT",
            "minimumLoaderVersion": "0.6.10",
            "entrypoints": {"common": ["bridgeprobe.vanilla.VanillaItemPlugin"]},
        }), encoding="utf-8")
        classpath = f"{stock / 'projectzomboid.jar'};{sdk.with_name('fjl.jar')}"
        run("javac", "--release", "17", "-classpath", classpath, "-d", plugin, REPO / "tests" / "VanillaItemPlugin.java")
        run("jar", "--create", "--file", java_dir / "VanillaItemPlugin.jar", "-C", plugin, ".")
        export_script = work / "FjlExportProbe.lua"
        export_script.write_text(
            'Events.OnGameStart.Add(function()\n'
            '    local input = "caf\\195\\169 \\000 \\240\\159\\154\\128"\n'
            '    local result, status = FadedJavaLoaderBridge.callJava("pzre.test.vanillaitem", "echoScalar", input, true, 1.125)\n'
            '    assert(result == input, status)\n'
            '    print("FJL export round-tripped native Lua scalars")\n'
            'end)\n', encoding="ascii",
        )
        java_probe = ["--lua", export_script]
    output = play("0.29" if stock else "0.37", "--mods", "PZREVanillaApiProbe", *jvm, *java_probe)
    assert "Verified stock item identity, activated dependencies, loot events, and rollback" in output, output
    assert "Invalid or unsupported loot edit in PotteryBooks" in output, output
    assert "Native loader read stock loot edits" in output, output
    if stock:
        assert "FJL export round-tripped native Lua scalars" in output, output
        assert "FJL called vanilla ScriptManager and edited the native item" in output, output

    play("1.50")
    assert original == (sha(executable), sha(items), sha(loot))
    print("Verified Lua and Java startup, vanilla item and loot APIs, callback rollback, and pristine inputs.")


def verify_room_loot(fork, work, stock):
    sampling = re.compile(r"harness: loot shelves at (\d+ \d+ 0)  room potteryworkshop  (\d+) items")
    commands = work / "pottery.txt"
    pottery_scene = "warp 8120.5 11627.5 0\nwait 1\n"
    commands.write_text(pottery_scene, encoding="ascii")
    lua = work / "empty-pottery.lua"
    lua.write_text(
        'local pottery = require("Items/ProceduralDistributions").list.PotteryBooks\n'
        'Events.OnPreDistributionMerge.Add(function()\n'
        '    pottery.rolls = 0\n'
        '    pottery.items = {}\n'
        '    pottery.junk.rolls = 0\n'
        '    pottery.junk.items = {}\n'
        'end)\n', encoding="ascii"
    )
    launch = fork / "pz-workshop.exe"
    run(INSTALLER, "runtime-config", "--fork", fork)
    baseline = run(launch, "-run", commands, cwd=fork)
    run(INSTALLER, "runtime-config", "--fork", fork, "--lua", lua)
    updated = run(launch, "-run", commands, cwd=fork)
    before = dict(sampling.findall(baseline))
    after = dict(sampling.findall(updated))
    assert before.keys() == after.keys() and any(int(value) > 0 for value in before.values()), (before, after)
    assert all(int(value) == 0 for value in after.values()), after
    print(f"Verified that stock ProceduralDistributions edits emptied {len(after)} live pottery shelves.")

    layout = fork / "workshop-bridge" / "runtime" / "layout.txt"
    if layout.read_text(encoding="ascii").strip() == "de755460d":
        commands.write_text(pottery_scene + "warp 8496 11562.6 0\nwait 1\n", encoding="ascii")
        run(INSTALLER, "runtime-config", "--fork", fork, "--lua", REPO / "tests" / "NativeRoomProbe.lua")
        output = run(launch, "-run", commands, cwd=fork)
        for label in ("pottery workshop and building bounds", "house and exterior"):
            assert f"Room probe matched {label}" in output, output
        print("Verified room and building identities, definition lists, bounds, and outdoor lookups.")
        if stock:
            commands.write_text(pottery_scene, encoding="ascii")
            run(INSTALLER, "runtime-config", "--fork", fork, "--steam", stock.parents[2],
                "--lua", REPO / "tests" / "StockLootAliasesProbe.lua")
            output = run(launch, "-run", commands, cwd=fork)
            proof = re.search(r"Stock loot alias probe found 4 native hammers among (\d+) pottery shelf items", output)
            assert proof and "8120 11627 0" in before, output
            assert re.search(rf"harness: loot shelves at 8120 11627 0  room potteryworkshop  {proof[1]} items", output), output
            print(proof[0] + ".")


def configure_world_probe(fork, probe, java_home, stock, common_sense):
    profile = ["--lua", probe]
    if common_sense:
        metadata = (common_sense / "42/mod.info").read_text(encoding="utf-8-sig")
        mod_id = re.search(r"(?m)^id=(.+)$", metadata).group(1).strip()
        profile = ["--local", common_sense.parent, "--mods", mod_id, *profile]
    if stock:
        profile += ["--steam", stock.parents[2]]
    if java_home:
        profile += ["--java-home", java_home]
    run(INSTALLER, "runtime-config", "--fork", fork, *profile, timeout=400)


def run_dropped_items(fork, work, probe, with_csr, expected_mods=None, *,
                      tile_objects=False, vehicles=False, animals=False, global_objects=False, skills=False):
    layout = fork / "workshop-bridge/runtime/layout.txt"
    assert layout.read_text(encoding="ascii").strip() in TOWN_LAYOUTS, "The dropped-item probe needs a mapped town build"
    world = "bridge_dropped_" + uuid.uuid4().hex[:12]
    slot_dir = fork / "out/harness/saves" / world
    launch = fork / "pz-workshop.exe"
    lua = (REPO / "tests/NativeDroppedItemsProbe.lua").read_text(encoding="utf-8")
    house = ""
    spawn_vehicle = ""
    attach_trailer = ""
    start_engine = ""
    skill_commands = ""
    if tile_objects:
        lua += "\ndo\n" + (REPO / "tests/NativeTileObjectsProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        lua += "\ndo\n" + (REPO / "tests/NativeContainersProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        house = "warp 8120.5 11627.5 0\nwait 1\nwarp 8496 11562.6 0\nwait 1.1\nsprites 8494 11561\nwait 0.35\n"
    if vehicles:
        lua += "\ndo\n" + (REPO / "tests/NativeVehiclesProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        lua += "\ndo\n" + (REPO / "tests/StockLuaCompatibilityProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        spawn_vehicle = "vehicle CarNormal 8071.5 11711.5 0\nvehicle Trailer 8071.5 11707.3 0\n"
        start_engine = "warp 8070.5 11710 0\nengine_on\nwait 0.25\n"
        attach_trailer = start_engine + "tow attach\nwait 2\n"
    if animals:
        lua += "\ndo\n" + (REPO / "tests/NativeAnimalsProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        lua += "\ndo\n" + (REPO / "tests/AnimalVitalsProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        house = "warp 8365 11538.5 0\nwait 1.2\n" + house
    if global_objects:
        lua += "\ndo\n" + (REPO / "tests/NativeGlobalObjectsProbe.lua").read_text(encoding="utf-8") + "\nend\n"
    if skills:
        lua += "\ndo\n" + (REPO / "tests/NativeSkillsProbe.lua").read_text(encoding="utf-8") + "\nend\n"
        skill_commands = "skill Mechanics 2\nxp Mechanics 0\nskill Woodwork 17\nwait 0.3\nxp Mechanics 0\n"
    selected = "nil"
    if expected_mods is not None:
        selected = "{" + ",".join(json.dumps(id, ensure_ascii=False) for id in expected_mods) + "}"
    create_wait, reload_wait = (8, 5) if expected_mods else (0.85, 1.2)
    if animals:
        create_wait = max(create_wait, 5)
    runtime = layout.parent

    def play(phase, commands_text):
        probe.write_text(f'local phase = "{phase}"\nlocal withCSR = {str(with_csr).lower()}\n'
                         f'local expectedMods = {selected}\nlocal withTileObjects = {str(tile_objects).lower()}\n'
                         + lua, encoding="utf-8")
        commands = work / f"{probe.stem}-{phase}.txt"
        commands.write_text(commands_text, encoding="ascii")
        java_log = runtime / "legacy/FadedJavaLoader/logs/legacy-java.log"
        previous_java = java_log.read_bytes() if java_log.is_file() else b""
        started = time.monotonic()
        if expected_mods:
            print(f"Running the graphical {phase} scenario with {len(expected_mods)} selected mods.", flush=True)
        output = run(launch, "-run", commands, cwd=fork, timeout=420 if expected_mods else 120,
                     retry_reopen=phase == "reopen")
        elapsed = round(time.monotonic() - started, 2)
        lua_report = (runtime / "loaded.tsv").read_text(encoding="utf-8", errors="replace")
        java_report = java_log.read_bytes() if java_log.is_file() else b""
        if java_report.startswith(previous_java):
            java_report = java_report[len(previous_java):]
        return {"output": output, "seconds": elapsed, "load_report": lua_report,
                "java_log": java_report.decode("utf-8", errors="replace")}

    create = play("create", f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\nwait 0.75\n"
                  f"{spawn_vehicle}give Screwdriver 1\ngive Hammer 2 floor\nwait 0.2\nwarp 8067.5 11711.5 0\n"
                  f"give Screwdriver 1 floor\nwarp 8066.5 11711.5 0\n{skill_commands}wait {create_wait}\n"
                  f"{attach_trailer}{house}save\nwait 1\n")
    assert any(slot_dir.glob("slot*.pzsv.cbor")), create["output"]
    revisit = "warp 8066.5 11711.5 0\n" if tile_objects or animals or global_objects or skills else ""
    reopen = play("reopen", f"load {world}\n{revisit}wait {reload_wait}\n{start_engine}{house}")
    return world, create, reopen


SOLAR_REGISTRY_PROBE = "Global object probe initialized Solar Never Faded's original Power Bank system"


def check_dropped_items(world, create, reopen, with_csr, expected_mods=None, *,
                        tile_objects=False, vehicles=False, animals=False, global_objects=False, skills=False):
    first = create["output"]
    second = reopen["output"]
    assert "Dropped items probe empty square returned a live list" in first, first
    assert "harness: give 2 Hammer  onto the floor at 8066 11711, 2 items there" in first, first
    assert "harness: give 1 Screwdriver  onto the floor at 8067 11711, 1 items there" in first, first
    first_ids = re.search(r"Dropped items probe create floor IDs ([\d,;]+)", first)
    assert first_ids, first
    assert f"harness: loaded {world} (save 2, " in second, second
    assert "Dropped items probe restored global, clock, item and world object ModData" in second, second
    second_ids = re.search(r"Dropped items probe reopen floor IDs ([\d,;]+)", second)
    assert second_ids and first_ids[1] == second_ids[1], (first, second)
    spawned = re.search(r"(?m)^harness: vehicle (\d+) CarNormal at 8071\.50 11711\.50$", first)
    towed = re.search(r"(?m)^harness: tow (\d+) CarNormal by its trailer to (\d+) Trailer by its trailer  hitch", first)
    town_containers = []
    for phase, output in (("create", first), ("reopen", second)):
        if with_csr:
            assert "Dropped items probe Common Sense reader matched all three native items" in output, output
            assert "Dropped items probe Common Sense server guide read GameTime ModData" in output, output
        if expected_mods:
            assert f"Playable probe confirmed all {len(expected_mods)} selected IDs in Lua" in output, output
        if tile_objects:
            native = re.search(r"(?m)^harness: sprites at 8494 11561 0: (.+?)  col [0-9a-f]+$", output)
            bridge = re.search(rf"(?m)^Tile objects probe {phase} sprites (.+)$", output)
            assert native and bridge and native[1].split() == bridge[1].split(), output
            assert "Tile objects probe matched native chunk and player distance" in output, output
            native_loot = set(re.findall(r"(?m)^harness: loot \S+ at (\d+ \d+ 0)  room potteryworkshop  (\d+) items", output))
            lua_loot = re.findall(rf"(?m)^Town container probe {phase} (\d+ \d+ 0) (\d+) ([\d,]+)$", output)
            town_containers.append({(square, ids) for square, count, ids in lua_loot
                                    if phase == "reopen" or (square, count) in native_loot})
            if with_csr:
                assert "Tile objects probe Common Sense found both bathtub pieces and read 37 water" in output, output
        if vehicles:
            assert "Vehicle probe matched stock seeded random and unpack" in output, output
            assert "Vehicle probe matched iterator and array to the live vehicle list" in output, output
            assert spawned and f"Vehicle probe {phase} id {spawned[1]} at " in output, output
            assert towed and towed[1] == spawned[1] and f"Vehicle probe {phase} tow {towed[1]} {towed[2]}" in output, output
            assert f"harness: vehicle {spawned[1]} engine running" in output, output
            assert f"Vehicle probe {phase} engine running {spawned[1]}" in output, output
            if with_csr:
                assert "Vehicle probe Common Sense recorded the native tow partner" in output, output
            assert "Stock Lua probe matched Kahlua metatable lookup" in output, output
            if expected_mods and "FadedsClearViewUI" in expected_mods:
                assert "Stock Lua probe validated a FadedsClearViewUI option with its original Lua builder" in output, output
        if animals and expected_mods and "ChocoboGo" in expected_mods:
            assert "Animal probe ChocoboGo recognized its own registered animal" in output, output
            assert "Animal renderer submitted textured model: ChocoboGo.Chocobo" in output, output
            assert "Animal renderer loaded animation: Chocobo_Idle" in output, output
        if animals:
            assert "Animal renderer submitted textured model: Chicken_Hen" in output, output
            assert "Animal renderer loaded animation: Chk_Idle01" in output, output
            if phase == "create":
                assert "Animal renderer loaded animation: Chk_Walk" in output, output
            assert f"Animal vitals probe {phase} matched needs, weight and stock petting state" in output, output
        if global_objects:
            assert f"Global object probe {phase} matched saved state, live square lookup and client mirror" in output, output
            if expected_mods and "SolarNeverFaded" in expected_mods:
                assert SOLAR_REGISTRY_PROBE in output, output
        for line in output.splitlines():
            if line.startswith(("Dropped items probe", "Tile objects probe", "Playable probe", "harness: give", "harness: loaded",
                                "harness: sprites", "Vehicle probe", "Stock Lua probe", "Town container probe",
                                "harness: vehicle ", "harness: tow ", "Animal probe ",
                                "PZ: RE Workshop Runtime: Animal renderer ",
                                "Animal vitals probe ", "Global object probe ", "Skill probe ", "harness: skills ",
                                "harness: loot  Floor", "harness: save (", "harness: done",
                                "PZ: RE Workshop Runtime: Read Workshop ModData:")) or (
                                    line.startswith("harness: loot ") and "room potteryworkshop" in line):
                print(line)
    print("Verified native floor objects, distinct item IDs and ModData across a graphical save/reload.")
    if tile_objects:
        assert town_containers[0] & town_containers[1], town_containers
        print("Verified native chunks, tile stacks, sprite properties, and object identity and ModData across save/reload.")
        print("Verified explored town containers against native loot counts and retained item IDs across save/reload.")
    if vehicles:
        print("Verified native vehicle iteration, engine state, tow links, identity and ModData across save/reload.")
    if animals:
        before = re.search(r"(?m)^Animal probe arrived (\d+) at (\S+) (\S+)$", first)
        after = re.search(r"(?m)^Animal probe restored (\d+) at (\S+) (\S+)$", second)
        assert before and after and before.groups() == after.groups(), (first, second)
        ranch_first = re.search(r"(?m)^Animal probe create native poultry ranch ([\d,]+)$", first)
        ranch_second = re.search(r"(?m)^Animal probe reopen native poultry ranch ([\d,]+)$", second)
        assert ranch_first and ranch_second and ranch_first[1] == ranch_second[1], (first, second)
        print("Verified live animal creation, navigation, removal, drawing, identity and ModData across save/reload.")
        print("Verified that the fork's poultry ranch populated once and retained its herd on reopen.")
        print("Verified animal needs, weight, and the stock petting action's persistent state.")
    if global_objects:
        print("Verified stock global-object systems, client commands, chunk lookup and declared save fields.")
    if skills:
        read = re.search(r"(?m)^Skill probe read (\d+) xp (\d+)$", first)
        wrote = re.search(r"(?m)^Skill probe create Mechanics (\d+) xp (\d+)$", first)
        restored = re.search(r"(?m)^Skill probe reopen Mechanics (\d+) xp (\d+)$", second)
        native = re.findall(r"(?m)^harness: skills Mechanics (\d+)  xp (\d+)$", first)
        assert read and wrote and restored and native == [read.groups(), wrote.groups()], first
        assert restored.groups() == wrote.groups(), second
        print("Verified native skill reads, XP awards, stock level cap, and skill persistence.")


def verify_dropped_items(fork, work, java_home, stock, common_sense, **scenarios):
    originals = [fork / name for name in ("pz.exe", "data/items/items.txt", "data/items/loot.txt")]
    hashes = [sha(path) for path in originals]
    run(INSTALLER, "runtime-install", "--fork", fork)
    probe = work / "NativeDroppedItemsProbe.lua"
    probe.touch()
    configure_world_probe(fork, probe, java_home, stock, common_sense)
    world, create, reopen = run_dropped_items(fork, work, probe, bool(common_sense), **scenarios)
    check_dropped_items(world, create, reopen, bool(common_sense), **scenarios)
    assert hashes == [sha(path) for path in originals]


def playable_report(build, selected, catalog, profile, setup, world, create, reopen):
    rows = [line.split("\t") for line in profile.splitlines()]
    active = [row[1] for row in rows if row[0] == "active"]
    mod_folders = {mod["Id"]: mod["Folder"] for mod in catalog["Mods"] if mod["Id"] in active}

    def normalized(path):
        return path.replace("\\", "/").casefold()

    roots = sorted(((normalized(folder) + "/", mod) for mod, folder in mod_folders.items()), reverse=True, key=lambda row: len(row[0]))

    def owner_of(unit):
        name = normalized(unit)
        return next((mod for root, mod in roots if root in name), None)

    scheduled = {id: set() for id in active}
    for row in rows:
        if row[0] == "lua":
            owner = owner_of(row[2])
            if owner:
                scheduled[owner].add(normalized(row[2]))

    plugins = {id: [] for id in active}
    for row in rows:
        if row[0] == "fjl" and row[1] in plugins:
            with zipfile.ZipFile(row[2]) as archive:
                manifest = json.loads(archive.read("META-INF/faded-java-mod.json"))
            plugins[row[1]].append(manifest["id"])

    feature_probes = {
        "CommonSenseRebornTest": {
            "Nearby floor-item reader": "Dropped items probe Common Sense reader matched all three native items",
            "GameTime ModData access": "Dropped items probe Common Sense server guide read GameTime ModData",
            "Bathtub groups and water level": "Tile objects probe Common Sense found both bathtub pieces and read 37 water",
            "Tow partner lookup": "Vehicle probe Common Sense recorded the native tow partner",
        },
        "FadedsClearViewUI": {
            "Original EasyOptions builder": "Stock Lua probe validated a FadedsClearViewUI option with its original Lua builder",
        },
        "SolarNeverFaded": {"Original Power Bank registry initialized": SOLAR_REGISTRY_PROBE},
        "ChocoboGo": {
            "Original animal detection": "Animal probe ChocoboGo recognized its own registered animal",
            "Textured model and idle animation": ("Animal renderer submitted textured model: ChocoboGo.Chocobo",
                                                  "Animal renderer loaded animation: Chocobo_Idle"),
        },
    }
    launches = {}
    mods = {id: {"selected": id in selected, "configured_lua_files": len(scheduled[id]), "runs": {},
                 "feature_checks": {name: {} for name in feature_probes.get(id, {})}} for id in active}
    for phase, launch in (("create", create), ("reopen", reopen)):
        seen = {id: set() for id in active}
        errors = {id: set() for id in active}
        unattributed = set()
        for line in launch["load_report"].splitlines():
            record = line.split("\t", 3)
            if len(record) != 4 or record[0] not in ("lua", "recipe"):
                continue
            kind, unit, status, detail = record
            owner = owner_of(unit)
            if kind == "lua" and owner and normalized(unit) in scheduled[owner]:
                seen[owner].add(normalized(unit))
            if status == "fail":
                if owner:
                    errors[owner].add((unit, detail))
                else:
                    unattributed.add((unit, detail))

        java_messages = launch["java_log"].splitlines()
        for id in active:
            for feature, markers in feature_probes.get(id, {}).items():
                required = (markers,) if isinstance(markers, str) else markers
                mods[id]["feature_checks"][feature][phase] = all(marker in launch["output"] for marker in required)
            java = []
            for plugin in plugins[id]:
                started = next((line for line in java_messages if f"Started FJL plugin {plugin} from " in line), "")
                skipped = next((line for line in java_messages if f"Skipped FJL plugin {plugin}:" in line or
                                f"Skipped FJL plugin {plugin}" == line.rsplit("] ", 1)[-1] or
                                f"Skipped Java for {id}: {plugin} " in line), "")
                java.append({"id": plugin, "started": bool(started), "skip": skipped or None})
            mods[id]["runs"][phase] = {
                "lua_files_observed": len(seen[id]),
                "lua_failures": [{"unit": unit, "reason": detail} for unit, detail in sorted(errors[id])],
                "fjl_plugins": java,
            }

        frames = re.search(r"(?m)^harness: done, (\d+) frames", launch["output"])
        launches[phase] = {
            "seconds": launch["seconds"],
            "frames": int(frames[1]) if frames else None,
            "all_selected_ids_seen_in_lua": f"Playable probe confirmed all {len(selected)} selected IDs in Lua" in launch["output"],
            "unattributed_lua_failures": [{"unit": unit, "reason": detail} for unit, detail in sorted(unattributed)],
        }

    return {"fork": build, "selected": selected, "active": active, "world": world,
            "setup": setup.strip().splitlines(), "launches": launches, "mods": mods}


def failed_hooks(report, phase):
    hooks = Counter()
    pattern = re.compile(r"attempt to (?:call|index) a nil value \((method|global|field) '([^']+)'\)")
    for mod in report["mods"].values():
        for failure in mod["runs"][phase]["lua_failures"]:
            if match := pattern.search(failure["reason"]):
                hooks[match.groups()] += 1
    return hooks


def compare_playable(report, baseline):
    assert report["selected"] == baseline["selected"], "The baseline must use the same ordered Playable IDs"

    def rows(counter):
        return [{"kind": kind, "hook": hook, "failures": count} for (kind, hook), count in counter.most_common()]

    result = {}
    for phase in ("create", "reopen"):
        current = failed_hooks(report, phase)
        previous = failed_hooks(baseline, phase)
        result[phase] = {"remaining": rows(current), "decreased": rows(previous - current),
                         "increased": rows(current - previous)}
    return result


def verify_playable(fork, work, java_home, stock, local_mods, manifest, report_file, baseline_file):
    selected = [line.strip() for line in manifest.read_text(encoding="utf-8-sig").splitlines() if line.strip()]
    assert selected and len(selected) == len(set(selected)), "The playable mod IDs must be nonempty and distinct"
    options = ["--local", local_mods, "--steam", stock.parents[2]]
    catalog_path = work / "playable-catalog.json"
    run(INSTALLER, "scan", *options, "--json", catalog_path, timeout=240)
    catalog = json.loads(catalog_path.read_text(encoding="utf-8-sig"))
    probe = work / "AllPlayableDroppedItemsProbe.lua"
    probe.touch()
    runtime_options = ["--java-home", java_home] if java_home else []
    originals = [fork / name for name in ("pz.exe", "data/items/items.txt", "data/items/loot.txt")]
    hashes = [sha(path) for path in originals]
    run(INSTALLER, "runtime-install", "--fork", fork)
    setup = run(INSTALLER, "runtime-config", "--fork", fork, *options, *runtime_options,
                "--mods", ",".join(selected), "--lua", probe, timeout=900)
    runtime = fork / "workshop-bridge/runtime"
    profile = (runtime / "profile.tsv").read_text(encoding="utf-8-sig")
    build = (runtime / "layout.txt").read_text(encoding="ascii").strip()
    active = {line.split("\t", 1)[1] for line in profile.splitlines() if line.startswith("active\t")}
    assert active.issuperset(selected), f"Missing active packages {sorted(set(selected) - active)}"
    with_csr = "CommonSenseRebornTest" in active
    print(f"Resolved {len(selected)} selected Playable mods. Running create and reload with the full profile.", flush=True)
    scenarios = {"tile_objects": True, "vehicles": True, "animals": build == "de755460d",
                 "global_objects": True, "skills": True}
    world, create, reopen = run_dropped_items(fork, work, probe, with_csr, selected, **scenarios)
    report = playable_report(build, selected, catalog, profile, setup, world, create, reopen)
    report["scenario_coverage"] = scenarios
    report["bridge_sha256"] = sha(INSTALLER)
    report["workshop_image_sha256"] = sha(fork / "pz-workshop.exe")
    report["stock"] = catalog["StockVersion"]
    if baseline_file:
        baseline = json.loads(baseline_file.read_text(encoding="utf-8-sig"))
        report["baseline"] = str(baseline_file)
        report["hook_comparison"] = compare_playable(report, baseline)
    try:
        check_dropped_items(world, create, reopen, with_csr, selected, **scenarios)
        assert hashes == [sha(path) for path in originals]
        report["dropped_items_scenario_passed"] = True
        for scenario, covered in scenarios.items():
            report[scenario + "_scenario_passed"] = covered
    finally:
        for scenario in ("dropped_items", *scenarios):
            report.setdefault(scenario + "_scenario_passed", False)
        report_file.parent.mkdir(parents=True, exist_ok=True)
        report_file.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Wrote the Playable mod activation and diagnostics report to {report_file}.")
    missing = failed_hooks(report, "reopen")
    if missing:
        print("Most frequent Lua nil-access diagnostics after reload")
        for (kind, hook), count in missing.most_common(8):
            print(f"  {kind} {hook}  {count}")


def verify_zombies(fork, work, java_home, stock, common_sense):
    executable = fork / "pz.exe"
    items = fork / "data/items/items.txt"
    original = (sha(executable), sha(items))
    run(INSTALLER, "runtime-install", "--fork", fork)
    layout = fork / "workshop-bridge/runtime/layout.txt"
    assert layout.read_text(encoding="ascii").strip() in TOWN_LAYOUTS, "The zombie probe needs a mapped town build"
    launch = fork / "pz-workshop.exe"
    probe = REPO / "tests/NativeZombiesProbe.lua"
    setup = "zombies clear\nwarp 8066.5 11711.5 0\nutilities status\nwait 0.35\n"

    def check_clock(output):
        native = re.search(r"harness: utilities  day ([\d.-]+)", output)
        bridge = re.search(r"Zombie probe world age ([\d.-]+) hours", output)
        assert native and bridge, output
        # The fork reports elapsed days to two decimal places.
        assert abs(float(native.group(1)) * 24 - float(bridge.group(1))) < 0.13, output

    commands = work / "zombies.txt"
    commands.write_text(setup, encoding="ascii")
    run(INSTALLER, "runtime-config", "--fork", fork, "--lua", probe)
    headless = run(launch, "-headless", "-run", commands, cwd=fork)
    assert "Zombie probe player 8066.50 11711.50 0.00" in headless, headless
    assert "Zombie probe live=0 dead=0 near=0" in headless, headless
    check_clock(headless)

    if common_sense:
        configure_world_probe(fork, probe, java_home, stock, common_sense)

    sample_wait = "2.75" if common_sense else "0.45"
    commands.write_text(setup + "zombie 8068.5 11711.5 0\nzombie 8074.5 11711.5 0\n"
                        f"zombie 8116.5 11711.5 0\nwait {sample_wait}\nzombies kill\nwait {sample_wait}\n"
                        "zombies clear\nwait 0.1\n", encoding="ascii")
    graphical = run(launch, "-run", commands, cwd=fork, timeout=100)
    assert "harness: zombies killed 3" in graphical, graphical
    assert "Zombie probe player 8066.50 11711.50 0.00" in graphical, graphical
    check_clock(graphical)
    assert "Zombie probe loaded floor" in graphical, graphical
    assert re.search(r"Zombie probe live=3 dead=0 near=2.*Zombie probe live=0 dead=3 near=0.*"
                     r"Zombie probe live=0 dead=0 near=0", graphical, re.DOTALL), graphical
    if common_sense:
        assert re.search(r"Common Sense probe nearby=2.*Common Sense probe nearby=0", graphical, re.DOTALL), graphical
    assert original == (sha(executable), sha(items))
    for line in (headless + "\n" + graphical).splitlines():
        if line.startswith(("Zombie probe", "Common Sense probe", "harness: utilities", "harness: zombies killed", "harness: done")):
            print(line)
    print("Verified the native cell list, nearby count across two blocks, cached zombie identity, death and removal.")


def verify_fpe_simulation(fork, work):
    run(INSTALLER, "runtime-install", "--fork", fork)
    layout = fork / "workshop-bridge/runtime/layout.txt"
    assert layout.read_text(encoding="ascii").strip() in TOWN_LAYOUTS
    workshop = work / "empty-workshop"
    workshop.mkdir()
    probe = REPO / "tests/FpeSimulationProbe.lua"
    run(INSTALLER, "runtime-config", "--fork", fork, "--workshop", workshop, "--lua", probe)
    zombies = "".join(f"zombie {8069.5 + x} {11703.5 + y} 0\n" for y in range(16) for x in range(20))
    for name, flags in (("Headless", ("-headless",)), ("Graphical", ())):
        world = "bridge_simulation_" + uuid.uuid4().hex[:12]
        commands = work / f"fpe-simulation-{name.lower()}.txt"
        # The unmodified native headless harness crashes on the zombie spawn command.
        horde = "" if flags else zombies
        ending = "" if flags else "zombies kill\nwait 0.5\n"
        commands.write_text(f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\n"
                            f"{horde}wait 1\nsave\nwait 0.75\nload {world}\nwait 1\n{ending}", encoding="ascii")
        output = run(fork / "pz-workshop.exe", *flags, "-run", commands, cwd=fork,
                     timeout=90, retry_reopen=True)
        marker = ("returned an empty neighborhood" if flags else "matched 129 queries against 320 live zombies")
        samples = re.findall(rf"FPE simulation {marker} in world (\d+)", output)
        assert len(samples) == 2 and int(samples[1]) == int(samples[0]) + 1, output
        assert f"harness: loaded {world}" in output, output
        assert "FPE simulation preserved callback order, deferred changes and failure rollback" in output, output
        if not flags:
            assert "harness: zombies killed 320" in output and "FPE simulation excluded 320 native dead zombies" in output, output
        print(f"{name} fixture")
        for line in output.splitlines():
            if line.startswith(("FPE simulation ", "harness: loaded ", "harness: zombies killed ", "harness: done")):
                print(line)


def configure_java_actors(fork, work, java_home, stock):
    run(INSTALLER, "runtime-install", "--fork", fork)
    runtime = fork / "workshop-bridge/runtime"
    assert (runtime / "layout.txt").read_text(encoding="ascii").strip() == "ef4deb575"
    local = work / "actor-mods"
    mod = local / "NativeActorProbe/42"
    java = mod / "java"
    java.mkdir(parents=True, exist_ok=True)
    (mod / "mod.info").write_text("id=PZREActorProbe\nname=Native Actor Probe\n", encoding="ascii")
    plugin = work / "actor-classes"
    metadata = plugin / "META-INF"
    metadata.mkdir(parents=True, exist_ok=True)
    (metadata / "faded-java-mod.json").write_text(json.dumps({
        "schemaVersion": 1,
        "id": "pzre.test.actors",
        "name": "Native Actor Probe",
        "version": "1.0.0",
        "environment": "CLIENT",
        "minimumLoaderVersion": "0.6.11",
        "entrypoints": {"common": ["bridgeprobe.actors.NativeActorPlugin"]},
    }), encoding="utf-8")
    jdk = java_home / "bin" if java_home else None
    classpath = ";".join(map(str, (stock / "projectzomboid.jar", runtime / "fjl.jar", runtime / "bridge.jar")))
    run(jdk / "javac.exe" if jdk else "javac", "--release", "17", "-classpath", classpath, "-d", plugin,
        REPO / "tests/NativeActorPlugin.java")
    run(jdk / "jar.exe" if jdk else "jar", "--create", "--file", java / "NativeActorPlugin.jar", "-C", plugin, ".")
    workshop = work / "actor-empty-workshop"
    workshop.mkdir(exist_ok=True)
    launch = ["--java-home", java_home] if java_home else []
    run(INSTALLER, "runtime-config", "--fork", fork, "--steam", stock.parents[2], "--workshop", workshop,
        "--local", local, "--mods", "PZREActorProbe", "--lua", REPO / "tests/NativeActorProbe.lua", *launch)


def verify_java_actors(fork, work):
    world = "bridge_java_actors_" + uuid.uuid4().hex[:12]
    commands = work / "java-actors-create.txt"
    commands.write_text(f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\n"
                        "skill Sprinting 0\nstats health 74\nstats endurance 0.8\nface WD\nwait 2\nstats\n"
                        "warp 8180.5 11690.5 0\nface SD\nskill Sprinting 6\nstats health 68\n"
                        f"stats endurance 0.8\nwait 2\nstats\nsave\nwait 0.65\nload {world}\nwait 3\nstats\n", encoding="ascii")
    create = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=90, retry_reopen=True)
    commands = work / "java-actors-reopen.txt"
    commands.write_text(f"load {world}\nwait 3\nstats\nwarp 8072.63 11711.72 0\n"
                        "zombies clear\nvehicle CarNormal 8071.5 11711.5 0\nvehicle_key near unlock\n"
                        "face WA\nwait 0.3\ninteract\nwait 2\ninteract\nwait 2\n", encoding="ascii")
    reopen = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=90, retry_reopen=True)

    def sample(output, phase):
        actor = re.search(rf"(?m)^Java actor probe {phase} world (\d+) .* facing (\w+) health ([\d.]+) "
                          r"endurance ([\d.]+) -> ([\d.]+)", output)
        assert actor, output
        native = re.search(r"(?m)^harness: stats endurance ([\d.]+).*? health ([\d.]+)", output[actor.end():])
        assert native, output
        assert abs(float(native[1]) - float(actor[5])) < 0.025, output
        assert abs(float(native[2]) / 100 - float(actor[3])) < 0.01, output
        assert re.search(rf"(?m)^Java actor probe {phase} frame \d+ .* decoded \d+ tile floors", output), output
        return int(actor[1]), actor[2], float(actor[4]), float(native[1])

    plain, jogger, loaded = (sample(create, phase) for phase in ("plain", "jogger", "reload"))
    restarted = sample(reopen, "reload")
    assert plain[0] == jogger[0] and jogger[0] < loaded[0], create
    assert plain[1] == "N" and jogger[1] == loaded[1] == restarted[1] == "E", create
    assert abs(jogger[3] - loaded[2]) < 0.025 and abs(loaded[3] - restarted[2]) < 0.025, reopen
    assert "Java actor probe retired the previous player handle on reload" in create.split(f"harness: loaded {world}")[1]
    assert f"harness: loaded {world}" in reopen
    driver = re.search(r"(?m)^harness: vehicle seated (\d+) seat FrontLeft \(player 0\)", reopen)
    assert driver and f"Java actor probe mounted native vehicle {driver[1]} in the driver seat" in reopen, reopen
    assert "Java actor probe cleared the vehicle on exit" in reopen, reopen
    for output in (create, reopen):
        for line in output.splitlines():
            if line.startswith(("Java actor probe ", "harness: loaded ", "harness: save (", "harness: done")):
                print(line)


def verify_array_list(fork, work, java_home, stock):
    run(INSTALLER, "runtime-install", "--fork", fork)
    configure_world_probe(fork, REPO / "tests/NativeArrayListProbe.lua", java_home, stock, None)
    world = "bridge_arraylist_" + uuid.uuid4().hex[:12]
    for phase, script, marker in (
        ("create", f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\nwait 0.5\n"
                   "give Hammer 1\ngive Bag_Schoolbag 1\nwait 1\nsave\nwait 0.4\n", "checked ordering"),
        ("reopen", f"load {world}\nwait 1.5\n", "reopened native item identities"),
    ):
        commands = work / f"array-list-{phase}.txt"
        commands.write_text(script, encoding="ascii")
        output = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=90, retry_reopen=True)
        assert f"ArrayList probe {marker}" in output, output
        if phase == "reopen":
            assert f"harness: loaded {world}" in output, output
        for line in output.splitlines():
            if line.startswith("ArrayList probe "):
                print(line)


def verify_inventory_save(fork, work, java_home, stock, common_sense):
    executable = fork / "pz.exe"
    items = fork / "data/items/items.txt"
    original = (sha(executable), sha(items))
    run(INSTALLER, "runtime-install", "--fork", fork)
    layout = fork / "workshop-bridge/runtime/layout.txt"
    assert layout.read_text(encoding="ascii").strip() in TOWN_LAYOUTS, "The inventory probe needs a mapped town build"

    world = "bridge_inventory_" + uuid.uuid4().hex[:12]
    slot_dir = fork / "out/harness/saves" / world
    assert not slot_dir.exists()
    probe_source = (REPO / "tests/NativeInventorySaveProbe.lua").read_text(encoding="utf-8")
    probe = work / "NativeInventorySaveProbe.lua"
    probe.touch()
    configure_world_probe(fork, probe, java_home, stock, common_sense)

    def play(phase, command_text):
        probe.write_text(f'local phase = "{phase}"\nlocal withCSR = {str(bool(common_sense)).lower()}\n' + probe_source,
                         encoding="utf-8")
        commands = work / f"inventory-{phase}.txt"
        commands.write_text(command_text, encoding="ascii")
        return run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=120)

    create = play("create", f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\nwait 0.45\n"
                  "give Hammer 1\ngive Bag_Schoolbag 1\ngive Screwdriver 1\nwait 0.3\n"
                  "item_state Hammer cond 3\nwait 0.25\nitem_state Hammer cond 0\ninventory list\n"
                  "wait 0.25\nsave\nwait 1\n")
    assert "Inventory/save probe saw worn condition 3" in create, create
    assert "Inventory/save probe OnSave captured the broken hammer" in create, create
    assert "Inventory/save probe OnPostSave confirmed the explicit save" in create, create
    assert "Inventory/save probe OnSave captured the quit sentinel" in create, create
    for reason, slot in (("script", 1), ("quit", 0)):
        name = f"slot{slot}.pzsv.cbor"
        assert re.search(rf"(?m)^harness: save \({reason}\).*, slot {slot}$", create), create
        assert f"PZ: RE Workshop Runtime: Saved Workshop ModData: {name}\n" in create, create
        assert (slot_dir / name).is_file() and (slot_dir / f"{name}.workshop").is_file(), create

    reopen = play("reopen", f"load {world}\nwait 0.75\ninventory list\nwait 0.5\n")
    assert f"harness: loaded {world} (save 2, " in reopen, reopen
    assert "PZ: RE Workshop Runtime: Read Workshop ModData: slot0.pzsv.cbor\n" in reopen, reopen
    assert "Inventory/save probe OnInitGlobalModData restored the save" in reopen, reopen
    assert "Inventory/save probe restored global, player, item and square data" in reopen, reopen
    assert "Inventory/save probe restored the quit sentinel" in reopen, reopen
    if common_sense:
        assert "Inventory/save probe Common Sense Quick Sit preference saved" in create, create
        assert "Inventory/save probe Common Sense Quick Sit preference restored" in reopen, reopen

    for output in (create, reopen):
        engine = re.search(r"harness: inventory (\d+) items in \d+ stacks, ([\d.]+) / (\d+)", output)
        lua = re.search(r"Inventory/save probe inventory (\d+) items, ([\d.]+) / (\d+)", output)
        assert engine and lua and engine.groups() == lua.groups(), output
        if common_sense:
            assert "Inventory/save probe Common Sense inventory reader found both tools" in output, output

    separate_world = f"{world}_separate"
    separate = play("separate", f"save_world {separate_world}\nwarp 8066.5 11711.5 0\nwait 0.5\n")
    _, selected, after_selection = separate.partition(f"harness: save world {separate_world}\n")
    assert selected and "Inventory/save probe separate world is clean" in after_selection, separate
    assert original == (sha(executable), sha(items))
    for output in (create, reopen, selected + after_selection):
        for line in output.splitlines():
            if line.startswith(("Inventory/save probe", "harness: inventory", "harness: item_state",
                                "harness: loaded", "harness: save (", "harness: save world", "harness: done",
                                "PZ: RE Workshop Runtime: Saved Workshop ModData:",
                                "PZ: RE Workshop Runtime: Read Workshop ModData:")):
                print(line)
    print("Verified inventory and save/reload in three separate graphical launches.")


def verify_world(fork, work, java_home, workshop, stock=None):
    classes = work / "world-classes"
    classes.mkdir()
    sdk = fork / "workshop-bridge" / "runtime" / "bridge.jar"
    run("javac", "--release", "17", "-classpath", sdk, "-d", classes, REPO / "tests" / "NativeWorldProbe.java")
    manifest = work / "world-probe.mf"
    manifest.write_text("Manifest-Version: 1.0\nPzre-Entrypoint: NativeWorldProbe\n\n", encoding="ascii")
    jar = work / "NativeWorldProbe.jar"
    run("jar", "--create", "--file", jar, "--manifest", manifest, "-C", classes, ".")
    commands = work / "town.txt"
    commands.write_text("warp 8066.5 11711.5 0\nwait 2\nwarp 8180.5 11690.5 0\nwait 2\n", encoding="ascii")
    jvm = ["--java-home", java_home] if java_home else []
    run(INSTALLER, "runtime-config", "--fork", fork, "--workshop", workshop, "--mods", "Viewpoint", "--java", jar, *jvm)
    captured = sdk.with_name("world-probe-tiles.tsv")
    captured.unlink(missing_ok=True)
    try:
        output = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork)
        proof = "\n".join(line for line in output.splitlines() if "World probe" in line or "AssertionError" in line)
        assert "World probe verified both camera positions and streamed tile stacks" in proof, proof
        print(proof)
        if stock:
            profile = sdk.with_name("profile.tsv").read_text(encoding="utf-8").splitlines()
            viewpoint = next(Path(row.split("\t")[3]) for row in profile if row.startswith("zb\tViewpoint\t"))
            classpath = f"{classes};{stock / 'projectzomboid.jar'};{viewpoint}"
            run("javac", "-classpath", classpath, "-d", classes, REPO / "tests" / "ViewpointWorldProbe.java")
            rendered = run(stock / "jre64/bin/java.exe", "--enable-native-access=ALL-UNNAMED",
                           "-classpath", classpath, "viewpoint.world.ViewpointWorldProbe", captured, stock, viewpoint,
                           cwd=work)
            assert "Original Viewpoint rendered 73 captured street layers" in rendered, rendered
            print(rendered.strip())
    finally:
        captured.unlink(missing_ok=True)


def main():
    global INSTALLER
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path)
    parser.add_argument("--java-home", type=Path)
    parser.add_argument("--reuse-copy", type=Path, help="An existing disposable copy with matching native data")
    parser.add_argument("--installer", type=Path, default=INSTALLER, help="Use this staged Workshop Bridge package")
    parser.add_argument("--source-linked-workshop", type=Path, help="Run the tests with this verified Workshop build")
    parser.add_argument("--room-loot", action="store_true", help="Verify loot changes in a graphical world")
    parser.add_argument("--zombies", action="store_true", help="Verify the town world and zombie bindings")
    parser.add_argument("--fpe-simulation", action="store_true", help="Check the FPE Lua API against live fork zombies")
    parser.add_argument("--java-actors", action="store_true", help="Check EF4 Java actor and render feeds across reloads")
    parser.add_argument("--array-list", action="store_true", help="Check Lua ArrayList and live inventory queries across a reload")
    parser.add_argument("--inventory-save", action="store_true", help="Verify live inventory across a save and relaunch")
    parser.add_argument("--dropped-items", action="store_true", help="Verify ground items across a save and relaunch")
    parser.add_argument("--tile-objects", action="store_true", help="Verify tile stacks and object data across a save and relaunch")
    parser.add_argument("--vehicles", action="store_true", help="Verify vehicle reads across a save and relaunch")
    parser.add_argument("--animals", action="store_true", help="Verify bridge animal simulation across a save and relaunch")
    parser.add_argument("--global-objects", action="store_true", help="Verify the stock global-object registry across a save and relaunch")
    parser.add_argument("--skills", action="store_true", help="Verify the native skill and XP bindings across a save and relaunch")
    parser.add_argument("--common-sense", type=Path, help="Run the probe with the unchanged Common Sense Reborn mod")
    parser.add_argument("--playable-mods", type=Path, help="Run a new and reopened world with these mod IDs enabled together")
    parser.add_argument("--local-mods", type=Path, help="Local mod directory for the Playable batch")
    parser.add_argument("--playable-report", type=Path, default=REPO / "verification/de755460d-playable-61.json",
                        help="Write the Playable batch's per-mod results to this JSON file")
    parser.add_argument("--playable-baseline", type=Path, help="Compare both launches with an earlier report of the same mod selection")
    parser.add_argument("--viewpoint-workshop", type=Path, help="Also verify live Vulkan world capture with Viewpoint selected")
    parser.add_argument("--stock", "--viewpoint-stock", type=Path,
                        help="The stock 42.22.2 install for testing original Java API linkage and optional Viewpoint rendering")
    args = parser.parse_args()
    INSTALLER = args.installer.resolve()
    if args.playable_mods and (not args.local_mods or not args.stock):
        parser.error("--playable-mods requires --local-mods and --stock")
    if args.java_actors and not args.stock:
        parser.error("--java-actors requires --stock")
    if (args.animals or args.global_objects or args.skills) and not args.stock:
        parser.error("--animals, --global-objects, and --skills require --stock")
    world_probes = args.dropped_items or args.tile_objects or args.vehicles or args.animals or args.global_objects or args.skills
    source = args.fork.resolve()
    work_root = REPO / ".work"
    work_root.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="runtime-test-", dir=work_root) as temporary:
        work = Path(temporary)
        fork = work / "pzre"
        if args.reuse_copy:
            fork = args.reuse_copy.resolve()
            if fork == source or source in fork.parents:
                parser.error("--reuse-copy requires a separate disposable installation")
            for relative in [Path("pz.exe"), Path("data/items/items.txt")]:
                if sha(source / relative) != sha(fork / relative):
                    parser.error("--reuse-copy must have matching original executable and item data")
        else:
            clone(source, fork, graphical=args.zombies or args.fpe_simulation or args.java_actors or args.array_list or args.inventory_save or
                  world_probes or args.playable_mods or args.room_loot or args.viewpoint_workshop is not None)
        linked = stage_source_linked_workshop(fork, args.source_linked_workshop.resolve()) if args.source_linked_workshop else None
        stock = args.stock.resolve() if args.stock else None
        if args.zombies or args.fpe_simulation or args.java_actors or args.array_list or args.inventory_save or world_probes or args.playable_mods:
            common_sense = args.common_sense.resolve() if args.common_sense else None
            if (common_sense or args.playable_mods) and not (fork / "pzrbak.exe").is_file():
                shutil.copy2(source / "pzrbak.exe", fork / "pzrbak.exe")
            if args.zombies:
                verify_zombies(fork, work, args.java_home, stock, common_sense)
            if args.fpe_simulation:
                verify_fpe_simulation(fork, work)
            if args.java_actors:
                configure_java_actors(fork, work, args.java_home, stock)
                verify_java_actors(fork, work)
            if args.array_list:
                verify_array_list(fork, work, args.java_home, stock)
            if args.inventory_save:
                verify_inventory_save(fork, work, args.java_home, stock, common_sense)
            if world_probes:
                verify_dropped_items(fork, work, args.java_home, stock, common_sense,
                                     tile_objects=args.tile_objects, vehicles=args.vehicles, animals=args.animals,
                                     global_objects=args.global_objects, skills=args.skills)
            if args.playable_mods:
                verify_playable(fork, work, args.java_home, stock, args.local_mods.resolve(),
                                args.playable_mods.resolve(), args.playable_report.resolve(), args.playable_baseline)
            if linked and sha(fork / "pz-workshop.exe") != linked:
                raise ValueError("The test changed the source-linked Workshop launcher")
            return
        verify(fork, work, args.java_home, stock)
        if args.room_loot:
            verify_room_loot(fork, work, stock)
        if args.viewpoint_workshop:
            verify_world(fork, work, args.java_home, args.viewpoint_workshop.resolve(), stock)
        if linked and sha(fork / "pz-workshop.exe") != linked:
            raise ValueError("The test changed the source-linked Workshop launcher")


if __name__ == "__main__":
    main()

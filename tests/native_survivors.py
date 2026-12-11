"""Exercise fork-backed survivor persistence and a stock-linked IsoCell Mixin."""

import argparse
import json
from pathlib import Path
import uuid

from native_runtime import INSTALLER, REPO, run


def configure(fork, work, java_home, stock, installer):
    run(installer, "runtime-install", "--fork", fork)
    runtime = fork / "workshop-bridge/runtime"
    assert (runtime / "layout.txt").read_text(encoding="ascii").strip() == "ef4deb575"
    classpath = ";".join(map(str, (stock / "projectzomboid.jar", runtime / "fjl.jar", runtime / "bridge.jar")))
    local = work / "mods"
    for role, package in (("Survivor", "survivors"), ("CellRender", "cellrender")):
        mod_id = f"PZRENative{role}Probe"
        classname = f"Native{role}Plugin"
        classes = work / f"{package}-classes"
        meta = classes / "META-INF"
        java = local / mod_id / "42/java"
        meta.mkdir(parents=True, exist_ok=True)
        java.mkdir(parents=True, exist_ok=True)
        (java.parent / "mod.info").write_text(f"id={mod_id}\nname=Native {role} Probe\n", encoding="ascii")
        manifest = {
            "schemaVersion": 1,
            "id": f"pzre.test.{role.lower()}",
            "name": f"Native {role} Probe",
            "version": "1.0.0",
            "minimumLoaderVersion": "0.6.11",
            "environment": "CLIENT",
            "entrypoints": {"common": [f"bridgeprobe.{package}.{classname}"]},
        }
        sources = [REPO / f"tests/{classname}.java"]
        if role == "CellRender":
            mixin = "pzre.cell.render.mixins.json"
            manifest.update({"transforming": True, "mixinConfigs": {"common": [mixin]}})
            (classes / mixin).write_text(json.dumps({
                "required": True,
                "minVersion": "0.8.7",
                "target": "@env(PREINIT)",
                "compatibilityLevel": "JAVA_17",
                "package": "bridgeprobe.cellrender.mixins",
                "mixins": ["NativeCellRenderMixin"],
                "injectors": {"defaultRequire": 1},
            }), encoding="utf-8")
            sources.append(REPO / "tests/NativeCellRenderMixin.java")
        (meta / "faded-java-mod.json").write_text(json.dumps(manifest), encoding="utf-8")
        run(java_home / "bin/javac.exe", "--release", "17", "-proc:none", "-classpath", classpath, "-d", classes, *sources)
        run(java_home / "bin/jar.exe", "--create", "--file", java / f"{classname}.jar", "-C", classes, ".")
    workshop = work / "workshop"
    workshop.mkdir(exist_ok=True)
    run(installer, "runtime-config", "--fork", fork, "--steam", stock.parents[2], "--workshop", workshop,
        "--local", local, "--mods", "PZRENativeSurvivorProbe,PZRENativeCellRenderProbe", "--java-home", java_home,
        "--lua", REPO / "tests/NativeSurvivorProbe.lua", "--lua", REPO / "tests/NativeCellRenderProbe.lua")


def verify_outputs(world, create, reopen):
    _, loaded, after = create.partition(f"harness: loaded {world}")
    cell = "Java cell render probe world"
    assert loaded and f"harness: loaded {world}" in reopen, "The native save did not reload"
    assert create.count(cell) >= 2 and cell in after and cell in reopen, "The IsoCell Mixin missed a world"
    assert "Java survivor probe moved actor" in create and "Java survivor probe captured actor" in create, "Actor did not move and save"
    assert "Java survivor probe retired the old-world handle" in after, "Old actor handle was not retired"
    for output in (after, reopen):
        assert "Java survivor probe restored actor" in output and "new body submissions" in output, "Actor did not reload and draw"


def verify(fork, work):
    world = "bridge_survivor_" + uuid.uuid4().hex[:10]

    def play(name, script):
        commands = work / f"{name}.txt"
        commands.write_text(script, encoding="ascii")
        output = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=90, retry_reopen=True)
        (work / f"{name}.log").write_text(output, encoding="utf-8")
        for line in output.splitlines():
            if line.startswith(("Java survivor probe ", "Java cell render probe ", "harness: loaded ")):
                print(line)
        return output

    create = play("create", f"save_world {world}\nzombies clear\nwarp 8067.5 11711.5 0\n"
                  f"hour 13\nfog 0\nclouds 0\nzoom 0.7\nwait 4\nsave\nwait 0.6\nload {world}\nwait 3\n")
    reopen = play("reopen", f"load {world}\nwait 2.5\n")
    verify_outputs(world, create, reopen)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fork", type=Path, required=True, help="Disposable ef4deb575 copy")
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--java-home", type=Path, required=True)
    parser.add_argument("--stock", type=Path, required=True)
    parser.add_argument("--installer", type=Path, default=INSTALLER)
    parser.add_argument("--setup-only", action="store_true")
    args = parser.parse_args()
    fork, work = args.fork.resolve(), args.work.resolve()
    configure(fork, work, args.java_home, args.stock, args.installer.resolve())
    if not args.setup_only:
        verify(fork, work)

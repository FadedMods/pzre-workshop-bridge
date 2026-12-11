"""Verify the ef4 native item move using stock Java types and matching Mixin endpoints."""

import argparse
import json
import re
import uuid
from pathlib import Path

from native_runtime import INSTALLER, REPO, run


def configure(fork, work, java_home, stock, installer):
    run(installer, "runtime-install", "--fork", fork)
    runtime = fork / "workshop-bridge/runtime"
    assert (runtime / "layout.txt").read_text(encoding="ascii").strip() == "ef4deb575"
    classes = work / "classes"
    metadata = classes / "META-INF"
    metadata.mkdir(parents=True, exist_ok=True)
    (metadata / "faded-java-mod.json").write_text(json.dumps({
        "schemaVersion": 1,
        "id": "pzre.test.transactions",
        "name": "Native Transaction Probe",
        "version": "1.0.0",
        "environment": "CLIENT",
        "minimumLoaderVersion": "0.6.11",
        "entrypoints": {"common": ["bridgeprobe.transactions.NativeTransactionPlugin"]},
        "transforming": True,
        "mixinConfigs": {"common": ["native-transaction-probe.mixins.json"]},
    }), encoding="utf-8")
    (classes / "native-transaction-probe.mixins.json").write_text(json.dumps({
        "required": True,
        "minVersion": "0.8.7",
        "target": "@env(PREINIT)",
        "package": "bridgeprobe.transactions.mixin",
        "compatibilityLevel": "JAVA_17",
        "mixins": ["NativeTransactionEntryAccess", "NativeTransactionMoveMixin"],
    }), encoding="utf-8")
    local = work / "local"
    java = local / "NativeTransactionProbe/42/java"
    java.mkdir(parents=True, exist_ok=True)
    (java.parent / "mod.info").write_text("id=PZRETransactionProbe\nname=Native Transaction Probe\n", encoding="ascii")
    compile_path = ";".join(map(str, (stock / "projectzomboid.jar", runtime / "fjl.jar")))
    run(java_home / "bin/javac.exe", "--release", "17", "-proc:none", "-classpath", compile_path, "-d", classes,
        *(REPO / "tests" / name for name in ("NativeTransactionPlugin.java", "NativeTransactionEntryAccess.java",
                                              "NativeTransactionMoveMixin.java")))
    run(java_home / "bin/jar.exe", "--create", "--file", java / "NativeTransactionProbe.jar", "-C", classes, ".")
    workshop = work / "workshop"
    workshop.mkdir(exist_ok=True)
    run(installer, "runtime-config", "--fork", fork, "--steam", stock.parents[2], "--workshop", workshop,
        "--local", local, "--mods", "PZRETransactionProbe", "--java-home", java_home)


def verify(fork, work):
    world = "bridge_transaction_" + uuid.uuid4().hex[:12]

    def phase(name, script):
        commands = work / (name + ".txt")
        commands.write_text(script, encoding="ascii")
        output = run(fork / "pz-workshop.exe", "-run", commands, cwd=fork, timeout=90, retry_reopen=True)
        (work / (name + ".log")).write_text(output, encoding="utf-8")
        for line in output.splitlines():
            if line.startswith(("Java transaction probe ", "harness: grab ", "harness: done", "harness: loaded")):
                print(line)
        return output

    tile = "world_menu 8066.5 11711.5\ngrab one\nwait 2\ninventory list\n"
    create = phase("create", f"save_world {world}\nzombies clear\nwarp 8066.5 11711.5 0\nwait 0.75\n"
                   "give Hammer 1 floor\nwait 0.25\n" + tile + "save\nwait 0.5\n")
    hammer = re.search(r"(?m)^Java transaction probe committed Base\.Hammer (\d+)$", create)
    assert hammer, create
    reopen = phase("reopen", f"load {world}\nwait 1\ngive Screwdriver 1 floor\nwait 0.25\n" + tile)
    assert f"Java transaction probe loaded Hammer {hammer[1]}" in reopen, reopen
    assert re.search(r"(?m)^Java transaction probe committed Base\.Screwdriver \d+$", reopen), reopen


def main():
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


if __name__ == "__main__":
    main()

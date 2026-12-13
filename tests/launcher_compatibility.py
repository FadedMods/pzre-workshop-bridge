"""Check the packaged launcher's engine guard and Build 42 dependency reporting offline."""

import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile

from embedded_fjl import run, sha
from launcher_selection import REPO, RUNTIME


def verify(work, args):
    fork = work / "fork"
    (fork / "pzre").mkdir(parents=True)
    original = fork / "pz.exe"
    shutil.copyfile(args.fork / "pz.exe", original)
    before = sha(original)
    run(args.installer, "runtime-install", "--fork", fork)
    assert sha(original) == before
    layout = fork / RUNTIME / "layout.txt"
    assert layout.read_text().strip() == args.layout
    launch_hash = sha(fork / "pz-workshop.exe")

    # An update can preserve length and timestamp. Only change our temporary copy.
    stamp = original.stat()
    with original.open("r+b") as image:
        image.seek(-1, os.SEEK_END)
        changed = image.read(1)[0] ^ 1
        image.seek(-1, os.SEEK_END)
        image.write(bytes([changed]))
    os.utime(original, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
    try:
        run(args.installer, "runtime-install", "--fork", fork)
    except RuntimeError as error:
        assert "Unsupported PZ:RE build" in str(error) and sha(original).lower() in str(error).lower(), error
    else:
        raise AssertionError("The launcher reused an incompatible cached engine")
    assert sha(fork / "pz-workshop.exe") == launch_hash
    assert layout.read_text().strip() == args.layout

    workshop = work / "108600"
    for index, (name, fields) in enumerate({
        "ExampleBase": "versionMin=42.22\nversionMax=42.22\n",
        "ExampleAddon": "require=ExampleBase\n",
        "ExampleSkin": "require=ExampleAddon\n",
        "Independent": "",
    }.items()):
        root = workshop / str(10001 + index) / "mods" / name
        (root / "common").mkdir(parents=True)
        (root / "common/mod.info").write_text(f"id={name}\n" + fields, encoding="ascii")
        scripts = root / "42/media/lua/shared"
        scripts.mkdir(parents=True)
        (scripts / "startup.lua").write_text("return true\n", encoding="ascii")

    for version in ("42.22.9", "42.23.0"):
        report = work / "scan.json"
        run(args.installer, "scan", "--version", version, "--workshop", workshop, "--json", report)
        catalog = json.loads(report.read_text(encoding="utf-8-sig"))
        mods = {mod["Id"]: mod for mod in catalog["Mods"]}
        assert mods["Independent"]["Status"] == "Lua startup candidate"
        assert not mods["Independent"]["RuntimeBlocker"]
        if version == "42.22.9":
            assert all(not mod["RuntimeBlocker"] for mod in mods.values())
            assert mods["ExampleBase"]["Status"] == "Lua startup candidate"
        else:
            assert mods["ExampleBase"]["Status"] == "Wrong stock build"
            for name in ("ExampleAddon", "ExampleSkin"):
                blocker = mods[name]["RuntimeBlocker"]
                assert "ExampleBase" in blocker and "versionMax=42.22" in blocker, blocker
    print(f"{args.layout} installation, unknown engine rejection, Lua detection and dependency bounds passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path)
    parser.add_argument("--layout", required=True)
    parser.add_argument("--installer", required=True, type=Path)
    args = parser.parse_args()
    args.installer = args.installer.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="launcher-compat-", dir=REPO / ".work") as folder:
        verify(Path(folder), args)


if __name__ == "__main__":
    main()

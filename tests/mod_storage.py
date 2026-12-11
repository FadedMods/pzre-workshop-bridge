"""Check Build 42.23 mod storage through the packaged runtime in two processes."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from embedded_fjl import run
from launcher_selection import REPO, RUNTIME


BETA = """
function pzreStorageFromBeta()
    local own = getModStorage()
    local alpha = getModStorage("StorageAlpha")
    assert(not own:exists("preferences/value.txt"))
    assert(alpha:exists("preferences/value.txt"))
end
"""


ALPHA = r"""
local storage = getModStorage()
assert(getModStorage("OldStorageAlpha"):exists("preferences/renamed.ini"))
assert(storage:exists("preferences/legacy.ini"))
assert(not storage:delete("preferences/legacy.ini"))
assert(not pcall(getModStorage, "StorageBeta"))
assert(not pcall(storage.writer, storage, "../outside.ini"))
assert(not pcall(storage.writer, storage, "folder/NUL.ini"))
assert(not pcall(storage.writer, storage, "folder/file.PS1"))
assert(not pcall(storage.reader, storage, "C:/outside.ini"))
assert(not pcall(storage.writer, storage, "folder/file. "))
assert(storage:reader("absent.ini") == nil)

local reader = storage:reader("preferences/value.txt")
if reader then
    assert(reader:readLine() == "initial")
    assert(reader:readLine() == "appended")
    assert(reader:readLine() == nil)
    reader:close()
    pzreStorageFromBeta()
    assert(storage:delete("preferences/value.txt"))
    assert(not storage:exists("preferences/value.txt"))
    print("mod storage reopened")
else
    local writer = storage:writer("preferences\\value.txt")
    writer:writeln("initial")
    writer:close()
    local appender = storage:appender("preferences/value.txt")
    appender:writeln("appended")
    appender:close()
    local files = storage:list("preferences")
    assert(files:size() == 3 and files:contains("value.txt"))
    assert(files:contains("legacy.ini") and files:contains("renamed.ini"))
    pzreStorageFromBeta()
    print("mod storage created")
end
"""


def verify(args, work):
    fork = args.fork
    local = work / "mods"
    preference_folder = work.name
    for name, script, fields in (("StorageAlpha", ALPHA, "require=StorageBeta\nrenamedFromId=OldStorageAlpha\n"),
                                 ("StorageBeta", BETA, "")):
        root = local / name / "42"
        scripts = root / "media/lua/shared"
        scripts.mkdir(parents=True)
        (root / "mod.info").write_text(f"id={name}\n" + fields, encoding="ascii")
        (scripts / (name + ".lua")).write_text(script.replace("preferences", preference_folder), encoding="ascii")

    outsider = work / "UnownedStorageProbe.lua"
    outsider.write_text('assert(not pcall(getModStorage))\nassert(not pcall(getModStorage, "StorageAlpha"))\n',
                        encoding="ascii")
    workshop = work / "empty-workshop"
    workshop.mkdir()
    run(args.installer, "runtime-install", "--fork", fork)
    runtime = fork / RUNTIME
    profile = runtime / "profile.tsv"
    original_profile = profile.read_bytes() if profile.exists() else None
    try:
        run(args.installer, "runtime-config", "--fork", fork, "--version", "42.23.0", "--steam", args.steam,
            "--local", local, "--workshop", workshop, "--mods", "StorageAlpha", "--lua", outsider)
        selected = profile.read_bytes()
    finally:
        if original_profile is not None:
            profile.write_bytes(original_profile)
        else:
            profile.unlink(missing_ok=True)

    for filename in (f"mod_storage/oldstoragealpha/{preference_folder}/renamed.ini", f"lua-cache/{preference_folder}/legacy.ini"):
        file = runtime / filename
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text("seed\n", encoding="ascii")

    commands = work / "commands.txt"
    commands.write_text("warp 8066.5 11711.5 0\nwait 0.2\n", encoding="ascii")
    snapshot = "launch-" + os.urandom(16).hex() + ".tsv"
    environment = dict(os.environ, PZRE_WORKSHOP_PROFILE=snapshot)
    for phase in ("created", "reopened"):
        (runtime / snapshot).write_bytes(selected)
        process = subprocess.run([str(fork / "pz-workshop.exe"), "-headless", "-run", str(commands)],
                                 cwd=fork, env=environment, timeout=120, capture_output=True, text=True, errors="replace")
        assert process.returncode == 0, process.stdout + process.stderr
        report = (runtime / "loaded.tsv").read_text(encoding="utf-8", errors="replace")
        assert all(f"{name}.lua\tok" in report for name in ("StorageAlpha", "StorageBeta", "UnownedStorageProbe")), report
        assert f"mod storage {phase}" in process.stdout + process.stderr
        file = runtime / "mod_storage/storagealpha" / preference_folder / "value.txt"
        if phase == "created":
            assert file.read_text(encoding="ascii") == "initial\nappended\n"
        else:
            assert not file.exists()
        print(f"Mod storage {phase}: all packaged startup checks passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path, help="Disposable fork with baked assets for a headless launch")
    parser.add_argument("--installer", required=True, type=Path)
    parser.add_argument("--steam", required=True, type=Path)
    args = parser.parse_args()
    for attribute in ("fork", "installer", "steam"):
        setattr(args, attribute, getattr(args, attribute).resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="mod-storage-", dir=REPO / ".work") as directory:
        verify(args, Path(directory))


if __name__ == "__main__":
    main()

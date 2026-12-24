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
local nested = assert(require("StorageNested"))
assert(nested == require("Extra/StorageNested") and nested == require("Lib/Extra/StorageNested"))
assert(pzreNestedLoads == 1)
assert(not pcall(require, "DuplicateStorageModule"))
assert(not pcall(require, "../StorageBeta"))
local function bundled(id, path, wanted, ...)
    local stream = assert(getModFileReader(id, path, ...), path)
    assert(stream:readLine() == wanted and stream:readLine() == nil, wanted)
    stream:close()
end
bundled("StorageAlpha", "catalog/override.dat", "version")
bundled("storagealpha", "catalog\\common.dat", "common", false)
bundled("StorageBeta", "shared.dat", "dependency", true)
assert(getModFileReader("StorageAlpha", "catalog/absent.dat", true) == nil)
assert(getModFileReader("StorageAlpha", "../outside.dat") == nil)
assert(getModFileReader("StorageAlpha", "catalog/../../outside.dat") == nil)
assert(getModFileReader("StorageAlpha", "NUL.dat") == nil)
assert(getModFileReader("Unknown", "catalog/common.dat") == nil)
assert(getModFileReader("StorageAlpha", "C:/outside.dat") == nil)
local storage = getModStorage()
local borders = storage:writer("lines.txt")
local first, long = string.rep("x",8191), string.rep("y",24576)
borders:write(first .. "\r\n\rfoo\n\n" .. long .. "\rfin\0al")
borders:close()
local lines = assert(storage:reader("lines.txt"))
for _,expected in ipairs({first,"","foo","",long,"fin\0al"}) do
    assert(lines:readLine()==expected)
end
assert(lines:readLine()==nil and lines:readLine()==nil)
lines:close()
assert(storage:delete("lines.txt"))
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
        root.mkdir(parents=True)
        scripts = (root if name == "StorageAlpha" else root.parent / "common") / "media/lua/shared"
        scripts.mkdir(parents=True)
        (root / "mod.info").write_text(f"id={name}\n" + fields, encoding="ascii")
        (scripts / (name + ".lua")).write_text(script.replace("preferences", preference_folder), encoding="ascii")

    alpha = local / "StorageAlpha"
    scripts = alpha / "42/media/lua/shared"
    (scripts / "Lib/Extra").mkdir(parents=True)
    (scripts / "Lib/Extra/StorageNested.lua").write_text(
        "pzreNestedLoads = (pzreNestedLoads or 0) + 1\nreturn {}\n", encoding="ascii")
    for folder in ("Lib", "Lib/Extra"):
        (scripts / folder / "DuplicateStorageModule.lua").write_text("return true\n", encoding="ascii")
    for branch, name, value in (("common", "override", "wrong"), ("42", "override", "version"),
                                ("common", "common", "common"), ("43", "override", "future")):
        folder = alpha / branch / "catalog"
        folder.mkdir(parents=True, exist_ok=True)
        (folder / (name + ".dat")).write_text(value + "\n", encoding="ascii")
    (alpha / "outside.dat").write_text("not bundled\n", encoding="ascii")
    (local / "StorageBeta/42/shared.dat").write_text("dependency\n", encoding="ascii")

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
        assert all(not (alpha / branch / "catalog/absent.dat").exists() for branch in ("42", "common"))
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

"""Verify the launcher-owned FJL runtime without an external loader or a full game copy."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import zipfile

from launcher_selection import REPO, RUNTIME, compile_probe


HOST = """
using System;
using System.IO;
using System.Runtime.InteropServices;

static class EmbeddedFjlHost {
    [DllImport("PzreWorkshopRuntime.dll", CharSet=CharSet.Unicode, ExactSpelling=true)]
    private static extern IntPtr PzreCreateFileW(string name, uint access, uint share, IntPtr security,
        uint disposition, uint flags, IntPtr template);
    [DllImport("Kernel32.dll")]
    private static extern bool CloseHandle(IntPtr handle);

    static int Main() {
        if (Environment.GetEnvironmentVariable("PZRE_WORKSHOP_PROFILE") == null) return 1;
        IntPtr file = PzreCreateFileW("data/items/items.txt", 0x80000000u, 1, IntPtr.Zero, 3, 0, IntPtr.Zero);
        if (file == new IntPtr(-1)) return 2;
        CloseHandle(file);
        File.WriteAllText("offline-startup-done.txt", "OK");
        return 0;
    }
}
"""

PLUGIN = """
package bridgeprobe.embedded;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.LoaderConstants;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import pzre.bridge.FjlRuntimeHost;
import zombie.Lua.LuaManager;

public final class LoaderProbe implements FJLPlugin {
    private String version;
    private boolean isolated;

    @Override public void onLoad(FJLContext context) throws Exception {
        version = context.getLoaderVersion().toString();
        var origin = Path.of(LoaderConstants.class.getProtectionDomain().getCodeSource().getLocation().toURI()).toRealPath();
        if (!origin.equals(Path.of("workshop-bridge/runtime/fjl.jar").toRealPath()))
            throw new IllegalStateException("FJL came from outside the launcher runtime");
        isolated = LuaManager.GlobalObject.getActivatedMods().equals(List.of("FjlProbe"));
        if (isolated) context.getRuntime().export("version", List.of(), arguments -> version);
    }

    @Override public void onGameReady() throws Exception {
        if (isolated) {
            FjlRuntimeHost.frame(true, true, 1, false);
            if (!version.equals(FjlRuntimeHost.callJava("pzre.embeddedprobe", "version", new Object[0])))
                throw new IllegalStateException("Embedded FJL export did not reach the registered plugin");
            Files.writeString(Path.of("embedded-export-ready.txt"), "OK");
        }
        Files.writeString(Path.of("embedded-java-ready.txt"), version);
    }
}
"""

LUA = """
local bridge = assert(FadedJavaLoaderBridge)
assert(bridge.isAvailable())
assert(bridge.getLoaderVersion() == "0.6.15")
assert(bridge.getStatusText() == "FJL v0.6.15 active")
assert(type(bridge.callJava) == "function")
assert(bridge.getPluginManifestJson():find('"schemaVersion"', 1, true))
assert(not getActivatedMods():contains("FadedJavaLoaderBridge"))
print("Lua observed the launcher-owned FJL 0.6.15 facade")
"""


def run(*args, cwd=REPO):
    result = subprocess.run([str(arg) for arg in args], cwd=cwd, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n{result.stdout}")
    return result.stdout


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(work, args):
    fork = work / "fork"
    (fork / "pzre").mkdir(parents=True)
    for name in ("pz.exe", "data/items/items.txt", "data/items/loot.txt", "data/zombie/wardrobe.zmsh.cbor"):
        dest = fork / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.fork / name, dest)
    run(args.installer, "runtime-install", "--fork", fork)
    runtime = fork / RUNTIME
    assert (runtime / "layout.txt").read_text().strip() == "5ac21e1a8"
    embedded = runtime / "fjl.jar"
    with zipfile.ZipFile(embedded) as jar:
        assert "Implementation-Version: 0.6.15" in jar.read("META-INF/MANIFEST.MF").decode()

    local = work / "mods"
    mod = local / "FjlProbe" / "42"
    (mod / "java").mkdir(parents=True)
    (mod / "mod.info").write_text("id=FjlProbe\nrequire=FadedJavaLoaderBridge\n", encoding="ascii")
    plugin = work / "LoaderProbe.java"
    plugin.write_text(PLUGIN, encoding="ascii")
    classes = work / "classes"
    run(args.java_home / "bin/javac.exe", "--release", 17, "-cp", f"{embedded};{runtime / 'bridge.jar'}",
        "-d", classes, plugin)
    with zipfile.ZipFile(mod / "java/probe.jar", "w") as jar:
        classname = "bridgeprobe/embedded/LoaderProbe.class"
        jar.write(classes / classname, classname)
        jar.writestr("META-INF/faded-java-mod.json", json.dumps({
            "schemaVersion": 1, "id": "pzre.embeddedprobe", "name": "Embedded FJL probe", "version": "1.0.0",
            "environment": "CLIENT", "minimumLoaderVersion": "0.6.14",
            "entrypoints": {"common": ["bridgeprobe.embedded.LoaderProbe"]},
        }))

    selected = ["FjlProbe"]
    originals = {}
    if args.original_mods:
        for name in ("PZOptimized", "Deadflow", "EchoesOfHumanity", "FadedDepths"):
            source = args.original_mods / name / "42"
            copied = local / name / "42"
            (copied / "java").mkdir(parents=True)
            shutil.copyfile(source / "mod.info", copied / "mod.info")
            for archive in sorted((source / "java").glob("*.jar")):
                target = copied / "java" / archive.name
                shutil.copyfile(archive, target)
                assert sha(archive) == sha(target)
                originals[archive.name] = sha(target)
            selected.append(name)
    lua = work / "CheckEmbeddedFjl.lua"
    lua.write_text(LUA, encoding="ascii")
    empty_workshop = work / "empty-workshop"
    empty_workshop.mkdir()
    run(args.installer, "runtime-config", "--fork", fork, "--version", "42.23.0", "--steam", args.steam,
        "--local", local, "--workshop", empty_workshop, "--mods", ",".join(selected), "--lua", lua,
        "--java-home", args.java_home)
    profile = (runtime / "profile.tsv").read_text(encoding="utf-8-sig")
    active = [line.split("\t")[1] for line in profile.splitlines() if line.startswith("active\t")]
    assert active == selected, active
    assert not (local / "FadedJavaLoaderBridge").exists()
    assert not (fork / "FadedJavaLoader").exists()

    probe = compile_probe(work, "EmbeddedFjlHost", HOST)
    shutil.copyfile(probe, fork / "pz-workshop.exe")
    (runtime / "layout.txt").write_text("unmapped\n", encoding="ascii")
    print(run(args.installer, "runtime-launch", "--fork", fork), end="")
    done = fork / "offline-startup-done.txt"
    deadline = time.monotonic() + 25
    while not done.is_file() and time.monotonic() < deadline:
        time.sleep(0.1)
    report = (runtime / "loaded.tsv").read_text(encoding="utf-8", errors="replace")
    log = (runtime / "legacy/FadedJavaLoader/logs/legacy-java.log").read_text(encoding="utf-8", errors="replace")
    assert done.is_file(), report
    assert "CheckEmbeddedFjl.lua\tok" in report, report
    assert "java\tpzre.embeddedprobe\tok\tGAME_READY" in report, log
    assert (fork / "embedded-java-ready.txt").read_text() == "0.6.15"
    if len(selected) == 1:
        assert (fork / "embedded-export-ready.txt").read_text() == "OK"
        print("A Java export registered through FJL responded through the bridge runtime.")
    if args.receipt:
        args.receipt.write_text(json.dumps({"loader_version": "0.6.15", "fjl_sha256": sha(embedded),
            "installer_sha256": sha(args.installer), "engine_sha256": sha(fork / "pz.exe"), "mode": "offline startup",
            "selected": selected, "original_archives": originals, "java_export_checked": len(selected) == 1,
            "startup_report": report.splitlines()}, indent=2) + "\n", encoding="utf-8")
    for line in report.splitlines():
        if line.startswith(("mod\t", "java\t", "lua\t")):
            print(line)
    print("Embedded FJL 0.6.15 reached GAME_READY and exposed its real version to Lua.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path, help="Read a few startup assets from the pinned fork")
    parser.add_argument("--installer", required=True, type=Path)
    parser.add_argument("--java-home", required=True, type=Path)
    parser.add_argument("--steam", required=True, type=Path)
    parser.add_argument("--original-mods", type=Path, help="Also preflight original FJL archives from these packages")
    parser.add_argument("--receipt", type=Path)
    args = parser.parse_args()
    for name in ("fork", "installer", "java_home", "steam"):
        setattr(args, name, getattr(args, name).resolve(strict=True))
    scratch = (REPO / ".work").resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="fjl-offline-", dir=scratch) as directory:
        work = Path(directory).resolve(strict=True)
        assert work.parent == scratch
        verify(work, args)


if __name__ == "__main__":
    main()

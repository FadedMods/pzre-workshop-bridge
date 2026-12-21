"""Exercise FJL, ZombieBuddy compatibility, and Lua in one disposable process."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile
import time
import zipfile

from embedded_fjl import HOST, run, sha
from launcher_selection import REPO, RUNTIME, compile_probe


FJL_VERSION = "0.6.19"
FJL_ENTRY = "pzre.coexistenceprobe"
MOD_IDS = ("FjlDualProbe", "ZbProbe", "ZbNumberedProbe", "ZbRejectedProbe")

# Number and library behavior of Project Zomboid's Kahlua, which mods rely on.
# Each expected value was produced by the stock game's own Kahlua.
KAHLUA_PROBE = """
assert(("key" .. 100.0) == "key100", "key" .. 100.0)
assert(tostring(10 / 2) == "5", tostring(10 / 2))
assert(tostring(0.1 + 0.2) == "0.30000000000000004", tostring(0.1 + 0.2))
assert(tostring(1e15) == "1.0E15", tostring(1e15))
assert(string.format("%d", 2.5) == "2")
assert(string.sub("abcdef", 1.5, 3.7) == "abc")
assert(-7 % 3 == -1 and tostring(5 % 0) == "nan")
assert(math.atan2(1, 1) > 0.78 and math.pow(2, 10) == 1024 and math.log10(1000) == 3)
assert(loadstring("return 6 * 7")() == 42)
"""

FJL_PLUGIN = """
package bridgeprobe.dual;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.LoaderConstants;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.List;
import pzre.bridge.FjlRuntimeHost;
import zombie.Lua.LuaManager;
import zombie.characters.IsoPlayer;
import zombie.gameStates.MainScreenState;
import zombie.iso.IsoDirections;
import zombie.iso.objects.IsoGenerator;

public final class Plugin implements FJLPlugin {
    @Override public void onLoad(FJLContext context) throws Exception {
        var loader = Path.of(LoaderConstants.class.getProtectionDomain().getCodeSource().getLocation().toURI());
        if (!Files.isSameFile(loader, Path.of("workshop-bridge/runtime/fjl.jar")))
            throw new IllegalStateException("Loaded FJL from outside the bridge runtime");
        var version = context.getLoaderVersion().toString();
        context.getRuntime().export("version", List.of(), arguments -> version);
        if (RUNNING_IN_GAME) {
            context.getRuntime().export("grid", List.of(), arguments -> liveGrid());
            context.getRuntime().export("inventory", List.of(), arguments -> liveInventory());
            GENERATOR_EXPORT
        }
        Files.writeString(Path.of("fjl-loaded.txt"), version + "\\n", StandardOpenOption.CREATE, StandardOpenOption.APPEND);
    }

    @Override public void onGameReady() throws Exception {
        if (RUNNING_IN_GAME) return;
        FjlRuntimeHost.frame(true, true, 1, false);
        String version = checkLuaExports();
        Files.writeString(Path.of("fjl-export.txt"), version);
        MainScreenState.finishNativeBackground();

        // Retire the export tables and rerun the same initialization used on world reload.
        LuaManager.env.rawset("Coexistence", null);
        LuaManager.env.rawset("ZombieBuddy", null);
        LuaManager.init();
        Files.writeString(Path.of("zb-rebound.txt"), checkLuaExports());
    }

    private String checkLuaExports() {
        var probe = LuaManager.env.rawget("verifyCoexistenceExports");
        var result = LuaManager.caller.protectedCall(LuaManager.thread, probe);
        if (!result.isSuccess()) throw new IllegalStateException(result.getErrorString());
        return result.getFirst().toString();
    }

    private String liveGrid() {
        var player = IsoPlayer.getInstance();
        var square = player == null ? null : player.getCurrentSquare();
        var chunk = square == null ? null : square.getChunk();
        if (chunk == null || square.getZ() < chunk.getMinLevel() || square.getZ() > chunk.getMaxLevel())
            return "";
        var objects = square.getObjects();
        var sprite = objects.isEmpty() ? null : objects.get(0).getSpriteName();
        if (sprite == null) return "";
        return square.getX() + "," + square.getY() + "," + square.getZ() + "," + square.isSolidFloor()
                + "," + sprite;
    }

    private String liveInventory() {
        var player = IsoPlayer.getInstance();
        var inventory = player == null ? null : player.getInventory();
        if (inventory == null) return "";
        for (var item : inventory.getItems()) {
            if (!item.getFullType().equals("Base.Hammer")) continue;
            if (item.getContainer() != inventory || !inventory.contains(item))
                throw new IllegalStateException("Native hammer lost its inventory identity");
            return Integer.toUnsignedString(item.getID()) + "," + item.getCondition() + "," + item.getConditionMax()
                    + "," + item.getWeight() + "," + inventory.getCapacity() + "," + inventory.getContentsWeight();
        }
        return "";
    }

    GENERATOR_METHOD
}
"""

GENERATOR_METHOD = """
    private String liveGenerator() {
        var player = IsoPlayer.getInstance();
        var square = player == null ? null : player.getCurrentSquare();
        square = square == null ? null : square.getAdjacentSquare(IsoDirections.E);
        if (square == null) return "";
        for (var object : square.getObjects()) {
            if (!(object instanceof IsoGenerator generator)) continue;
            if (generator.getSquare() != square || !square.getObjects().contains(generator))
                throw new IllegalStateException("Lost the native generator's square identity");
            boolean active = generator.isActivated();
            boolean connected = generator.isConnected();
            float fuel = generator.getFuel();
            float power = generator.getTotalPowerUsing();
            int condition = generator.getCondition();
            if (active ? !connected || power <= 0 || fuel <= 0 || condition <= 0 : power != 0)
                throw new IllegalStateException("Native generator power does not match its switch state");
            return square.getX() + "," + square.getY() + "," + square.getZ() + "," + fuel
                    + "," + condition + "," + connected + "," + active + "," + power;
        }
        return "";
    }
"""

ZB_MAIN = """
package %s;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;

public final class Main {
    public static void main(String[] args) throws Exception {
        Files.writeString(Path.of("%s"), "ran\\n", StandardOpenOption.CREATE, StandardOpenOption.APPEND);
    }
}
"""

ZB_PATCH = """
package %s;

import java.nio.file.Files;
import java.nio.file.Path;
import me.zed_0xff.zombie_buddy.annotations.Patch;

@Patch(className = "%s", methodName = "renderBackground")
public final class MenuPatch {
    @Patch.OnExit
    public static void exit() throws Exception {
        Files.writeString(Path.of("zb-menu-patch.txt"), "patched");
    }
}
"""

ZB_LUA_API = """
package bridgeprobe.zb;

import me.zed_0xff.zombie_buddy.Exposer;
import zombie.iso.IsoGridSquare;

@Exposer.LuaClass(name = "Coexistence.ZbApi")
public final class ProbeApi {
    public static String ping() {
        return "ZbProbe";
    }

    public static String ammunition() {
        var base = zombie.scripting.objects.AmmoType.get(
                zombie.scripting.objects.ResourceLocation.of("Bullets_556"));
        if (base != zombie.scripting.objects.AmmoType.BULLETS_556) return "wrong base";
        var custom = zombie.scripting.objects.AmmoType.register("bridgeprobe:match", "Probe.Match");
        if (custom != zombie.scripting.objects.AmmoType.getByItemKey("Probe.Match").orElseThrow())
            return "wrong registration";
        zombie.inventory.InventoryItem item = new zombie.inventory.types.HandWeapon("Base.AssaultRifle");
        item.setAmmoType(custom);
        if (item.getAmmoType() != custom) return "wrong override";
        item.setAmmoType(null);
        if (item.getAmmoType() != null) return "clear failed";
        return base.getItemKey() + "/" + custom.getItemKey();
    }

    public static IsoGridSquare sameSquare(IsoGridSquare square) {
        return square;
    }
    AMMO_COMPONENT_TEST
    REWRITE_METHOD
    KAHLUA_CORE_METHOD
}
"""

# Optional isolated interop test. Exercise the original pure AmmoKind helper
# against the bridge's own tables and item, without installing any EFZ advice.
# Do not count this as loading the EFZ mod or receiving a native load callback.
AMMO_CLASS = "pz/escapefromzomboidfirearms/zb/AmmoKind.class"
AMMO_COMPONENT_TEST = """
    public static String savedRounds() {
        var weapon = new zombie.inventory.types.HandWeapon("EscapeFromZomboidFirearms.M4A1");
        var base = zombie.scripting.objects.AmmoType.BULLETS_556;
        var custom = zombie.scripting.objects.AmmoType.register("bridgeprobe:ap", "Probe.ArmorPiercing");
        weapon.setAmmoType(base);
        var rounds = pzre.bridge.NativeLua.newTable();
        rounds.rawset(1, base.getItemKey());
        rounds.rawset(2, custom.getItemKey());
        var data = weapon.getModData();
        data.rawset("AmmoList", rounds);
        data.rawset("TWAmmoKind", base.getItemKey());
        if (!pz.escapefromzomboidfirearms.zb.AmmoKind.restore(weapon)
            || weapon.getAmmoType() != custom) return "next round not applied";
        if (pz.escapefromzomboidfirearms.zb.AmmoKind.restore(weapon)) return "not idempotent";
        data.rawset("AmmoList", null);
        if (!pz.escapefromzomboidfirearms.zb.AmmoKind.restore(weapon)
            || weapon.getAmmoType() != base) return "empty magazine not restored";
        return "list/mark";
    }
"""

ZB_KAHLUA_CORE_METHOD = """
    public static boolean verifyKahluaCore(Double fromLua) {
        var number = se.krka.kahlua.vm.KahluaUtil.toDouble(7L);
        if (fromLua != number || se.krka.kahlua.vm.KahluaUtil.rawTonumber(" 7 ") != number
            || se.krka.kahlua.vm.KahluaUtil.rawTonumber(7) != null
            || se.krka.kahlua.vm.KahluaUtil.rawTonumber("-inf") != Double.NEGATIVE_INFINITY
            || !"7".equals(se.krka.kahlua.vm.KahluaUtil.rawTostring(number))
            || se.krka.kahlua.vm.KahluaUtil.boolEval(false)
            || !se.krka.kahlua.vm.KahluaUtil.boolEval(0)
            || !se.krka.kahlua.stdlib.BaseLib.luaEquals(-0d, 0d)
            || se.krka.kahlua.stdlib.BaseLib.luaEquals(Double.NaN, Double.NaN)) return false;
        pzre.bridge.NativeLua.ExportedFunction function = (frame, count) -> {
            if (count != 2 || frame.getTop() != 2 || frame.get(0) != number
                || frame.getPlatform() != zombie.Lua.LuaManager.platform)
                throw new AssertionError("Invalid incoming Kahlua frame");
            frame.set(0, "changed");
            frame.setTop(3);
            if (frame.get(2) != null) throw new AssertionError("Raised frame top retained an old value");
            frame.set(2, "discarded");
            frame.setTop(1);
            return 1 + frame.pushNil() + frame.push(number);
        };
        var result = zombie.Lua.LuaManager.thread.pcall(function, new Object[] {number, Boolean.FALSE});
        return result.length == 4 && Boolean.TRUE.equals(result[0]) && "changed".equals(result[1])
            && result[2] == null && result[3] == number;
    }
"""

LUA_KAHLUA_CORE_PROBE = """
local reportedKahluaCore = false
Events.OnTick.Add(function()
    if reportedKahluaCore then return end
    assert(Coexistence.ZbApi.verifyKahluaCore(7))
    reportedKahluaCore = true
    print("Coexistence Kahlua frame passed")
end)
"""

ZB_REWRITE_METHOD = """
    public static boolean verifyRewrite(se.krka.kahlua.j2se.KahluaTableImpl original) {
        var first = new se.krka.kahlua.j2se.KahluaTableImpl(new java.util.HashMap<>());
        var second = new se.krka.kahlua.j2se.KahluaTableImpl(new java.util.HashMap<>());
        var inherited = new se.krka.kahlua.j2se.KahluaTableImpl(new java.util.HashMap<>());
        first.rawset("value", 8);
        second.rawset("value", 9);
        first.rawset("deleted", 4);
        second.rawset("deleted", 5);
        second.rawset(1, Double.valueOf(3));
        second.rawset(2, Double.valueOf(6));
        inherited.rawset(3, Double.valueOf(9));
        inherited.rawset("inherited", 7);
        second.setMetatable(inherited);
        first.setRewriteTable(second);
        original.setRewriteTable(first);
        var same = (se.krka.kahlua.j2se.KahluaTableImpl) zombie.Lua.LuaManager.env.rawget("CoexistenceRewriteOriginal");
        check(number(same.getRewriteTable().getRewriteTable().rawget("value")) == 9);
        check(number(same.rawget("value")) == 9 && same.rawget("onlyOld") == null);
        check(number(same.rawget("inherited")) == 7 && number(same.rawget(3)) == 9);
        check(same.len() == 3 && same.size() == 3 && number(same.rawget(2)) == 6);
        try {
            second.setRewriteTable(same);
            throw new AssertionError("Cyclic table rewrite succeeded");
        } catch (IllegalStateException expected) {
            check(expected.getMessage().contains("cycle"));
        }
        same.rawset("written", 11);
        same.rawset("deleted", null);
        check(number(second.rawget("written")) == 11 && second.rawget("deleted") == null);
        original.setRewriteTable(null);
        first.setRewriteTable(null);
        check(same.getRewriteTable() == null && same.len() == 0 && number(same.rawget("onlyOld")) == 1);
        check(number(first.rawget("written")) == 11 && number(first.rawget("value")) == 8
            && first.rawget("deleted") == null);
        check(number(same.rawget("written")) == 11 && same.rawget("deleted") == null);
        return true;
    }

    private static double number(Object value) {
        return ((Number) value).doubleValue();
    }

    private static void check(boolean condition) {
        if (!condition) throw new AssertionError("Kahlua table rewrite semantics changed");
    }
"""

LUA_REWRITE_PROBE = """
local reportedRewrite = false
Events.OnTick.Add(function()
    if reportedRewrite then return end
    CoexistenceRewriteOriginal = {onlyOld=1, value=2, deleted=3}
    assert(Coexistence.ZbApi.verifyRewrite(CoexistenceRewriteOriginal))
    assert(CoexistenceRewriteOriginal.value == 2 and CoexistenceRewriteOriginal.written == 11
        and CoexistenceRewriteOriginal.deleted == nil)
    CoexistenceRewriteOriginal = nil
    reportedRewrite = true
    print("Coexistence native table rewrite passed")
end)
"""

LUA_EXPORT_PROBE = """
function verifyCoexistenceExports()
    assert(Coexistence.ZbApi.ping() == "ZbProbe")
    assert(not FadedJavaLoaderBridge.getMissingPatchTarget("ZbProbe"))
    assert(Coexistence.ZbApi.ammunition() == "Base.556Bullets/Probe.Match", "ZB Java ammunition")
    assert(ZombieBuddy.getActiveJavaMods)
    return assert(FadedJavaLoaderBridge.callJava("pzre.coexistenceprobe", "version"))
end
"""

LUA_LIVE_PROBE = """
local reported = false
local reportedGrid = false
local reportedInventory = false
local reportedGenerator = not TEST_GENERATOR
Events.OnTick.Add(function()
    if not reported then
        local ok, version = pcall(verifyCoexistenceExports)
        if ok then
            reported = true
            print("Coexistence in game FJL " .. version)
        end
    end
    if reportedGrid and reportedInventory and reportedGenerator then return end
    local player = getSpecificPlayer(0)
    if not player then return end
    local square = player:getCurrentSquare()
    if square and not reportedGrid then
        local data = FadedJavaLoaderBridge.callJava("pzre.coexistenceprobe", "grid")
        local x, y, z, floor = string.match(data or "", "^(%d+),(%d+),(%-?%d+),(%a+),.+$")
        if tonumber(x) == square:getX() and tonumber(y) == square:getY() and tonumber(z) == square:getZ()
                and floor == tostring(square:isSolidFloor()) and Coexistence.ZbApi.sameSquare(square) == square then
            reportedGrid = true
            print("Coexistence live Java grid " .. data)
        end
    end
    if not reportedInventory then
        local inventory = player:getInventory()
        local hammer = inventory:getItemFromType("Base.Hammer")
        local data = hammer and FadedJavaLoaderBridge.callJava("pzre.coexistenceprobe", "inventory")
        local id, condition, max, weight, capacity, contents = string.match(data or "",
            "^(%d+),(%d+),(%d+),([^,]+),(%d+),([^,]+)$")
        if id and tonumber(id) == hammer:getID() and tonumber(condition) == hammer:getCondition()
                and tonumber(max) == hammer:getConditionMax() and math.abs(tonumber(weight) - hammer:getWeight()) < 0.001
                and tonumber(capacity) == inventory:getCapacity()
                and math.abs(tonumber(contents) - inventory:getContentsWeight()) < 0.001 then
            reportedInventory = true
            print("Coexistence live Java inventory " .. data)
        end
    end
    if square and not reportedGenerator then
        local data = FadedJavaLoaderBridge.callJava("pzre.coexistenceprobe", "generator")
        if data and data ~= "" then
            reportedGenerator = true
            print("Coexistence live Java generator " .. data)
        end
    end
end)
"""


def write_fixture(work, runtime, java_home, *, live=False, generator=False, rewrite=False, kahlua_core=False,
                  efz_client=None):
    export = 'context.getRuntime().export("generator", List.of(), arguments -> liveGenerator());' if generator else ""
    plugin = FJL_PLUGIN.replace("RUNNING_IN_GAME", str(live).lower()).replace("GENERATOR_EXPORT", export)
    plugin = plugin.replace("GENERATOR_METHOD", GENERATOR_METHOD if generator else "")
    live_lua = LUA_LIVE_PROBE.replace("TEST_GENERATOR", str(generator).lower()) if live else ""
    if live and rewrite:
        live_lua += LUA_REWRITE_PROBE
    if live and kahlua_core:
        live_lua += LUA_KAHLUA_CORE_PROBE
    zb_api_source = (ZB_LUA_API.replace("REWRITE_METHOD", ZB_REWRITE_METHOD if rewrite else "")
                    .replace("KAHLUA_CORE_METHOD", ZB_KAHLUA_CORE_METHOD if kahlua_core else ""))
    zb_api_source = zb_api_source.replace("AMMO_COMPONENT_TEST", AMMO_COMPONENT_TEST if efz_client else "")
    if efz_client:
        if live:
            raise ValueError("The component test is offline only")
        with zipfile.ZipFile(efz_client) as archive:
            ammo_bytes = archive.read(AMMO_CLASS)
        export_probe = LUA_EXPORT_PROBE.replace("    assert(ZombieBuddy.getActiveJavaMods)",
            '    assert(Coexistence.ZbApi.savedRounds() == "list/mark", "EFZ AmmoKind")\n    assert(ZombieBuddy.getActiveJavaMods)')
    else:
        export_probe = LUA_EXPORT_PROBE
    sources = {
        "bridgeprobe/dual/Plugin.java": plugin,
        "bridgeprobe/dual/Main.java": ZB_MAIN % ("bridgeprobe.dual", "dual-zb-started.txt"),
        "bridgeprobe/zb/Main.java": ZB_MAIN % ("bridgeprobe.zb", "zb-started.txt"),
        "bridgeprobe/zb/MenuPatch.java": ZB_PATCH % ("bridgeprobe.zb", "zombie.gameStates.MainScreenState"),
        "bridgeprobe/zb/ProbeApi.java": zb_api_source,
        "bridgeprobe/numbered/Main.java": ZB_MAIN % ("bridgeprobe.numbered", "numbered-zb-started.txt"),
        "bridgeprobe/rejected/Main.java": ZB_MAIN % ("bridgeprobe.rejected", "rejected-zb-started.txt"),
        "bridgeprobe/rejected/MenuPatch.java": ZB_PATCH % ("bridgeprobe.rejected", "zombie.bridgeprobe.MissingTarget"),
    }
    files = []
    for name, source in sources.items():
        path = work / "source" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(source, encoding="ascii")
        files.append(path)

    fjl_jar = runtime / "fjl.jar"
    zb_api = work / "zb-api.jar"
    with zipfile.ZipFile(fjl_jar) as jar:
        manifest = jar.read("META-INF/MANIFEST.MF").decode().splitlines()
        assert f"Implementation-Version: {FJL_VERSION}" in manifest, manifest
        zb_api.write_bytes(jar.read("META-INF/fjl/zombiebuddy-api.jar"))

    classes = work / "classes"
    classpath = f"{fjl_jar};{runtime / 'bridge.jar'};{zb_api}"
    if efz_client:
        classpath += ";" + str(efz_client)
    run(java_home / "bin/javac.exe", "--release", 17, "-proc:none", "-cp",
        classpath, "-d", classes, *files)

    local = work / "mods"
    workshop = work / "workshop"
    fjl_manifest = {
        "schemaVersion": 1, "id": FJL_ENTRY, "name": "FJL and ZombieBuddy declaration probe",
        "version": "1.0.0", "environment": "CLIENT", "minimumLoaderVersion": FJL_VERSION,
        "entrypoints": {"common": ["bridgeprobe.dual.Plugin"]},
    }
    packages = (
        ("FjlDualProbe", local, "dual", "java/probe.jar", "", "ZBVersionMin=2.4.0\n", fjl_manifest),
        ("ZbProbe", local, "zb", "media/java/probe.jar", "", "ZBVersionMin=2.4.0\n", None),
        ("ZbNumberedProbe", workshop / "1234567890/mods", "numbered", "media/java/probe.jar", "2",
         "ZBVersionMin2=3.0.0\n", None),
        ("ZbRejectedProbe", local, "rejected", "media/java/probe.jar", "", "ZBVersionMin=2.4.0\n", None),
    )
    for mod_id, source, package, archive, suffix, version, manifest in packages:
        branch = source / mod_id / "42"
        jar_file = branch / archive
        jar_file.parent.mkdir(parents=True)
        (branch / "mod.info").write_text(
            f"id={mod_id}\nname={mod_id}\njavaPkgName=bridgeprobe.{package}\njavaJarFile{suffix}={archive}\n" + version,
            encoding="ascii",
        )
        with zipfile.ZipFile(jar_file, "w") as jar:
            for path in sorted((classes / "bridgeprobe" / package).glob("*.class")):
                jar.write(path, path.relative_to(classes).as_posix())
            if manifest:
                jar.writestr("META-INF/faded-java-mod.json", json.dumps(manifest))
            if package == "zb" and efz_client:
                jar.writestr(AMMO_CLASS, ammo_bytes)

        lua_file = branch / "media/lua/shared" / (mod_id + ".lua")
        lua_file.parent.mkdir(parents=True)
        lua_file.write_text(
            f'assert(getActivatedMods():contains("{mod_id}"))\n'
            'assert(FadedJavaLoaderBridge.isAvailable())\n'
            f'assert(FadedJavaLoaderBridge.getLoaderVersion() == "{FJL_VERSION}")\n' + KAHLUA_PROBE +
            (export_probe + live_lua if mod_id == "ZbProbe" else ""),
            encoding="ascii",
        )
    return local, workshop


def verify(work, args):
    fork = work / "fork"
    (fork / "pzre").mkdir(parents=True)
    for name in ("pz.exe", "data/items/items.txt", "data/items/loot.txt", "data/zombie/wardrobe.zmsh.cbor"):
        target = fork / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.fork / name, target)
    run(args.installer, "runtime-install", "--fork", fork)
    runtime = fork / RUNTIME
    assert (runtime / "layout.txt").read_text().strip() == args.layout
    local, workshop = write_fixture(work, runtime, args.java_home, efz_client=args.efz_client)

    run(args.installer, "runtime-config", "--fork", fork, "--version", "42.23.0", "--steam", args.steam,
        "--local", local, "--workshop", workshop, "--mods", ",".join(MOD_IDS), "--java-home", args.java_home)
    profile = (runtime / "profile.tsv").read_text(encoding="utf-8-sig").splitlines()
    assert {row.split("\t")[1] for row in profile if row.startswith("active\t")} == set(MOD_IDS), profile
    assert any(row.startswith("fjl\tFjlDualProbe\t") for row in profile), profile
    assert not any(row.startswith("zb\tFjlDualProbe\t") for row in profile), profile

    # Reach the normal injected runtime through a small stand-in process, with no world assets.
    probe = compile_probe(work, "CoexistenceHost", HOST.replace("EmbeddedFjlHost", "CoexistenceHost"))
    shutil.copyfile(probe, fork / "pz-workshop.exe")
    (runtime / "layout.txt").write_text("unmapped\n", encoding="ascii")
    print(run(args.installer, "runtime-launch", "--fork", fork), end="")
    done = fork / "offline-startup-done.txt"
    deadline = time.monotonic() + 35
    while not done.is_file() and time.monotonic() < deadline:
        time.sleep(0.1)

    report_path = runtime / "loaded.tsv"
    log_path = runtime / "legacy/FadedJavaLoader/logs/legacy-java.log"
    report = report_path.read_text(encoding="utf-8", errors="replace").splitlines() if report_path.is_file() else []
    log = log_path.read_text(encoding="utf-8", errors="replace") if log_path.is_file() else ""
    java_rows = [row for row in report if row.startswith(("java\t", "java-skip\t"))]
    expected = {"fjl-loaded.txt": FJL_VERSION + "\n", "fjl-export.txt": FJL_VERSION,
                "zb-started.txt": "ran\n", "zb-menu-patch.txt": "patched", "zb-rebound.txt": FJL_VERSION,
                "dual-zb-started.txt": None, "numbered-zb-started.txt": None, "rejected-zb-started.txt": None}
    markers = {name: (fork / name).read_text() if (fork / name).is_file() else None for name in expected}
    if args.receipt:
        args.receipt.write_text(json.dumps({
            "engine_sha256": sha(fork / "pz.exe"), "installer_sha256": sha(args.installer),
            "fjl_sha256": sha(runtime / "fjl.jar"), "selected": MOD_IDS, "startup_report": report, "java_log": log,
            "markers": markers, "isolated_ammo_helper_archive": sha(args.efz_client) if args.efz_client else None,
        }, indent=2) + "\n", encoding="utf-8")
    assert done.is_file(), "\n".join([*report, log])
    for mod_id in MOD_IDS:
        assert any(row.startswith("lua\t") and f"{mod_id}.lua\tok\t" in row for row in report), report
    assert f"java\t{FJL_ENTRY}\tok\tGAME_READY" in java_rows, java_rows
    assert any(row.startswith("java\tZbProbe\tok\t") for row in java_rows), java_rows
    assert any(row.startswith("java\tZbRejectedProbe\tfail\t") and "MissingTarget" in row for row in java_rows), java_rows
    assert any(row.startswith("java-skip\tZbNumberedProbe\tok\t") and "require ZombieBuddy 3.x" in row
               for row in java_rows), java_rows
    assert not any("\tFjlDualProbe\t" in row for row in java_rows), java_rows
    assert markers == expected, markers
    print("\n".join(java_rows))
    print("All four Lua probes ran alongside FJL and ZombieBuddy 2.4. Lua exports rebound on initialization.")
    if args.efz_client:
        print("The isolated EFZ AmmoKind helper restored rounds. No EFZ entry point or patches ran.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path, help="Read startup assets from a pinned fork installation")
    parser.add_argument("--layout", default="f95f254a1", help="Expected layout identifier reported by the installer")
    parser.add_argument("--installer", required=True, type=Path)
    parser.add_argument("--java-home", required=True, type=Path)
    parser.add_argument("--steam", required=True, type=Path)
    parser.add_argument("--receipt", type=Path)
    parser.add_argument("--efz-client", type=Path, help="Test the original AmmoKind helper from a local EFZ client JAR")
    args = parser.parse_args()
    for name in ("fork", "installer", "java_home", "steam"):
        setattr(args, name, getattr(args, name).resolve(strict=True))
    scratch = REPO / ".work"
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="java-coexistence-", dir=scratch) as directory:
        verify(Path(directory), args)


if __name__ == "__main__":
    main()

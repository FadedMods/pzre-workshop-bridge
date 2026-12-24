"""Build an experimental FJL 0.6.19 compatibility profile in a fresh workspace.
Only the audited EFZ 1.2.5.2 client is covered. Never edit a user or Workshop JAR.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = "com/fadedmods/fjl/core/compat/zombiebuddy"
PROFILE = '''
    // EFZ 1.2.5.2 ships an isometric path and separate Viewpoint integrations.
    // The client mod.info requires Gunworks and ZombieBuddy. The binary identity
    // pins both the optional integration list and the single receiver-only hook.
    private static boolean efzClient(DiscoveredPlugin plugin) {
        return plugin != null && plugin.isZombieBuddy()
                && "EscapeFromZomboidFirearms".equals(plugin.getZombieBuddyMetadata().modId())
                && "pz.escapefromzomboidfirearms.zb".equals(plugin.getZombieBuddyMetadata().packageName())
                && "7a5e15ce33bd7945aeb39f3eebcacfe45e97558e73b4aab63bf7d4c07d246bc2".equals(plugin.getSha256());
    }

    static void applyEfzClient(DiscoveredPlugin plugin, ZombieBuddyJar jar) {
        if (!efzClient(plugin)) return;
        // @This binds the receiver, not a zero-argument load overload. Constrain
        // this advice to B42's exact InventoryItem.load(ByteBuffer,int) parameters.
        for (int i = 0; i < jar.patches.size(); i++) {
            var patch = jar.patches.get(i);
            if (patch.adviceClass().equals("pz.escapefromzomboidfirearms.zb.PatchAmmoKind$Load")
                    && patch.targetClass().equals("zombie.inventory.InventoryItem")
                    && patch.methodName().equals("load") && patch.strict() && !patch.delegation()
                    && patch.signatures().size() == 1 && patch.signatures().get(0).empty()) {
                var args = List.of(new ZombieBuddyJar.Binding(0, "Ljava/nio/ByteBuffer;", false),
                        new ZombieBuddyJar.Binding(1, "I", false));
                var signature = new ZombieBuddyJar.Signature(args, true, false, false);
                jar.patches.set(i, new ZombieBuddyJar.PatchSpec(patch.adviceClass(), patch.targetClass(),
                        patch.methodName(), true, false, List.of(signature)));
                jar.compatibilityNotes.add("EFZ 1.2.5.2 InventoryItem.load(ByteBuffer,int) receiver binding");
            }
        }
    }

'''
OPTIONAL = '''
        // Admission calls this only for an absent external owner. Installed
        // Viewpoint classes still require their real owner and patch validation.
        if (efzClient(plugin) && patch.targetClass().startsWith("viewpoint.")
                && patch.adviceClass().startsWith("pz.escapefromzomboidfirearms.zb.")) return true;
'''


def replace_once(file, needle, replacement):
    body = file.read_text(encoding="utf-8")
    if body.count(needle) != 1:
        raise ValueError("FJL source differs from the reviewed profile in " + file.name)
    file.write_text(body.replace(needle, replacement), encoding="utf-8")


def build(source, output):
    source = source.resolve(strict=True)
    if "fjl.version=0.6.19" not in (source / "gradle.properties").read_text().splitlines():
        raise ValueError("Expected FJL 0.6.19 sources")
    if output.exists() or not output.resolve().is_relative_to((ROOT / ".work").resolve()):
        raise ValueError("Choose a new file under .work")
    work = Path(tempfile.mkdtemp(dir=ROOT / ".work", prefix="fjl-efz-"))
    print("Isolated source tree", work, flush=True)
    for file in ("build.gradle.kts", "settings.gradle.kts", "gradle.properties"):
        shutil.copyfile(source / file, work / file)
    for folder in ("gradle", "example-hybrid-pz-mod", "loader-api", "loader-agent", "loader-core",
                   "loader-transform", "loader-mixin", "loader-installer-cli", "loader-sdk", "example-plugin",
                   "example-transforming-plugin", "integration-tests"):
        shutil.copytree(source / folder, work / folder, ignore=shutil.ignore_patterns("build", ".gradle", ".git"))
    api = work / "loader-core/src/main/java" / PACKAGE
    marker = "    static boolean isOptionalPatch(DiscoveredPlugin plugin, ZombieBuddyJar.PatchSpec patch) {"
    replace_once(api / "ZombieBuddyProfiles.java", marker, PROFILE + marker + OPTIONAL)
    marker = '        result.hasMain = result.classes.containsKey(metadata.packageName() + ".Main");'
    replace_once(api / "ZombieBuddyJar.java", marker, '        ZombieBuddyProfiles.applyEfzClient(plugin, result);\n' + marker)
    subprocess.run(["java", "-classpath", "gradle/wrapper/gradle-wrapper.jar",
                    "org.gradle.wrapper.GradleWrapperMain", "--offline", "--no-daemon", "--max-workers=3",
                    ":loader-agent:jar", ":loader-core:test", "--tests", "*.ZombieBuddyCompatibilityTest"],
                   cwd=work, check=True)
    jars = [p for p in (work / "loader-agent/build/libs").glob("*.jar")
            if not p.name.endswith(("-sources.jar", "-javadoc.jar"))]
    if len(jars) != 1:
        raise ValueError(str(jars))
    shutil.copyfile(jars[0], output)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    build(options.source, options.output)

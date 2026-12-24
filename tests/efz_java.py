"""Offline EFZ admission controls. Success does not prove PZRE gameplay or Lua exports."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import zipfile

HERE = Path(__file__).resolve().parent
CLIENT = "7a5e15ce33bd7945aeb39f3eebcacfe45e97558e73b4aab63bf7d4c07d246bc2"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("stock", "runtime", "efz", "out"):
        parser.add_argument("--" + option, required=True, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    mod = args.efz / "42/media/java/client/EscapeFromZomboidFirearms-ZB.jar"
    if hashlib.sha256(mod.read_bytes()).hexdigest() != CLIENT:
        parser.error("Expected the reviewed EFZ 1.2.5.2 client")
    stock = args.stock
    java = stock.parent / "jre64/bin/java.exe"
    bridge = args.runtime / "bridge.jar"
    loader = args.runtime / "fjl.jar"
    out = args.out
    out.mkdir(parents=True, exist_ok=False)
    api = out / "zb-api.jar"
    with zipfile.ZipFile(loader) as archive:
        api.write_bytes(archive.read("META-INF/fjl/zombiebuddy-api.jar"))
    classes = out / "classes"
    agent = out / "control.jar"
    manifest = out / "manifest.txt"
    manifest.write_text("Premain-Class: pzre.bridge.InstrumentationAgent\nCan-Retransform-Classes: true\n\n", encoding="ascii")
    subprocess.run(["javac", "-proc:none", "-cp", loader, "-d", classes,
                    HERE / "EFZStartupCheck.java", HERE.parent / "native/java/pzre/bridge/InstrumentationAgent.java"],
                   cwd=out, check=True)
    subprocess.run(["jar", "cfm", agent, manifest, "-C", classes, "."], cwd=out, check=True)
    failures = []

    def check(label, classpath, entry, *arguments, with_agent=False):
        folder = out / label
        folder.mkdir()
        cmd = [java, f"-Duser.home={folder}", f"-Djava.io.tmpdir={folder}"]
        if with_agent:
            cmd.append(f"-javaagent:{agent}")
        cmd += ["-cp", os.pathsep.join(map(str, classpath)), entry, *arguments]
        with (folder / "check.log").open("wb") as log:
            result = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=folder, timeout=120)
        if result.returncode:
            failures.append(label)
        print(label, result.returncode, folder / "check.log", flush=True)

    hand_cp = [bridge, mod, api]
    subprocess.run(["javac", "-proc:none", "-cp", os.pathsep.join(map(str, hand_cp)), "-d", out / "hand-classes",
                    HERE / "EFZHandStateCheck.java"], cwd=out, check=True)
    check("hands", [out / "hand-classes", *hand_cp], "EFZHandStateCheck")
    # The startup controls receive neither EFZ nor the stock JAR on the
    # bridge classpath. FJL must discover and admit the actual Workshop client.
    check("stock", [agent, loader, stock], "pzre.bridge.EFZStartupCheck", args.efz, stock, with_agent=True)
    math = list(args.runtime.glob("math-*.jar"))
    if len(math) != 1:
        parser.error("Expected exactly one staged math library")
    check("bridge", [agent, loader, bridge, *math], "pzre.bridge.EFZStartupCheck", args.efz, bridge, with_agent=True)
    if failures:
        raise SystemExit("Failed Java checks " + ", ".join(failures))


if __name__ == "__main__":
    main()

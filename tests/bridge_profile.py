"""Run the large profile probe on a disposable fork, without changing its profile or opening saves."""
import argparse
import os
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
import uuid


def run(game, stock, scale=None, timing_only=False):
    runtime = game / "workshop-bridge/runtime"
    launch = runtime / f"launch-{uuid.uuid4().hex}.tsv"
    with TemporaryDirectory(dir=runtime) as directory:
        root = Path(directory)
        rows = ["pzre-workshop-runtime\t1", "stock\t42.23.0", f"stock-lua\t{stock}", "ui\tmod"]
        rows.extend(f"active\tBridgeMod{i}" for i in range(scale if scale else 193))
        if scale:
            rows.extend(("item-text\tBerryGeneric1\tpoisonpower\t5",
                         "item-text\tBerryGeneric1\therbalisttype\tBerry",
                         "item-text\tLouisvilleMap1\tmap\tProbeCity"))
            # Only the IHDR fields read by the Lua texture metadata API are needed.
            for i in range(scale):
                media = root / str(i) / "media"
                media.mkdir(parents=True)
                rows.append(f"media-root\t{media}")
                if i in (0, scale // 2):
                    icons = media / "ui/BridgeIcons"
                    icons.mkdir(parents=True)
                    header = b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + struct.pack(">II", 11 if i == 0 else 17, 9)
                    (icons / "override.png").write_bytes(header)
                    if i == 0:
                        (icons / "first.png").write_bytes(header)
        for module in ("NeatUI_Framework/UI/NI_SquareButton", "Samples/A/Duplicate", "Samples/B/Duplicate"):
            path = root / "lua/shared" / (module + ".lua")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("return {}", encoding="utf8")
            rows.append(f"lua\t{module}\t{path}")
        probes = ("BridgeProfileProbe",)
        if scale:
            probes = ("ProfileScaleProbe",)
            if not timing_only:
                probes += ("CallbackProbe", "PlayerQueriesProbe")
        for name in probes:
            rows.append(f"lua\t{name}\t{Path(__file__).with_name(name + '.lua').resolve()}")
        commands = root / "boot.txt"
        commands.write_text("wait 0.25\n", encoding="ascii")
        launch.write_text("\n".join(rows) + "\n", encoding="utf8")
        try:
            proc = subprocess.run([game / "pz-workshop.exe", "-headless", "-run", commands], cwd=game,
                                  env=dict(os.environ, PZRE_WORKSHOP_PROFILE=launch.name),
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        finally:
            launch.unlink(missing_ok=True)
        log = proc.stdout.decode("utf8", errors="replace")
        print("\n".join(line for line in log.splitlines() if "-PROBE " in line or "PZRE-PLAYER-QUERIES" in line))
        if proc.returncode or "harness: done" not in log:
            raise RuntimeError(f"Game exited with {proc.returncode:#x}\n" + log[-500:])
        rows = (runtime / "loaded.tsv").read_text(encoding="utf8", errors="replace").splitlines()
        errors = [row for row in rows if "\tfail\t" in row]
        if timing_only:
            if errors:
                raise RuntimeError(errors[:10])
            expected = ("SCALE-PROBE passed",)
        elif scale:
            if len(errors) != 1 or "expected callback rollback" not in errors[0]:
                raise RuntimeError(errors[:10] or "missing rollback test failure")
            expected = ("SCALE-PROBE passed", "CALLBACK-PROBE passed", "PZRE-PLAYER-QUERIES passed",
                        "PZRE-INVENTORY map=ProbeCity berry=5")
        else:
            if errors or "PROFILE-PROBE fail" in log or log.count("PROFILE-PROBE ok ") != 16:
                raise RuntimeError(errors or "profile checks failed")
            expected = ("PROFILE-PROBE complete",)
        if any(marker not in log for marker in expected) or not any(row.startswith("done\tready\tok") for row in rows):
            raise RuntimeError("incomplete profile checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("stock_lua", type=Path)
    parser.add_argument("--scale", type=int, help="Run mutation, rollback and player checks with this many active IDs")
    parser.add_argument("--timing-only", action="store_true", help="Compare --scale timings on older runtimes without player bindings")
    args = parser.parse_args()
    if args.scale is not None and not 2 <= args.scale <= 1000:
        parser.error("--scale must be between 2 and 1000")
    if args.timing_only and args.scale is None:
        parser.error("--timing-only requires --scale")
    run(args.fixture.resolve(strict=True), args.stock_lua.resolve(strict=True), args.scale, args.timing_only)

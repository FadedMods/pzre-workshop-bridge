"""Stage and compare Windows startup on the shipped and source-linked engine builds."""

import argparse
import csv
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

import pefile

from native_runtime import PINNED_EF4, REPO, sha


CAPTURE = REPO / "fork-analysis/ef4deb575-sourcelab-20261129/startup/reference/reference.tsv"
CASES = {
    "single": ["-version"],
    "double": ["--version"],
    "mixed": ["-headless", "other", "--version"],
    "config_value": ["-config", "-version"],
    "trailing_run": ["--version", "-run"],
}
IMAGES = {
    "shipped": "pz.exe",
    "source-linked": "pz.exe",
    "workshop-reference": "pz-workshop.exe",
    "workshop-source-linked": "pz-workshop.exe",
}
RUNTIME = (
    "PzreWorkshopRuntime.dll",
    "workshop-bridge/runtime/layout.txt",
    "workshop-bridge/runtime/bridge.jar",
    "workshop-bridge/runtime/fjl.jar",
    "workshop-bridge/runtime/Lua-LICENSE.txt",
)
STARTUP_RVAS = (0x817000, 0x8178A8, 0x816E84, 0x3104C0, 0x66CFD0, 0x21D980, 0x5226A0,
                0x2E9EF0, 0x1DB020, 0x705A60)


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def recorded_fixtures(capture):
    with capture.open(encoding="utf-8", newline="") as stream:
        records = {row["capture"]: row for row in csv.DictReader(stream, delimiter="\t")}
    fixtures = {}
    for name, arguments in CASES.items():
        row = records[name]
        if row["argv"].split()[1:] != arguments or row["termination"] != "exit" or row["value"] != "0":
            raise ValueError(f"Pinned startup capture differs for {name}")
        fixtures[name] = {"arguments": arguments, "exit_code": 0, "stdout": bytes.fromhex(row["stdout_hex"]).hex(),
                          "stderr": ""}
    return fixtures


def check_receipt(path):
    receipt = json.loads(path.with_suffix(".build.json").read_text(encoding="utf-8"))
    if sha(path) != receipt["candidate_sha256"] or receipt["source_overlay"]["remaining_entries"]:
        raise ValueError(f"Expected a complete verified source link at {path}")
    return receipt


def imports(image):
    image.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
    return {module.dll.lower(): [(item.name, item.ordinal) for item in module.imports]
            for module in image.DIRECTORY_ENTRY_IMPORT}


def entry_target(image, rva):
    branch = image.get_data(rva, 5)
    if branch[0] == 0xeb:
        rva += 2 + struct.unpack_from("<b", branch, 1)[0]
        branch = image.get_data(rva, 5)
    return rva + 5 + struct.unpack_from("<i", branch, 1)[0] if branch[0] == 0xe9 else rva


def inspect_exception_layout(reference, candidate, overlay):
    original = reference.OPTIONAL_HEADER.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXCEPTION"]]
    appended = candidate.OPTIONAL_HEADER.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXCEPTION"]]
    if (appended.Size < original.Size or candidate.get_data(appended.VirtualAddress, original.Size)
            != reference.get_data(original.VirtualAddress, original.Size)):
        raise ValueError("The linked image changes an original Windows runtime function record")

    frames = {entry.struct.BeginAddress: entry
              for entry in reference.parse_exceptions_directory(original.VirtualAddress, original.Size)}
    protected = set()
    dispatchers = set()
    chained = 0
    for start, frame in frames.items():
        unwind = frame.unwindinfo
        chain = set()
        while unwind and unwind.Flags & pefile.UNWIND_INFO_FLAGS["UNW_FLAG_CHAININFO"]:
            parent = unwind.FunctionEntry
            if parent in chain:
                raise ValueError(f"Cyclic unwind frame at RVA {start:08x}")
            chain.add(parent)
            unwind = frames[parent].unwindinfo
        if unwind and hasattr(unwind, "ExceptionHandler"):
            dispatchers.add(unwind.ExceptionHandler)
            protected.add((start, frame.struct.EndAddress))
            chained += bool(chain)
    if len(protected) != overlay["preserved_exception_frames"] or len(dispatchers) != overlay["preserved_exception_handlers"]:
        raise ValueError("The build receipt's exception coverage differs from the pinned PE")
    for dispatcher in dispatchers:
        protected.add((dispatcher, frames[dispatcher].struct.EndAddress))
    for start, end in protected:
        if candidate.get_data(start, end - start) != reference.get_data(start, end - start):
            raise ValueError(f"The linked image changes exception-aware code at RVA {start:08x}")
    return {"preserved_exception_frames": overlay["preserved_exception_frames"], "chained_frames": chained,
            "dispatchers": [f"{rva:08x}" for rva in sorted(dispatchers)],
            "matched_code_bytes": sum(end - start for start, end in protected)}


def inspect_pair(reference, candidate, receipt):
    with pefile.PE(str(reference), fast_load=True) as before, pefile.PE(str(candidate), fast_load=True) as after:
        reference_imports = imports(before)
        if (before.FILE_HEADER.Machine != after.FILE_HEADER.Machine or before.FILE_HEADER.Machine != 0x8664
                or before.OPTIONAL_HEADER.ImageBase != after.OPTIONAL_HEADER.ImageBase
                or before.OPTIONAL_HEADER.AddressOfEntryPoint != after.OPTIONAL_HEADER.AddressOfEntryPoint
                or after.OPTIONAL_HEADER.AddressOfEntryPoint != STARTUP_RVAS[0]
                or reference_imports != imports(after)
                or len(after.sections) != len(before.sections) + 1):
            raise ValueError("The source-linked image changes the startup or import layout")
        checked = []
        for old, new in zip(before.sections, after.sections):
            if (old.Name != new.Name or old.VirtualAddress != new.VirtualAddress
                    or old.Misc_VirtualSize != new.Misc_VirtualSize
                    or old.SizeOfRawData != new.SizeOfRawData or old.Characteristics != new.Characteristics):
                raise ValueError(f"Engine section layout differs for {old.Name!r}")
            if old.Name.rstrip(b"\0") != b".text":
                if old.get_data() != new.get_data():
                    raise ValueError(f"Non-code engine section differs for {old.Name!r}")
                checked.append(old.Name.rstrip(b"\0").decode("ascii"))
        overlay = after.sections[-1]
        if overlay.Name.rstrip(b"\0") != b".pzsrc" or overlay.VirtualAddress != int(receipt["source_overlay"]["overlay_rva"], 16):
            raise ValueError("The source-linked startup image has an unexpected code section")
        routes = []
        for address in STARTUP_RVAS:
            target = entry_target(after, address)
            redirected = overlay.contains_rva(target)
            if not redirected and before.get_data(address, 5) != after.get_data(address, 5):
                raise ValueError(f"Startup entry {address:08x} has no compiled route")
            routes.append({"rva": f"{address:08x}", "compiled_entry": f"{target:08x}" if redirected else None})
        result = {"matched_import_modules": len(reference_imports), "identical_data_sections": checked, "startup_routes": routes}
        if "preserved_exception_frames" in receipt["source_overlay"]:
            result["exception_layout"] = inspect_exception_layout(before, after, receipt["source_overlay"])
        return result


def stage(fork, candidate, workshop_reference, workshop_candidate, output):
    if output.exists():
        raise FileExistsError(f"Choose a fresh startup comparison directory: {output}")
    reference = fork / "pz.exe"
    if sha(reference) != PINNED_EF4:
        raise ValueError("Use the pinned ef4deb575 installation as the startup reference")
    engine_receipt = check_receipt(candidate)
    workshop_receipt = check_receipt(workshop_candidate)
    if sha(workshop_reference) != workshop_receipt["workshop_source"]["workshop_reference_sha256"]:
        raise ValueError("Use the Workshop reference from the selected source-linked build")
    for relative in RUNTIME:
        if sha(workshop_reference.parent / relative) != sha(workshop_candidate.parent / relative):
            raise ValueError(f"The Workshop version probes need identical runtime file {relative}")
    pairs = {
        "engine": inspect_pair(reference, candidate, engine_receipt),
        "workshop": inspect_pair(workshop_reference, workshop_candidate, workshop_receipt),
    }
    paths = {
        "shipped": reference, "source-linked": candidate,
        "workshop-reference": workshop_reference, "workshop-source-linked": workshop_candidate,
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="startup-stage-", dir=output.parent) as directory:
        staged = Path(directory) / "comparison"
        staged.mkdir()
        files = {}
        for name, binary in paths.items():
            copies = {IMAGES[name]: binary, "SDL2.dll": fork / "SDL2.dll"}
            if name.startswith("workshop-"):
                copies.update({relative: binary.parent / relative for relative in RUNTIME})
            for relative, source in copies.items():
                path = staged / name / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, path)
                fingerprint = sha(path)
                if fingerprint != sha(source):
                    raise ValueError(f"Startup comparison input changed while copying {source}")
                files[f"{name}/{relative}"] = fingerprint
        write_json(staged / "plan.json", {
            "engine_reference_sha256": PINNED_EF4, "fixtures": recorded_fixtures(CAPTURE),
            "files": files, "pairs": pairs, "engine_executed": False,
        })
        if output.exists():
            raise FileExistsError(f"Choose a fresh startup comparison directory: {output}")
        staged.rename(output)
    return {"directory": str(output), "cases": len(CASES), "images": len(IMAGES), "files": len(files)}


def observe(arguments, cwd, timeout, environment):
    try:
        result = subprocess.run(arguments, cwd=cwd, env=environment, capture_output=True, timeout=timeout,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except subprocess.TimeoutExpired as error:
        return {"timed_out": True, "exit_code": None, "stdout": (error.stdout or b"").hex(),
                "stderr": (error.stderr or b"").hex()}
    except OSError as error:
        return {"timed_out": False, "exit_code": None, "stdout": "", "stderr": "", "launch_error": str(error)}
    return {"timed_out": False, "exit_code": result.returncode, "stdout": result.stdout.hex(),
            "stderr": result.stderr.hex()}


def compare(directory, timeout):
    plan = json.loads((directory / "plan.json").read_text(encoding="utf-8"))
    if plan["engine_reference_sha256"] != PINNED_EF4 or plan["files"].get("shipped/pz.exe") != PINNED_EF4:
        raise ValueError("Startup plan needs the pinned ef4deb575 engine")
    if plan["fixtures"] != recorded_fixtures(CAPTURE):
        raise ValueError("Startup plan differs from the recorded version fixtures")
    expected_files = {f"{name}/{relative}" for name, binary in IMAGES.items()
                      for relative in (binary, "SDL2.dll", *(RUNTIME if name.startswith("workshop-") else ()))}
    if plan["files"].keys() != expected_files:
        raise ValueError("Startup plan has an incomplete input inventory")
    for relative, digest in plan["files"].items():
        file = (directory / relative).resolve()
        if not file.is_relative_to(directory) or sha(file) != digest:
            raise ValueError(f"Staged startup file changed: {relative}")

    observations = []
    receipt = {"engine_executed": False, "observations": observations, "passed": False}
    evidence = directory / "runtime-comparison.json"
    for name, fixture in plan["fixtures"].items():
        for build, executable in IMAGES.items():
            cwd = directory / build
            with tempfile.TemporaryDirectory(prefix="version-", dir=cwd) as private:
                profile = Path(private)
                environment = dict(os.environ)
                for key in ("APPDATA", "LOCALAPPDATA", "USERPROFILE", "TEMP", "TMP"):
                    environment[key] = str(profile / key)
                    (profile / key).mkdir()
                actual = observe([str(cwd / executable), *fixture["arguments"]], cwd, timeout, environment)
            receipt["engine_executed"] |= "launch_error" not in actual
            matched = not actual["timed_out"] and all(actual[key] == fixture[key] for key in ("exit_code", "stdout", "stderr"))
            observations.append({"build": build, "case": name, "matched": matched, **actual})
            if not matched:
                write_json(evidence, receipt)
                return receipt
    receipt["passed"] = True
    write_json(evidence, receipt)
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prepare = commands.add_parser("stage", help="Copy matching inputs and verify the paired PE layouts")
    for flag in ("fork", "candidate", "workshop-reference", "workshop-candidate", "output"):
        prepare.add_argument(f"--{flag}", type=Path, required=True)
    run = commands.add_parser("compare", help="Run the staged version fixtures")
    run.add_argument("directory", type=Path)
    run.add_argument("--timeout", type=float, default=20)
    args = vars(parser.parse_args())
    if args.pop("command") == "stage":
        result = stage(**{key: value.resolve() for key, value in args.items()})
    else:
        result = compare(args["directory"].resolve(), args["timeout"])
    print(json.dumps(result, indent=2))
    return 0 if result.get("passed", True) else 1


if __name__ == "__main__":
    raise SystemExit(main())

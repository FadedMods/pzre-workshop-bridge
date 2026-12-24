"""Index and archive the three PZ: RE Ghidra exports and the game's Odin references."""

import argparse
import csv
import hashlib
import io
import re
from collections import defaultdict
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


FUNCTION_MARKER = re.compile(r"^/\* RVA (0x[0-9a-f]+) ")
COMPONENTS = ("game", "baker", "installer")
INDEXES = ("image.tsv", "sections.tsv", "functions.tsv", "calls.tsv", "symbols.tsv", "strings.tsv")


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        yield from csv.DictReader(file, delimiter="\t")


def tsv(columns, records):
    output = io.StringIO()
    writer = csv.writer(output, delimiter="\t", lineterminator="\n")
    writer.writerow(columns)
    writer.writerows(records)
    return output.getvalue()


def listing_locations(directory, functions):
    listings = defaultdict(list)
    for function in functions:
        listings[function["output"]].append(function)

    for listing, group in listings.items():
        path = directory / listing
        if path.suffix == ".txt":
            if not path.is_file() or len(group) != 1:
                raise ValueError(f"Invalid assembly listing {path}")
            yield group[0], 1
            continue
        entries = {}
        with path.open(encoding="utf-8-sig") as file:
            for line_number, line in enumerate(file, 1):
                marker = FUNCTION_MARKER.match(line)
                if marker:
                    entries[marker[1]] = line_number
        for function in group:
            yield function, entries[function["rva"]]


def wrapper_target(instructions):
    ops = tuple(instruction.mnemonic for instruction in instructions)
    if ops == ("jmp",):
        transfer = instructions[0]
    elif ops == ("sub", "call", "add", "ret") and instructions[0].op_str.startswith("rsp, ") and \
            instructions[0].op_str == instructions[2].op_str and not instructions[3].op_str:
        transfer = instructions[1]
    else:
        return None
    if transfer.op_str.startswith("0x"):
        return int(transfer.op_str, 16)
    return None


def procedure_labels(paths, game, odin):
    """Use Replica's reference-first naming and conservative wrapper propagation."""
    import pefile
    from capstone import CS_ARCH_X86, CS_MODE_64, Cs

    image = pefile.PE(str(game))
    code = image.get_memory_mapped_image()
    decoder = Cs(CS_ARCH_X86, CS_MODE_64)
    entries = {int(row["rva"], 16): row for row in rows(paths / "functions.tsv")}
    candidates = defaultdict(set)
    for row in rows(odin):
        if row["unwind_entry_rva"] and row["source_procedure"]:
            rva = int(row["unwind_entry_rva"], 16)
            if rva in entries:
                candidates[rva].add((row["source_file"], row["source_procedure"]))
    labels = {}
    for rva, names in candidates.items():
        if len(names) == 1:
            (file, procedure), = names
            labels[rva] = (f"{file}::{procedure}", "source-location reference")

    # Propagate only a direct jump or a single call with balanced stack setup.
    # Callers that perform additional work keep their own anonymous entries.
    wrappers = {}
    for rva, row in entries.items():
        if rva in candidates or not row["name"].startswith("FUN_"):
            continue
        end = int(row["last_body_rva"], 16) + 1
        if not 2 <= end - rva <= 16 or end > len(code):
            continue
        instructions = list(decoder.disasm(code[rva:end], rva))
        if sum(instruction.size for instruction in instructions) != end - rva:
            continue
        target = wrapper_target(instructions)
        if target in entries and target != rva:
            wrappers[rva] = target

    while True:
        resolved = {rva: (labels[target][0], f"direct wrapper of 0x{target:08x}")
                    for rva, target in wrappers.items() if rva not in labels and target in labels}
        if not resolved:
            break
        labels.update(resolved)

    records = [(f"0x{rva:08x}", entries[rva]["name"], *labels.get(rva, ("", "multiple references")),
                " | ".join(f"{file}::{proc}" for file, proc in sorted(candidates.get(rva, ()))))
               for rva in sorted(candidates.keys() | labels.keys())]
    return tsv(("rva", "decompiler_name", "candidate_label", "basis", "source_location_candidates"), records)


def make_archive(analysis, tag, game, functions_map=None, reference_map=None):
    export = analysis / f"{tag}-decompilation.zip"
    temporary = export.with_suffix(".zip.tmp")
    odin = analysis / f"{tag}-game-odin.tsv"
    image = analysis / f"{tag}-game" / "image.tsv"
    recorded_hash = dict(line.split("\t", 1) for line in image.read_text(encoding="utf-8").splitlines())["SHA-256"]
    if hashlib.sha256(game.read_bytes()).hexdigest() != recorded_hash.lower():
        raise ValueError("The game binary does not match the decompilation export")
    best = []
    file_hashes = []
    counts = {}
    with ZipFile(temporary, "w", compression=ZIP_DEFLATED, compresslevel=5) as archive:
        def add(name, data):
            archive.writestr(name, data)
            file_hashes.append((hashlib.sha256(data).hexdigest(), name))

        for component in COMPONENTS:
            directory = analysis / f"{tag}-{component}"
            functions = list(rows(directory / "functions.tsv"))
            overrides = {}
            retry = directory.with_name(directory.name + "-focused")
            if not (retry / "functions.tsv").is_file():
                retry = directory.with_name(directory.name + "-retry")
            if (retry / "functions.tsv").is_file():
                recovered = [row for row in rows(retry / "functions.tsv") if row["status"] == "recovered"]
                overrides = {row["rva"]: (row, line) for row, line in listing_locations(retry, recovered)}
            recovered = 0
            for original, location in listing_locations(directory, functions):
                function, line = overrides.get(original["rva"], (original, location))
                listing = ("retry/" if function is not original else "") + function["output"]
                best.append((component, function["rva"], function["name"], function["status"],
                             f"{component}/{listing}", line))
                recovered += function["status"] == "recovered"
            counts[component] = (len(functions), recovered, len(functions) - recovered)
            primary = set(INDEXES) | {row["output"] for row in functions}
            for name in sorted(primary):
                add(f"{component}/{name}", (directory / name).read_bytes())
            for name in sorted({row["output"] for row, _ in overrides.values()}):
                add(f"{component}/retry/{name}", (retry / name).read_bytes())

        columns = ("component", "rva", "decompiler_name", "status", "listing", "one_based_line")
        add("functions.tsv", tsv(columns, sorted(best, key=lambda row: (COMPONENTS.index(row[0]), row[1]))).encode())
        add("coverage.tsv", tsv(("component", "functions", "pseudocode", "assembly"),
                                ((name, *count) for name, count in counts.items())).encode())
        add("game/odin-locations.tsv", odin.read_bytes())
        add("game/procedure-labels.tsv", procedure_labels(analysis / f"{tag}-game", game, odin).encode())
        if functions_map:
            add("comparison/aligned-functions.tsv", functions_map.read_bytes())
        if reference_map:
            add("comparison/aligned-references.tsv", reference_map.read_bytes())
        add("README.txt", (
            f"PZ: RE {tag} native decompilation\n\n"
            "Start with functions.tsv, which points to one listing and one line per analyzed procedure.\n"
            "Each component also has its first-pass index, call edges, symbols and strings.\n"
            "Addresses are relative to each image's base in its image.tsv.\n"
            "Pseudocode is generated by Ghidra. Candidate labels are derived from Odin references\n"
            "and direct wrappers. Inlining can leave several source candidates for one body.\n"
            "The archive contains text exports. SDL2.dll, baked data, saves, and executables are excluded.\n"
        ).encode())
        archive.writestr("SHA256SUMS.txt", "".join(f"{digest}  {name}\n" for digest, name in file_hashes))

    with ZipFile(temporary) as archive:
        invalid = archive.testzip()
        if invalid:
            raise ValueError(f"Invalid ZIP entry {invalid}")
        entries = set(archive.namelist())
        if not all(listing in entries for _, _, _, _, listing, _ in best):
            raise ValueError("A function index points outside the archive")
    temporary.replace(export)
    print(f"{export}\n{counts}\n{hashlib.sha256(export.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("analysis", type=Path)
    parser.add_argument("tag")
    parser.add_argument("game", type=Path)
    parser.add_argument("--functions-map", type=Path)
    parser.add_argument("--reference-map", type=Path)
    arguments = parser.parse_args()
    make_archive(arguments.analysis, arguments.tag, arguments.game, arguments.functions_map, arguments.reference_map)

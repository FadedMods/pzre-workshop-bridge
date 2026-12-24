"""Audit JVM contracts from a staged profile or an unmodified launcher scan."""

import argparse
from collections import Counter, defaultdict
from contextlib import ExitStack
from hashlib import file_digest
from io import BytesIO
import json
from pathlib import Path
import re
import struct
from zipfile import ZipFile

from StockCallInventory import ClassArchive, ClassFile, STOCK_JAVA, mixin_methods


GAME = (*STOCK_JAVA, "org/lwjglx/")
LOADER = ("com/fadedmods/fjl/", "me/zed_0xff/zombie_buddy/")
NATIVE = 0x0100
PUBLIC_OR_PROTECTED = 0x0001 | 0x0004
DESCRIPTOR_CLASS = re.compile(r"L([^;]+);")
FIELD_SELECTOR = re.compile(r"L([^;]+);([^:]+):(.+)")


def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def references(node):
    yield from node.stock_uses()
    for entry in node.pool:
        if entry and entry[0] in (12, 16):
            signature = node.text(entry[-1])
            for owner in DESCRIPTOR_CLASS.findall(signature):
                yield "class", owner, "", ""


def mixin_references(contract):
    for owner in contract["targets"]:
        yield "mixin-class", owner, "", ""
    yield from mixin_methods(contract)
    for operation in contract["operations"]:
        annotation = operation["annotation"].rsplit("/", 1)[-1]
        if annotation == "Shadow;" and operation["kind"] == "field":
            for owner in contract["targets"]:
                yield "mixin-field", owner, operation["name"], operation["descriptor"]
        points = operation["values"].get("at", [])
        if points and isinstance(points[0], str):
            points = [points]
        for _, values in points:
            match = FIELD_SELECTOR.fullmatch(values.get("target", ""))
            if values.get("value") == "FIELD" and match:
                yield "mixin-field", *match.groups()


def selected_archives(profile):
    seen = set()
    for row in profile.read_text(encoding="utf-8-sig").splitlines():
        fields = row.split("\t")
        if fields[0] == "fjl" and len(fields) >= 3:
            path = Path(fields[2])
        elif fields[0] == "zb" and len(fields) >= 4:
            path = Path(fields[3])
        else:
            continue
        selected = fields[0], fields[1], path
        if selected not in seen:
            seen.add(selected)
            yield selected


def scanned_archives(catalog, ids):
    """Read declarations even for build-blocked mods. Never write a launch profile."""
    mods = {mod["Id"]: mod for mod in catalog["Mods"]}
    archives, selection = [], []
    for ident in dict.fromkeys(ids):
        mod = mods.get(ident)
        if not mod:
            raise ValueError(f"Unknown mod id in scan: {ident}")
        selection.append({key: mod.get(key) for key in (
            "Id", "ContentVersion", "VersionMin", "VersionMax", "Status", "Detail", "RuntimeBlocker")})
        paths = mod.get("FjlJavaArchives") or []
        if paths:
            archives.extend(("fjl", ident, Path(path)) for path in paths)
        elif mod.get("ZombieBuddyArchive"):
            archives.append(("zb", ident, Path(mod["ZombieBuddyArchive"])))
        else:
            raise ValueError(f"No declared FJL or ZombieBuddy archive for {ident}")
    return archives, selection


def collect(profile, side, archives=None):
    usage = defaultdict(set)
    included = []
    excluded = []
    for provider, owner, path in (selected_archives(profile) if archives is None else archives):
        with ZipFile(path) as archive:
            if provider == "fjl":
                manifest = json.loads(archive.read("META-INF/faded-java-mod.json"))
                environment = manifest.get("environment", "BOTH").upper()
                if environment in ("CLIENT", "SERVER") and environment != side:
                    excluded.append({"owner": owner, "jar": path.name, "side": environment})
                    continue
            included.append({"provider": provider, "owner": owner, "jar": path.name,
                             "sha256": digest(path)})
            for entry in archive.infolist():
                if not entry.filename.endswith(".class") or entry.filename.startswith("META-INF/versions/"):
                    continue
                node = ClassFile(archive.read(entry))
                for reference in references(node):
                    if reference[1].startswith(GAME + LOADER):
                        usage[reference].add(owner)
                contract = node.mixin_contract()
                if contract:
                    for reference in mixin_references(contract):
                        if reference[1].startswith(GAME + LOADER):
                            usage[reference].add(owner)
    return usage, included, excluded


def resolve(index, kind, owner, member, descriptor):
    remaining = [owner]
    visited = set()
    while remaining:
        current = remaining.pop()
        if current in visited:
            continue
        visited.add(current)
        node = index.get(current)
        if node is None:
            continue
        if kind == "class" or (member, descriptor) in node.members[kind]:
            return node
        if member != "<init>":
            remaining.extend(reversed(node.parents))
    return None


def instructions(code):
    offset = 0
    while offset < len(code):
        opcode = code[offset]
        yield offset, opcode
        if opcode in (0xAA, 0xAB):
            aligned = (offset + 4) & ~3
            if opcode == 0xAA:
                low, high = struct.unpack_from(">ii", code, aligned + 4)
                offset = aligned + 12 + (high - low + 1) * 4
            else:
                pairs, = struct.unpack_from(">i", code, aligned + 4)
                offset = aligned + 8 + pairs * 8
        elif opcode == 0xC4:
            offset += 6 if code[offset + 1] == 0x84 else 4
        elif opcode in (0xB9, 0xBA, 0xC8, 0xC9):
            offset += 5
        elif opcode == 0xC5:
            offset += 4
        elif (0x99 <= opcode <= 0xA8 or 0xB2 <= opcode <= 0xB8 or
              opcode in (0x11, 0x13, 0x14, 0x84, 0xBB, 0xBD, 0xC0, 0xC1, 0xC6, 0xC7)):
            offset += 3
        elif (0x15 <= opcode <= 0x19 or 0x36 <= opcode <= 0x3A or opcode in (0x10, 0x12, 0xA9, 0xBC)):
            offset += 2
        else:
            offset += 1


def implementation(index, node, kind, member, descriptor):
    if kind == "class":
        return "class declaration"
    method = node.member_details[kind, member, descriptor]
    if kind == "field":
        return "field declaration"
    if method["access"] & NATIVE:
        return "native declaration"
    code = method.get("code")
    if code is None:
        return "no method body"
    if code == b"\xb1":
        return "empty return"
    decoded = list(instructions(code))
    if len(decoded) == 2 and 0x01 <= decoded[0][1] <= 0x14 and 0xAC <= decoded[1][1] <= 0xB0:
        return "constant return"
    for offset, opcode in decoded:
        if opcode not in (0xB6, 0xB7, 0xB8, 0xB9):
            continue
        number, = struct.unpack_from(">H", code, offset + 1)
        _, owner, signature = node.pool[number]
        _, name, desc = node.pool[signature]
        target = node.class_name(owner)
        name, desc = node.text(name), node.text(desc)
        called = resolve(index, "method", target, name, desc)
        if called and called.member_details["method", name, desc]["access"] & NATIVE:
            return "direct native call"
    return "Java bytecode"


def signature(reference):
    role, owner, member, descriptor = reference
    kind = {"mixin-class": "class", "mixin-field": "field", "patched-method": "method",
            "injection-anchor": "method"}.get(role, role)
    return kind, owner, member, descriptor


def audit_reference(stock, effective, reference):
    kind, owner, member, descriptor = reference
    baseline = resolve(stock, kind, owner, member, descriptor)
    resolved = resolve(effective, kind, owner, member, descriptor)
    if resolved:
        status = "resolved loader API" if owner.startswith(LOADER) else "resolved game API"
        body = implementation(effective, resolved, kind, member, descriptor)
    elif effective.get(owner):
        status, body = "missing runtime member", None
    else:
        status, body = "missing runtime class", None
    return {"kind": kind, "owner": owner, "member": member, "descriptor": descriptor,
            "stock_definition": baseline is not None, "runtime_status": status,
            "declared_by": resolved.name if resolved else None, "implementation": body}


def stock_surface(archive, effective):
    totals = Counter()
    present = Counter()
    for entry in archive.infolist():
        if not entry.filename.startswith("zombie/") or not entry.filename.endswith(".class"):
            continue
        node = ClassFile(archive.read(entry))
        if not node.access & PUBLIC_OR_PROTECTED:
            continue
        totals["class"] += 1
        present["class"] += effective.get(node.name) is not None
        for (kind, member, descriptor), details in node.member_details.items():
            if not details["access"] & PUBLIC_OR_PROTECTED or member == "<clinit>":
                continue
            totals[kind] += 1
            present[kind] += resolve(effective, kind, node.name, member, descriptor) is not None
    return {key: {"stock": value, "runtime_present": present[key]} for key, value in totals.items()}


def counts(rows):
    result = defaultdict(Counter)
    for row in rows:
        role = row["kind"]
        result[role][row["runtime_status"]] += 1
        if row["implementation"]:
            result[role][row["implementation"]] += 1
        if row["stock_definition"]:
            result[role]["stock definition"] += 1
            if row["declared_by"] is None:
                result[role]["stock definition missing at runtime"] += 1
    return dict(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--profile", type=Path)
    source.add_argument("--scan", type=Path, help="Launcher scan --json file for offline analysis")
    parser.add_argument("--mod", action="append", default=[], help="Mod id from --scan, repeat for multiple mods")
    parser.add_argument("--stock", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--fjl", type=Path, required=True)
    parser.add_argument("--library", type=Path, action="append", default=[])
    parser.add_argument("--side", choices=("CLIENT", "SERVER"), default="CLIENT")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if bool(args.scan) != bool(args.mod):
        parser.error("--scan requires one or more --mod ids, and --mod requires --scan")
    archives, selection = None, None
    if args.scan:
        catalog = json.loads(args.scan.read_text(encoding="utf-8-sig"))
        archives, selection = scanned_archives(catalog, args.mod)
    usage, included, excluded = collect(args.profile, args.side, archives)
    owners = defaultdict(set)
    roles = defaultdict(set)
    for reference, mods in usage.items():
        symbol = signature(reference)
        owners[symbol].update(mods)
        roles[symbol].add(reference[0])
    with ExitStack() as files:
        stock_zip = files.enter_context(ZipFile(args.stock))
        bridge = files.enter_context(ZipFile(args.bridge))
        fjl = files.enter_context(ZipFile(args.fjl))
        embedded = files.enter_context(ZipFile(BytesIO(fjl.read("META-INF/fjl/zombiebuddy-api.jar"))))
        extra = [files.enter_context(ZipFile(path)) for path in args.library]
        effective = ClassArchive(bridge, fjl, embedded, *extra, capture_code=True)
        stock = ClassArchive(stock_zip)
        rows = [dict(audit_reference(stock, effective, key), mods=sorted(owners[key]), roles=sorted(roles[key]))
                for key in sorted(owners)]
        summary = counts(rows)
        by_role = counts(dict(row, kind=role) for row in rows for role in row["roles"])
        surface = stock_surface(stock_zip, effective)
    report = {
        "inputs": {"side": args.side, "stock_sha256": digest(args.stock),
                   "bridge_sha256": digest(args.bridge), "fjl_sha256": digest(args.fjl),
                   "libraries": [{"jar": path.name, "sha256": digest(path)} for path in args.library]},
        "selected_archives": included, "opposite_side_archives": excluded,
        "stock_public_and_protected_declared_surface": surface,
        "unique_signatures": len(rows), "counts_by_symbol_kind": summary, "counts_by_reference_role": by_role,
        "references": rows,
        "scope": [
            "A runtime member or class means its descriptor resolves from the packaged classpath.",
            "A native declaration or direct native call is structural evidence. Availability still depends on layout, world and authority.",
            "Mixin targets and anchors are listed separately. Symbol resolution alone does not prove an injection or lifecycle callback.",
            "The audit excludes JDK module metadata, reflection strings, indirect dispatch, Lua calls and runtime behavior.",
        ],
    }
    if args.scan:
        report["inputs"].update(scan_sha256=digest(args.scan), stock_version=catalog["StockVersion"])
        report["scan_selection"] = selection
        report["scope"].append("Scan mode inspects declared archives, including incompatible versions. It grants no launch eligibility.")
    else:
        report["inputs"]["profile_sha256"] = digest(args.profile)
    report["unresolved_loader_references"] = [
        row for row in rows if row["owner"].startswith(LOADER) and row["runtime_status"].startswith("missing")
    ]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"selected_archives": len(included), "unique_signatures": len(rows),
                      "unresolved_loader_references": len(report["unresolved_loader_references"]),
                      "stock_surface": surface, "counts": summary}, indent=2))


if __name__ == "__main__":
    main()

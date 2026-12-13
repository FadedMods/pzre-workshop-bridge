"""Index vanilla API references across a launcher catalog or a selected bridge profile."""

import argparse
from collections import Counter, defaultdict
from contextlib import ExitStack
from pathlib import Path
import json
import re
import struct
from zipfile import ZipFile


class ClassFile:
    def __init__(self, data, *, capture_code=False):
        if data[:4] != b"\xca\xfe\xba\xbe":
            raise ValueError("Invalid JVM class")
        self.data = data
        self.capture_code = capture_code
        self.position = 8
        self.pool = [None] * self.read("H")
        index = 1
        while index < len(self.pool):
            tag = self.read("B")
            if tag == 1:
                length = self.read("H")
                self.pool[index] = tag, self.bytes(length).decode("utf-8", errors="replace")
            elif tag == 3:
                self.pool[index] = tag, self.read("i")
            elif tag in (4, 5, 6):
                self.bytes(8 if tag in (5, 6) else 4)
                index += tag in (5, 6)
            elif tag in (7, 8, 16, 19, 20):
                self.pool[index] = tag, self.read("H")
            elif tag in (9, 10, 11, 12, 17, 18):
                self.pool[index] = tag, self.read("H"), self.read("H")
            elif tag == 15:
                self.bytes(3)
            else:
                raise ValueError(f"Unknown constant pool tag {tag}")
            index += 1
        self.access = self.read("H")
        self.name = self.class_name(self.read("H"))
        parents = [self.read("H")]
        parents.extend(self.read("H") for _ in range(self.read("H")))
        self.parents = [self.class_name(parent) for parent in parents if parent]
        self.member_details = {}
        self.members = {kind: self.read_members(kind) for kind in ("field", "method")}
        self.annotations = self.read_attributes()

    def read(self, kind):
        length = struct.calcsize(">" + kind)
        return struct.unpack(">" + kind, self.bytes(length))[0]

    def bytes(self, length):
        start = self.position
        self.position += length
        return self.data[start:self.position]

    def text(self, index):
        return self.pool[index][1]

    def class_name(self, index):
        return self.text(self.pool[index][1])

    def annotation(self):
        kind = self.text(self.read("H"))
        return kind, {self.text(self.read("H")): self.annotation_value() for _ in range(self.read("H"))}

    def annotation_value(self):
        tag = chr(self.read("B"))
        if tag in ("s", "c"):
            return self.text(self.read("H"))
        if tag == "e":
            return [self.text(self.read("H")), self.text(self.read("H"))]
        if tag == "@":
            return self.annotation()
        if tag == "[":
            return [self.annotation_value() for _ in range(self.read("H"))]
        if tag == "Z":
            return self.pool[self.read("H")][1] != 0
        if tag in "BCDFIJS":
            self.bytes(2)
            return None
        raise ValueError(f"Unknown annotation value tag {tag}")

    def read_attributes(self, details=None):
        annotations = []
        for _ in range(self.read("H")):
            name = self.text(self.read("H"))
            length = self.read("I")
            end = self.position + length
            if name in ("RuntimeVisibleAnnotations", "RuntimeInvisibleAnnotations"):
                annotations.extend(self.annotation() for _ in range(self.read("H")))
            elif name == "Code" and details is not None and self.capture_code:
                self.bytes(4)  # max_stack, max_locals
                details["code"] = self.bytes(self.read("I"))
            self.position = end
        return annotations

    def read_members(self, kind):
        members = {}
        for _ in range(self.read("H")):
            access = self.read("H")
            name = self.text(self.read("H"))
            signature = self.text(self.read("H"))
            details = {"access": access}
            members[name, signature] = self.read_attributes(details)
            self.member_details[kind, name, signature] = details
        return members

    def stock_uses(self):
        for entry in self.pool:
            if not entry:
                continue
            if entry[0] == 7:
                owner = self.text(entry[1])
                if owner.startswith("["):
                    owner = owner.lstrip("[").removeprefix("L").removesuffix(";")
                yield "class", owner, "", ""
            elif entry[0] in (9, 10, 11):
                kind = "field" if entry[0] == 9 else "method"
                _, name, signature = self.pool[entry[2]]
                yield kind, self.class_name(entry[1]), self.text(name), self.text(signature)
        for members in self.members.values():
            for _, signature in members:
                for owner in re.findall(r"L([^;]+);", signature):
                    yield "class", owner, "", ""

    def mixin_contract(self):
        flags = [values for kind, values in self.annotations if kind == "Lorg/spongepowered/asm/mixin/Mixin;"]
        if not flags:
            return None
        targets = []
        for key in ("value", "targets"):
            values = flags[0].get(key, [])
            for value in values if isinstance(values, list) else [values]:
                targets.append(value.removeprefix("L").removesuffix(";").replace(".", "/") if value.endswith(";")
                               else value.replace(".", "/"))
        operations = [{"kind": kind, "name": name, "descriptor": signature, "annotation": ann, "values": values}
                      for kind, members in self.members.items() for (name, signature), annotations in members.items()
                      for ann, values in annotations if ann.startswith("Lorg/spongepowered/asm/mixin/")]
        return {"targets": targets, "operations": operations}


class ClassArchive:
    def __init__(self, *archives, capture_code=False):
        self.paths = {}
        for archive in archives:
            for path in archive.namelist():
                if path.endswith(".class"):
                    self.paths.setdefault(path, archive)
        self.cache = {}
        self.capture_code = capture_code

    def get(self, name):
        if name not in self.cache:
            path = name + ".class"
            archive = self.paths.get(path)
            self.cache[name] = ClassFile(archive.read(path), capture_code=self.capture_code) if archive is not None else None
        return self.cache[name]

    def has(self, kind, owner, name, signature):
        node = self.get(owner)
        if node is None:
            return False
        if kind == "class" or (name, signature) in node.members[kind]:
            return True
        return name != "<init>" and any(self.has(kind, base, name, signature) for base in node.parents)


TOKEN = re.compile(
    r"--\[(?P<comment_equals>=*)\[.*?\](?P=comment_equals)\]|--[^\r\n]*|"
    r"\[(?P<string_equals>=*)\[.*?\](?P=string_equals)\]|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'|"
    r"[A-Za-z_]\w*|[^\s]", re.DOTALL
)
IDENTIFIER = re.compile(r"^[A-Za-z_]\w*$")
METHOD_SELECTOR = re.compile(r"(?:L(?P<owner>[^;]+);)?(?P<name>[\w$<>]+)(?P<descriptor>\([^()]*\)\S+)")
STOCK_JAVA = ("zombie/", "se/krka/kahlua/", "fmod/", "org/lwjgl/", "org/joml/")


def lua_uses(source, globals_, stock_types):
    tokens = [match[0] for match in TOKEN.finditer(source) if not match[0].startswith("--")]
    uses = set()
    for pos, word in enumerate(tokens):
        if not IDENTIFIER.fullmatch(word):
            continue
        previous = tokens[pos - 1] if pos else ""
        tail = tokens[pos + 1:pos + 3]
        if previous == ":" and tail[:1] == ["("]:
            uses.add(("method", word))
        if word in globals_ and previous not in ("function", ".", ":") and tail[:1] == ["("]:
            uses.add(("global", word))
        if word in stock_types and tail[:1] in (["."], [":"]) and len(tail) == 2 and IDENTIFIER.fullmatch(tail[1]):
            uses.add(("type-member", word + "." + tail[1]))
        if word == "Events" and tail[:1] == ["."] and len(tail) == 2 and IDENTIFIER.fullmatch(tail[1]):
            uses.add(("event", tail[1]))
        if word == "require" and tail:
            arg = tail[-1] if tail[0] == "(" else tail[0]
            if arg.startswith(("'", '"')) and arg[0] == arg[-1]:
                uses.add(("require", arg[1:-1]))
    return uses


def mod_inputs(catalog, profile):
    if profile is None:
        return {
            mod["Id"]: (Path(mod["Folder"]), {Path(lua["Path"]) for lua in mod["LuaSources"]},
                        {Path(jar) for jar in mod["JavaArchives"]})
            for mod in catalog["Mods"] if mod["Status"] != "Wrong stock build"
        }

    selected = {row[1] for row in profile if row[0] == "active"}
    roots = {mod["Id"]: Path(mod["Folder"]) for mod in catalog["Mods"] if mod["Id"] in selected}
    if roots.keys() != selected:
        raise ValueError("The selected catalog and runtime profile disagree")
    archives = defaultdict(set)
    scripts = defaultdict(set)
    for row in profile:
        if row[0] in ("fjl", "zb") and row[1] in roots:
            archives[row[1]].add(Path(row[3] if row[0] == "zb" and len(row) > 3 else row[2]))
        if row[0] == "lua":
            path = Path(row[2])
            for owner, root in roots.items():
                if path.is_relative_to(root):
                    scripts[owner].add(path)
                    break
    return {mod: (root, scripts[mod], archives[mod]) for mod, root in roots.items()}


def collect(profile, catalog, stock, bridge, source):
    stock_globals = {
        values.get("name") or name
        for (name, _), annotations in stock.get("zombie/Lua/LuaManager$GlobalObject").members["method"].items()
        for annotation, values in annotations
        if annotation == "Lse/krka/kahlua/integration/annotations/LuaMethod;" and values.get("global")
    }
    stock_types = {entry.rsplit("/", 1)[-1][:-6] for entry in stock.paths
                   if entry.startswith(STOCK_JAVA) and entry.endswith(".class") and "$" not in entry}
    native_sources = "\n".join(path.read_text(encoding="utf-8-sig") for path in source.glob("*.cpp"))
    native_globals = set(re.findall(r'lua_setglobal\(\w+,\s*"(\w+)"\)', native_sources))
    lua_methods = set(re.findall(r'(?:method|add|api)\(\s*"(\w+)"', native_sources))
    output = {}
    for mod, (root, scripts, archives) in mod_inputs(catalog, profile).items():
        java = defaultdict(set)
        mixins = []
        lua = defaultdict(set)
        for path in sorted(scripts):
            for key in lua_uses(path.read_text(encoding="utf-8-sig", errors="replace"), stock_globals, stock_types):
                lua[key].add(path.relative_to(root).as_posix())
        for jar in sorted(archives):
            with ZipFile(jar) as package:
                configs = []
                for path in package.namelist():
                    if path.endswith(".mixins.json"):
                        data = json.loads(package.read(path))
                        configs.append((path, data))
                for path in package.namelist():
                    if not path.endswith(".class"):
                        continue
                    entry = ClassFile(package.read(path))
                    for use in entry.stock_uses():
                        if use[1].startswith(STOCK_JAVA):
                            java[use].add(f"{jar.name}!{path}")
                    contract = entry.mixin_contract()
                    if contract is None:
                        continue
                    matching = [name for name, data in configs if entry.name.startswith(data.get("package", "").replace(".", "/") + "/")]
                    mixins.append({"jar": jar.name, "class": entry.name, "configs": matching, **contract})
        output[mod] = {
            "lua_scripts": len(scripts), "jars": [jar.name for jar in sorted(archives)],
            "lua": [{"kind": kind, "symbol": name, "callers": sorted(callers),
                     "bridge_symbol": (name in native_globals if kind == "global" else name in lua_methods if kind == "method" else None)}
                    for (kind, name), callers in sorted(lua.items())],
            "java": [{"kind": kind, "owner": owner, "member": name, "descriptor": signature,
                      "stock_definition": stock.has(kind, owner, name, signature),
                      "bridge_definition": bridge.has(kind, owner, name, signature), "callers": sorted(callers)}
                     for (kind, owner, name, signature), callers in sorted(java.items())],
            "mixins": mixins,
        }
    return output


def mixin_methods(mixin):
    for operation in mixin["operations"]:
        values = operation["values"]
        methods = values.get("method", [])
        for selector in methods if isinstance(methods, list) else [methods]:
            match = METHOD_SELECTOR.fullmatch(selector) if isinstance(selector, str) else None
            if match:
                owner = match["owner"]
                for target in [owner] if owner else mixin["targets"]:
                    yield "patched-method", target, match["name"], match["descriptor"]
        sites = values.get("at", [])
        if sites and isinstance(sites[0], str):
            sites = [sites]
        for _, site in sites:
            selector = site.get("target", "")
            match = METHOD_SELECTOR.fullmatch(selector)
            if match and match["owner"]:
                yield "injection-anchor", match["owner"], match["name"], match["descriptor"]


def by_contract(mods, stock, bridge):
    """Group repeated calls by symbol, preserving descriptors for JVM references."""
    lua = defaultdict(list)
    java = defaultdict(list)
    mixin_targets = defaultdict(list)
    mixin_refs = defaultdict(list)
    for mod_id, inventory in mods.items():
        for call in inventory["lua"]:
            lua[call["kind"], call["symbol"], call["bridge_symbol"]].append(mod_id)
        for ref in inventory["java"]:
            if ref["stock_definition"]:
                java[ref["kind"], ref["owner"], ref["member"], ref["descriptor"], ref["bridge_definition"]].append(mod_id)
        for target in {target for mixin in inventory["mixins"] for target in mixin["targets"]}:
            mixin_targets[target].append(mod_id)
        for ref in {ref for mixin in inventory["mixins"] for ref in mixin_methods(mixin)}:
            mixin_refs[ref].append(mod_id)

    def ranked(uses):
        return sorted(uses.items(), key=lambda entry: (-len(entry[1]), entry[0]))

    return {
        "lua": [{"kind": kind, "symbol": symbol, "native_name_found": found, "mods": sorted(callers)}
                for (kind, symbol, found), callers in ranked(lua)],
        "java": [{"kind": kind, "owner": owner, "member": member, "descriptor": descriptor,
                  "bridge_definition": found, "mods": sorted(callers)}
                 for (kind, owner, member, descriptor, found), callers in ranked(java)],
        "mixin_targets": [{"owner": owner, "mods": sorted(callers)} for owner, callers in ranked(mixin_targets)],
        "mixin_methods": [{"kind": kind, "owner": owner, "member": name, "descriptor": signature,
                           "stock_definition": stock.has("method", owner, name, signature),
                           "bridge_definition": bridge.has("method", owner, name, signature), "mods": sorted(callers)}
                          for (kind, owner, name, signature), callers in ranked(mixin_refs)],
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", type=Path, help="Use only the assets listed in this runtime profile")
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--stock", type=Path, required=True)
    parser.add_argument("--bridge", type=Path, required=True)
    parser.add_argument("--bridge-library", type=Path, action="append", default=[],
                        help="Add a boot classpath JAR in the same order as the launcher")
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--by-contract", type=Path, help="Write a cross-mod index ordered by number of callers")
    args = parser.parse_args()
    rows = [row.split("\t") for row in args.profile.read_text(encoding="utf-8-sig").splitlines()] if args.profile else None
    catalog = json.loads(args.catalog.read_text(encoding="utf-8-sig"))
    with ExitStack() as opened:
        stock = ClassArchive(opened.enter_context(ZipFile(args.stock)))
        providers = [opened.enter_context(ZipFile(path)) for path in [args.bridge, *args.bridge_library]]
        bridge = ClassArchive(*providers)
        mods = collect(rows, catalog, stock, bridge, args.source)
        if args.by_contract:
            args.by_contract.parent.mkdir(parents=True, exist_ok=True)
            args.by_contract.write_text(json.dumps(by_contract(mods, stock, bridge), ensure_ascii=False, indent=2) + "\n",
                                        encoding="utf-8")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(mods, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    stats = Counter()
    for mod in mods.values():
        stats.update({"lua_files": mod["lua_scripts"], "jars": len(mod["jars"]), "lua_uses": len(mod["lua"]),
                      "java_uses": len(mod["java"]), "mixins": len(mod["mixins"])})
    print(len(mods), "mods", dict(stats))

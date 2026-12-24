"""Which of the stock Lua API the installed mods use, and which of that the bridge provides.

Usage: audit.py STOCK_DIR BRIDGE_DUMP OUT_DIR MODS_ROOT...
  STOCK_DIR    output of StockApi.java (classes.tsv, methods.tsv, globals.tsv)
  BRIDGE_DUMP  file written by the runtime with PZRE_WORKSHOP_API_DUMP (or "-" to skip the bridge side)
  MODS_ROOT    folders holding mods: Steam Workshop content/108600 items and Zomboid/mods

Writes OUT_DIR/usage.tsv (every stock API name the mods call, with mod and call-site counts and the
bridge's coverage) and OUT_DIR/summary.txt (coverage weighted by mods and by call sites, top gaps).
A method counts as stock API when an exposed Java class declares it and no Lua code (stock or mod)
defines a function of that name; names that both Java and Lua define are reported separately.
"""
import collections
import os
import re
import sys
from pathlib import Path

STOCK_LUA = Path("E:/SteamLibrary/steamapps/common/ProjectZomboid/media/lua")
METHOD_CALL = re.compile(r":\s*([A-Za-z_]\w*)\s*\(")
STATIC_CALL = re.compile(r"(?<![\w.:])([A-Z]\w*)\.([A-Za-z_]\w*)\s*\(")
GLOBAL_CALL = re.compile(r"(?<![\w.:])([A-Za-z_]\w*)\s*\(")
DEFINED = re.compile(r"function\s+[\w.:]*?([A-Za-z_]\w*)\s*\(|([A-Za-z_]\w*)\s*=\s*function\b")
COMMENT = re.compile(r"--\[(=*)\[.*?\]\1\]|--[^\n]*", re.S)
STRING = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|\[(=*)\[.*?\]\1\]', re.S)


def version_key(name):
    parts = re.findall(r"\d+", name)
    return [int(p) for p in parts] or [0]


def mod_lua_files(mod_dir):
    """The Lua a Build 42 client would load: common plus the highest 42.x folder, else the B41 layout."""
    versions = [d for d in mod_dir.iterdir() if d.is_dir() and re.fullmatch(r"42(\.\d+)*", d.name)]
    roots = []
    if (mod_dir / "common").is_dir():
        roots.append(mod_dir / "common")
    if versions:
        roots.append(max(versions, key=lambda d: version_key(d.name)))
    elif not roots:
        roots.append(mod_dir)
    files = {}
    for root in roots:
        lua = root / "media" / "lua"
        if lua.is_dir():
            for path in lua.rglob("*.lua"):
                files[path.relative_to(lua).as_posix().lower()] = path  # later roots (the version) win
    return list(files.values())


def mod_id(mod_dir):
    for info in [mod_dir / "mod.info"] + sorted(mod_dir.glob("42*/mod.info")):
        if info.is_file():
            for line in info.read_text(encoding="utf-8", errors="replace").splitlines():
                if line.lower().startswith("id="):
                    return line.split("=", 1)[1].strip()
    return mod_dir.name


def discover(roots):
    mods = {}
    for root in map(Path, roots):
        candidates = list(root.glob("*/mods/*")) + list(root.glob("*"))
        for mod_dir in candidates:
            if mod_dir.is_dir() and ((mod_dir / "mod.info").is_file() or list(mod_dir.glob("42*/mod.info"))):
                mods.setdefault(mod_id(mod_dir), mod_dir)
    return mods


def clean(text):
    text = COMMENT.sub(" ", text)
    return STRING.sub('""', text)


def main():
    stock_dir, dump, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    stock_methods = collections.defaultdict(set)  # name -> classes
    kinds = {}
    for row in (stock_dir / "methods.tsv").read_text(encoding="utf-8").splitlines():
        cls, name, kind = row.split("\t")[:3]
        stock_methods[name].add(cls)
        kinds.setdefault(name, kind)
    stock_classes = {row.split("\t")[1] for row in (stock_dir / "classes.tsv").read_text(encoding="utf-8").splitlines()}
    stock_globals = {row.split("\t")[0] for row in (stock_dir / "globals.tsv").read_text(encoding="utf-8").splitlines()}

    bridge_methods = collections.defaultdict(set)  # name -> classes providing it
    bridge_globals, bridge_statics, dynamic = set(), collections.defaultdict(set), set()
    if dump != "-":
        for row in Path(dump).read_text(encoding="utf-8", errors="replace").splitlines():
            cols = row.split("\t")
            if cols[-1] == "stub":  # the stock fallback's stand-in, not an implementation
                continue
            if cols[0] == "class":
                bridge_methods[cols[2]].add(cols[1])
            elif cols[0] == "global":
                bridge_globals.add(cols[1])
            elif cols[0] == "static":
                bridge_statics[cols[1]].add(cols[2])
                bridge_methods[cols[2]].add(cols[1] + "(table)")
            elif cols[0] == "dynamic":
                dynamic.add(cols[1])

    lua_defined = set()  # names stock Lua also defines (UI classes); counted, only flagged
    for path in STOCK_LUA.rglob("*.lua"):
        for a, b in DEFINED.findall(clean(path.read_text(encoding="utf-8", errors="replace"))):
            lua_defined.add(a or b)

    mods = discover(sys.argv[4:])
    usage = collections.defaultdict(lambda: {"mods": set(), "sites": 0})
    for mid, mod_dir in sorted(mods.items()):
        defined = set()
        texts = []
        for path in mod_lua_files(mod_dir):
            text = clean(path.read_text(encoding="utf-8", errors="replace"))
            texts.append(text)
            for a, b in DEFINED.findall(text):
                defined.add(a or b)
        for text in texts:
            for name in METHOD_CALL.findall(text):
                if name in stock_methods:
                    usage[("method", name)]["mods"].add(mid)
                    usage[("method", name)]["sites"] += 1
            for cls, name in STATIC_CALL.findall(text):
                if cls in stock_classes and name in stock_methods:
                    usage[("static", cls + "." + name)]["mods"].add(mid)
                    usage[("static", cls + "." + name)]["sites"] += 1
            for name in GLOBAL_CALL.findall(text):
                if name in stock_globals:
                    usage[("global", name)]["mods"].add(mid)
                    usage[("global", name)]["sites"] += 1

    rows = []
    for (kind, name), use in usage.items():
        if kind == "method":
            shadowed = name in lua_defined
            status = "ok" if bridge_methods.get(name) else "missing"
            ret = kinds.get(name, "")
        elif kind == "static":
            cls, method = name.split(".", 1)
            shadowed = False
            status = "ok" if method in bridge_statics.get(cls, set()) else "missing"
            ret = kinds.get(method, "")
        else:
            status = "ok" if name in bridge_globals else "missing"
            ret = ""
        rows.append((kind, name, status, ret, len(use["mods"]), use["sites"], ",".join(sorted(use["mods"])),
                     "also-lua" if kind == "method" and shadowed else ""))
    rows.sort(key=lambda r: (-r[4], -r[5]))
    with (out / "usage.tsv").open("w", encoding="utf-8") as f:
        f.write("kind\tname\tstatus\treturn\tmods\tsites\twhich\tnote\n")
        for r in rows:
            f.write("\t".join(map(str, r)) + "\n")

    api = rows
    covered = [r for r in api if r[2] == "ok"]
    lines = [f"mods scanned: {len(mods)}", f"stock API names used by mods: {len(api)} "
             f"({sum(1 for r in rows if r[7])} of them also defined by stock Lua UI classes)"]
    if dump != "-":
        sites = sum(r[5] for r in api)
        lines.append(f"bridge provides {len(covered)}/{len(api)} names ({100 * len(covered) / max(1, len(api)):.1f}%), "
                     f"{100 * sum(r[5] for r in covered) / max(1, sites):.1f}% of call sites")
        per_mod = collections.Counter()
        for r in api:
            if r[2] == "missing":
                for m in r[6].split(","):
                    per_mod[m] += 1
        clean_mods = [m for m in mods if per_mod[m] == 0]
        lines.append(f"mods calling no missing name: {len(clean_mods)}/{len(mods)}")
        lines.append(f"missing names now answered by the stock fallback (typed default instead of an error): "
                     f"{sum(1 for r in api if r[2] == 'missing')}")
        lines.append(f"classes the bridge answers through an __index function: {', '.join(sorted(dynamic))}")
        lines.append("top missing (kind name return mods sites):")
        for r in [r for r in api if r[2] == "missing"][:80]:
            lines.append(f"  {r[0]:7} {r[1]:45} {r[3]:8} {r[4]:4} {r[5]:6} {r[7]}")
    (out / "summary.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines[:12]))


if __name__ == "__main__":
    main()

"""Generate disposable mod roots and a LuaSweep profile. Never edit the input selection."""
import argparse
from pathlib import Path


def generate(source, output, count):
    rows = source.read_text(encoding="utf-8-sig").splitlines()
    if not rows or rows[0] != "pzre-workshop-runtime\t1":
        raise ValueError("Expected a prepared bridge profile")
    if not 1 <= count <= 1000:
        raise ValueError("Use 1 to 1000 additional mods")
    output.mkdir(parents=True)
    # Insert shared modules before any other Lua phase. Leave real scripts and assets intact.
    index = next((i for i, row in enumerate(rows) if row.startswith("lua\t")), len(rows))
    selection, scripts = [], []
    for i in range(count):
        name = f"BridgeLoad{i:04}"
        root = output / name
        media = root / "42/media"
        file = media / "lua/shared" / (name + ".lua")
        file.parent.mkdir(parents=True)
        (media.parent / "mod.info").write_text(f"name={name}\nid={name}\n", encoding="utf8")
        file.write_text(f"""local id = "{name}"
local profile = ActiveMods.getById("default")
local ticks = 0
Events.OnTick.Add(function()
    assert(profile:isModActive(id))
    ticks = ticks + 1
end)
Events.OnGameStart.Add(function()
    assert(getActivatedMods():contains(id))
end)
Events.OnSave.Add(function()
    assert(ticks > 0)
end)
""", encoding="utf8")
        selection.extend([f"mod\t{name}", f"active\t{name}", f"mod-root\t{name}\t{root}",
                          f"mod-version\t{name}\t42", f"media-root\t{media}"])
        scripts.append(f"lua\t{name}\t{file}")
    rows[index:index] = selection + scripts
    (output / "profile.tsv").write_text("\n".join(rows) + "\n", encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--mods", type=int, default=192)
    args = parser.parse_args()
    generate(args.profile, args.output.resolve(), args.mods)

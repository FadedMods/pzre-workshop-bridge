"""Check the real Lua mod profiler in a fresh graphical world on a disposable fork."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from LuaSweep import sweep


def check(game, stock):
    runtime = game / "workshop-bridge/runtime"
    with TemporaryDirectory(dir=runtime) as temp:
        root = Path(temp)
        rows = ["pzre-workshop-runtime\t1", "stock\t42.23.0", f"stock-lua\t{stock}", "ui\tmod"]
        # Same filename, similar root names. The child is deliberately expensive once.
        scripts = {"BeanCan": """
            LuaEventManager.AddEvent("CanOpened")
            Events.OnTick.Add(function()
                getPlayer():hasTrait(CharacterTrait.WEAK)
                triggerEvent("CanOpened")
                getPlayer():hasTrait(CharacterTrait.WEAK)
            end)
        """, "BeanCanPlus": """
            local n = 0
            Events.CanOpened.Add(function()
                getPlayer():getCharacterTraits():get(CharacterTrait.STRONG)
                n = n + 1
                if n == 120 then
                    local deadline = getTimestampMs() + 45
                    repeat until getTimestampMs() >= deadline
                end
            end)
        """}
        for name, script in scripts.items():
            mod = root / name
            file = mod / "42/media/lua/shared" / "Identical.lua"
            file.parent.mkdir(parents=True)
            file.write_text(script, encoding="utf8")
            rows.extend((f"mod\t{name}", f"active\t{name}", f"mod-root\t{name}\t{mod}",
                         f"mod-version\t{name}\t42", f"lua\t{name}/Identical\t{file}"))
        profile = root / "test.tsv"
        profile.write_text("\n".join(rows) + "\n", encoding="utf8")
        world = "Profile" + uuid.uuid4().hex[:10]
        dest = root / world
        sweep(game, profile, dest, world, 7, [], [], realtime=True, vsync_off=True, callbacks=False, mod_profiler=True)
        report = (dest / "mod-profile.txt").read_text(encoding="utf8")
        assert "\tfail\t" not in (dest / "create.tsv").read_text(encoding="utf8")
        assert str(root) not in report and str(stock) not in report
        assert "0 missed timings" in report and "World entry   0 " not in report
        spikes, rest = report.split("\nGAMEPLAY  |")
        game_rows, startup = rest.split("\nSTARTUP AND WORLD ENTRY")
        assert "BeanCanPlus  |  CanOpened Identical.lua:" in spikes
        for name in scripts:
            assert f"   {name}  |  Load Identical.lua" in startup
        def fields(name):
            return next(row.split() for row in game_rows.splitlines() if f"   {name}  |" in row)
        child, parent = fields("BeanCanPlus"), fields("BeanCan")
        assert int(child[5]) == int(parent[5]) >= 120, (child, parent)
        api = game_rows.split("\nGAMEPLAY API  |")[1]
        def traits(name):
            return int(next(row.split()[3] for row in api.splitlines() if row.endswith("   " + name)))
        assert traits("BeanCanPlus") == int(child[5])
        assert traits("BeanCan") == 2 * int(parent[5])
        assert float(child[1]) >= 40 and int(child[2]) >= 1, child
        assert float(parent[3]) < float(child[3]) / 2, (parent, child)
        assert "BeanCan  |  OnTick Identical.lua:" in game_rows
        print("Profiler attribution, nested callback, startup and same-frame spike checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("stock_lua", type=Path)
    args = parser.parse_args()
    check(args.fixture.resolve(strict=True), args.stock_lua.resolve(strict=True))

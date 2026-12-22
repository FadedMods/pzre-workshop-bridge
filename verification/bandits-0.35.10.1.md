# Workshop Bridge 0.35.10.1 source preview

Tests used disposable solo worlds on Windows with PZ:RE `a56fb6516`, stock Lua 42.23.0 and the mod UI. The [profiler guide](../README.md#find-expensive-mods) covers the launcher controls and report. The Windows release of 0.35.9.3 predates these changes.

## Bandits V2

With Workshop item `3268487204`, mod ID `Bandits2`, the launcher found 100 empty clothing templates and 45 distinct attack contact markers in the selected files. The bridge spawns native actors for the templates and keeps script identity separate from native clothing indices. The mod supplies profiles, clothing and decisions. The [catalog probe](../tests/BanditsProbe.lua) saw 36 clans and 307 profiles, and exercised both a virtual brain and a physical spawn.

The [world probe](../tests/BanditsWorldProbe.lua) requests a three-person clan from the mod, checks unique outfit IDs and cluster links, and samples tasks, appearance and movement. The [runner](../tests/bandits.py) saves and reopens the same world in a second process. The optional [directed melee test](../tests/BanditsCombatProbe.lua) calls the mod's damage model against a disposable player and checks the result after command delivery.

Use a fresh disposable copy configured with Bandits V2 and a new output name. Regenerate the runtime profile so it includes the outfit and attack records.

```powershell
python tests/bandits.py <fork> <profile.tsv> <output-folder> --combat
```

In the final run all three spawned, moved and came back with matching IDs and profiles. All three had human skins, clothing, active brains and assigned tasks in both sessions. Two moved during the ten-second reload sample. Neither session logged a failed Lua callback or a Lua UI error. Separately the directed melee run reduced health from 100 to 91.2. Its TSV still reported missing bindings for `addBlood`, `forceAwake`, `splatBlood`, `splatBloodFloorBig`, `playBloodSplatterSound` and `playerVoiceSound`.

Only the physical spawn and tested solo paths are covered. The bridge approximates attack timing using the XML contact percentage on a one-second action. Custom animation playback, positional audio, lighting, blood effects, injury duration, complete weapon behavior, autonomous raid scheduling and multiplayer still need work or testing. A successful Lua callback can still invoke an unmapped or approximate method. Inspect both `lua` and `translate` entries in the TSV.

## Project A-Life 1.5.6

In the [previous run](mod-profiler-0.35.10.0.md#startup-and-npcs), the first outpost tick took 179 ms. Two fresh 0.35.10.0 diagnostics here measured 185 and 228 ms. The corresponding 0.35.10.1 diagnostic measured **53 ms**. The first keepout pass took 11 ms, placement took 15 ms and town guard took 23 ms, including an 18 ms building scan. Later sampled outpost ticks were 17–25 ms. The first tick still missed a 16.67 ms frame budget.

The bridge now reuses copied sprite names, batches nearby building definitions during a single validated native read and reuses room data across getters. A buffered text reader and a bounded per-VM allocator reduce repeated work during catalog loading and UI updates. Catalog loading measured **724 ms** compared with 1,349 and 1,279 ms in the two baseline runs. The two file reads took 13 and 98 ms. Record decoding took 39 and 384 ms. These nested timings are part of the catalog total. Both observed NPCs moved and the mod reported zero runtime faults.

To repeat, add `--mod-profiler --probe tests/ProjectALifeStartupProbe.lua --probe tests/ProjectALifeHitchProbe.lua` to [LuaSweep](../tools/LuaSweep.py). Separate instrumented observations from normal gameplay performance. The timing build preceded final fixes for weapon sound and detached clothing lookups. Machine load, world placement and probe overhead vary.

## Gameplay FPS

The final comparison used one run per build per profile on the same disposable installation. LuaSweep ran with `--seconds 18 --realtime --vsync-off --no-callback-timing`, with mod profiling off. The table uses actual game frame intervals. It excludes whole five-second windows through frame 300, including early world-entry stalls.

| Profile | Source | Frames sampled | FPS | Worst window p95 (ms) | Longest frame (ms) | Bridge ms/frame |
|---|---|---:|---:|---:|---:|---:|
| A-Life + 192 | 0.35.10.0 | 2,516 | 167.59 | 13.546 | 63.468 | 3.819 |
| A-Life + 192 | 0.35.10.1 | 3,353 | 223.37 | 7.399 | 41.994 | 2.907 |
| 512 | 0.35.10.0 | 2,115 | 211.13 | 13.983 | 26.614 | 2.067 |
| 512 | 0.35.10.1 | 2,906 | 290.52 | 4.822 | 10.639 | 1.841 |

The preview ran first, mixed then 512. The baseline ran next in reverse profile order. Each [generated mod](../tests/large_profile.py) checks its own ID on every tick. All expected tick and save handlers ran in each session. There were no Lua callback failures or UI error messages in those four captures. The mixed sessions included real A-Life NPCs. Neither selection included Bandits.

These are short runs with substantial machine-load variation. The [previous four-run medians](mod-profiler-0.35.10.0.md#gameplay) for 0.35.10.0 alone were higher than both new samples. Repeat alternating runs under controlled load before quoting a percentage improvement or generalizing to other mod lists.

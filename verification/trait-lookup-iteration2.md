# Workshop Bridge trait lookup test

The supplied 2,065-frame report attributed 75.826 ms per frame to ToadTraits and Ahu'sToolWeapon together. Both listed an OnPlayerUpdate function as the slowest individual call. That column identifies one peak call. The total includes other callbacks. The report has no per-API counts, so it cannot tell us how much time either mod spent checking traits.

## What changed

Previously each membership check scanned native definitions until a match, validating the memory for every key. A miss scanned all definitions. The first membership check or addition in a frame now builds a bounded index from the native keys. The bridge owns those keys, discards the index on the next lookup in a new frame, and still reads the current player mask for every hit. Adding a trait takes effect immediately.

## Measurements

The [Lua probe](../tests/TraitLookupProbe.lua) exercises both membership APIs, aliases, missing definitions and a same-update write in a fresh default world. Each regular update performs 128 checks. Each row below represents a separate 12-second real-time harness run with VSync off, the mod profiler on, raw callback timing off and world entry excluded. Slow frames can extend the harness run. The measurements refer to the probe itself.

| Fork | Runtime | Gameplay frames | Mean ms/frame | Peak ms/frame | Frames at least 4 ms |
|---|---|---:|---:|---:|---:|
| a56fb6516 | Original, first run | 49 | 430.379 | 595.914 | 49 |
| a56fb6516 | Indexed, before API counters | 3,574 | 0.191 | 2.263 | 0 |
| a56fb6516 | Original, repeat | 49 | 579.759 | 777.294 | 49 |
| a56fb6516 | Indexed with API counters | 2,891 | 0.223 | 0.937 | 0 |
| 1b6561cfb | Indexed with API counters | 2,978 | 0.214 | 0.805 | 0 |

On 1b6561cfb the probe recorded 381,184 checks and 5,956 native memory queries. Those queries accounted for 0.136 ms of the 0.214 ms average. On both forks the probe recorded exactly 128 checks per profiled gameplay frame. The original builds did not measure query counts per mod. System load varied. The comparison isolates repeated trait checks and cannot predict FPS with the tester's actual mods, inventory or save.

## Reproduce

Use a disposable game copy with its baked data. Run `runtime-install --fork <copy>` with the build under test. Write a UTF-8 profile with the following tab-separated rows, substituting absolute paths. Use a fresh world name on every run. The probe adds Strong to the test character.

```text
pzre-workshop-runtime	1
stock	42.23.0
stock-lua	<stock game>\media\lua
ui	mod
mod	TraitProbe
active	TraitProbe
mod-root	TraitProbe	<repo>\tests
mod-version	TraitProbe	42
lua	TraitProbe	<repo>\tests\TraitLookupProbe.lua
```

```powershell
python -B tools/LuaSweep.py --fixture <copy> --profile <profile.tsv> --out <results> --world TraitTest --seconds 12 --realtime --vsync-off --mod-profiler --no-callback-timing
```

Check for the probe success message, a completed save, zero failed rows in `create.tsv` and zero missed timings. Check the TraitProbe row under Gameplay and Gameplay API. Run `tests/mod_profiler.py` separately for nested attribution. Run `tests/launcher_order.ps1` for selection, filtering and profiler summary checks.

For the next real-world comparison, keep the same save copy, inventory visibility and mod selection. Capture FPS with profiling off, then enable profiling for a separate run. Check the trait counts and query time for the heavy mods. The original CleanUI and BalaclavaSlot callbacks still need direct measurement.

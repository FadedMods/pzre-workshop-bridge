# Workshop Bridge 0.35.10.0 · Private Windows build

The [profiler guide](../README.md#find-expensive-mods) explains how to record and share a local snapshot. This build was tested on PZ:RE `a56fb6516`, with stock Lua 42.23.0, the mod UI and disposable solo worlds. No live saves or Workshop files were changed.

## Gameplay

Each entry is the median of four runs per build and profile. The [individual measurements](mod-profiler-0.35.10.0.csv) include all 16 runs.

| Profile | Bridge | FPS | Worst p95 (ms) | Longest frame (ms) | Bridge ms/frame | Lua events ms/frame |
|---|---|---:|---:|---:|---:|---:|
| Mixed | 0.35.9.3 | 175.7 | 9.28 | 105.11 | 3.915 | 1.942 |
| Mixed | 0.35.10.0 | 235.9 | 7.72 | 36.86 | 2.798 | 1.347 |
| 512 | 0.35.9.3 | 254.6 | 4.83 | 69.09 | 2.247 | 0.552 |
| 512 | 0.35.10.0 | 363.2 | 4.03 | 6.67 | 1.473 | 0.263 |

The mixed profile uses Project A-Life NPCs 1.5.6 and 192 generated mods. The 512-mod profile uses generated mods alone. Each generated mod looks up its own ID on every tick and checks that it ticked when saving. These measure active Lua dispatch with a large selection. They cannot represent the cost of hundreds of distinct Workshop mods.

Runs used [LuaSweep](../tools/LuaSweep.py) with `--seconds 22 --realtime --vsync-off --no-callback-timing`. The mod profiler was off. The game measured actual play-loop intervals. The display's refresh rate and Lua tick count were not used as FPS estimates. Each run drops whole timing windows through frame 300, then divides frames by elapsed time across the remaining complete windows. Worst p95 is the highest five-second window p95 in a run. Longest frame is the maximum interval in those same windows. Early world-entry work and some initial outpost hitches fall outside these statistics.

Machine load varied substantially. The first three comparisons were separate batches. The fourth put the old and new mixed runs back to back. They reached 224.8 and 225.5 FPS respectively, while the longest interval fell from 89.75 to 36.80 ms. The new mixed runs ranged from 126 to 272 FPS with two to six NPCs observed moving. One old 512-mod run slowed to 50.7 FPS with a 1,032 ms interval. It remains in the data. Native play cost also changed between runs. These results support shorter hitches on this machine and do not establish a typical percentage gain.

All sessions saved, executed every generated tick and save handler and finished without a Lua failure row. Two other diagnostics were recorded. MixA2 reported an unhandled intro card click. MixB4 reported an unbound `isOutside` translation. The mixed runs reported zero Project A-Life runtime faults at save.

## Startup and NPCs

* The named test harness exposed a player before its world acquired a name. On 0.35.9.3 this ran two sets of startup callbacks around a Lua environment reload. The test drivers now request a wait for the named world. Median mixed harness spawn time fell from 19.71 to 4.29 seconds. The normal launcher leaves this test-only flag unset. This change does not predict the same speedup for a regular launch.
* In the packaged build's [startup probe](../tests/ProjectALifeStartupProbe.lua), `OnGameStart` led to 917 ms in `Runtime.start`, including 916 ms in `Catalog.load`. The mod reported 197 factions and 2,112 profiles. The bridge now batches successful log rows, remembers missing directories for bundled mod reads and starts tile metadata loading alongside boot callbacks. Mutable storage is separate. Catalog parsing, stock Lua loads and the engine's own data and spawn phases can still delay entry.
* An outpost scan spent 83 of 85 ms in 828 `getBuilding()` calls before the room lookup change. Repeated instrumented scans with the change took 1–3 ms in those calls. The bridge still reads each tile, reusing only room-to-building IDs for a single frame. Other spikes included the first town building list, keepout checks, decisions and the admin queue. No mod tick throttling was added.
* At runtime the VM takes a shorter path for count-only instruction hooks between budget checks. Expiring counts and debugging hooks use the original handler. Loot callbacks check distribution root identities when the globals changed, and nested edits still trigger validation.

In the final [instrumented run](../tests/ProjectALifeHitchProbe.lua), the profiler caught a 186.98 ms interval on gameplay frame 10. Project A-Life accounted for 182.59 ms. The slowest callback was `OnTick ALifeServerBootstrap.lua:52`, and the mod's own timer reported 179 ms in outposts. Later outpost and admin queue samples reached 49 and 43 ms. A separate 58.44 ms frame had stock Lua UI as the biggest contributor. These are individual diagnostic observations with profiling enabled.

## Bandits V2

Tested the installed [Bandits Workshop item](https://steamcommunity.com/sharedfiles/filedetails/?id=3268487204), ID `Bandits2`, branch `42.22`, in its own new solo world. The [probe](../tests/BanditsProbe.lua) exercises the mod's own spawners. Run it only on a disposable world.

* The original bridge found no clans and encountered a missing `Long` API. The bridge now handles sandbox declarations with a trailing equals sign, the file separator, unsigned long conversions and external magazine checks.
* The original data files yielded 36 clans and 307 bandit profiles. Cluster initialization, ordinary zombie updates and the explicit virtual spawn worked.
* The final ten-second capture attributed 0.159 ms/frame to Bandits2 over 3,200 frames and 808 ms to startup and entry. This measures a scene with no physical bandit and cannot establish encounter cost.
* The nearby clan spawn created no actor. `BanditServer.Spawner.Clan` calls `BanditCompatibility.AddZombiesInOutfit`. The current bridge returns an empty fallback list for `addZombiesInOutfit`. The mod then needs a valid, unique persistent outfit ID to bind the actor to its brain. A generic zombie would bypass those requirements. Physical encounters, combat, persistence of live bandits and multiplayer remain unverified. Treat the mod as partially compatible.

## Regression checks

The [attribution test](../tests/mod_profiler.py) loads two identically named scripts belonging to different mods. A 44.344 ms nested callback appeared against BeanCanPlus in the same slow frame. The calling BeanCan callback peaked at 0.281 ms. Both recorded 2,072 gameplay calls. The report excluded world entry and full source paths. Normal launches preserved the last profiled report.

With the raw frame and callback logs disabled, a separate capture ranked all 512 generated mods over 2,822 frames with zero missed timings. Profiling adds overhead, so these runs are excluded from the FPS comparison.

The mixed create/reopen route passed terrain, interaction and NPC checks. Six NPCs kept their IDs, profiles, skins and held items across processes. The marked NPC retained its health and carried item. Four NPCs had one different inventory item compared with the last pre-save sample. Those samples were up to 37 ticks before saving, so exact inventory persistence remains unconfirmed. Both phases had zero Lua failures and zero UI error messages. They also reported missing bindings for `getEmitter`, `getTimeSinceLastStab` and `isFakeDead`.

The Windows form tests, packaged engine guard and dependency checks, all 16 bridge profile checks, 512-ID callback rollback and player queries, and mod storage create/reopen tests passed. The isolated loot test used LootPriorEdit, LootOverlaySeed, LootOverlayReject and LootOverlayRollback in that order. The deliberate malformed overlay was rejected while the earlier edit survived. InstructionBudgetProbe also stopped at the expected budget error.

Private executable SHA-256 `2A470BAF902246186623B0FB5FB27BDAB29A30390DC474A0E141D0D49F4E02A2`.

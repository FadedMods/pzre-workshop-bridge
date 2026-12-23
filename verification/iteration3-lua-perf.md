# Iteration 3 · Lua performance swarm

Build: `dist/PZRE-Workshop-Bridge-Iteration3.exe` (native runtime SHA in probe JSONs: `a96c28f2…`). Fixture runtime was restored after probing.

## Changes (one file per optimizer, no conflicts)

- [lua_inventory.cpp](../native/lua_inventory.cpp): `ReadableScope` sharing in `itemProperty`, `containerProperty`, `listQuery`, `containerHasItems` and the pure helpers (`itemDefinitionType`, `containerItems`, `inventoryMap`, `nativeContainerType`, `floorTile`, `nativeInventoryContainer`, writable-container walk). One inventory getter now shares `VirtualQuery` region checks instead of paying per heap read. Targets the CleanUI `ISInventoryPane` prerender (13.5 ms/frame in Iteration 1).
- [lua_zombies.cpp](../native/lua_zombies.cpp): per-handle snapshot index hint (`lookupZombie`, id-verified, binary-search fallback), `zombieValue` reuses one lookup, scoped heap reads in clothing/attachment getters.
- [lua_host.cpp](../native/lua_host.cpp): `OnZombieUpdate` uses the direct-call path (like `OnTick`) instead of the `invoke` trampoline per zombie × listener. The zombie push stays inside a protected call so a first-handle allocation failure still reaches `finish()` and rolls back.
- [lua_traits.cpp](../native/lua_traits.cpp): scoped trait reads in `knownTraits`, `pushSkillRecipes`, `definitionField`.
- [lua_ui_widgets.hpp](../native/lua_ui_widgets.hpp): `shownAbsolute()` halves ancestor walks in `paint()` (4→2 per element per frame) and `isPointOver`. Equivalence-tested by the agent (20,000 random trees).

## Verification (this session)

- `.\build.ps1 -OutputPath dist\PZRE-Workshop-Bridge-Iteration3.exe` — compiled clean.
- `python tests\mod_profiler.py .work\a56-test <stock lua>` — passed (attribution, nested callback, spike checks).
- `tests\launcher_order.ps1` — passed.
- LuaSweep probes on `.work\a56-test` (12 s, realtime, profiler on): `TraitIter3` 5,096 frames at 424.5 FPS, TraitProbe 0.160 ms/frame (Iteration 2: 0.191–0.223), 652,288 trait checks with 2.0 queries/frame; `InvIter3` and `ZomIter3` (inventory round-trip, zombie update probes) — all zero fail rows, saves completed.

## Still open

- No measurement yet on the tester's real mod list. Re-profile the same save with this build (profiler on for attribution, off for FPS) to confirm the CleanUI gain and read the new **Query ms** column per mod.
- `EveryOneMinute` hitches (BalaclavaSlot 1,111 ms) are mod-side Lua inside the callbacks; bridge dispatch overhead around them is now smaller, but their own scans only get faster through the cheaper bridge APIs above.

## Follow-up (same day): items 2-4 + new horde baseline

- New capture (1,443 frames, 3.100 FPS, bridge 306.742 ms/frame) is a zombie-horde scene, not an A/B of the 6.45 FPS inventory scene: UltimateGeneratorOverhaul 89.042 ms/frame (3.0M OnZombieUpdate calls), Bandits2 80.651 (6.1M calls), ProjectALifeNPCs 64.837 (OnTick). GAMEPLAY API is decisive: Bandits2 pays 48.286 query ms/frame at 2,133.632 queries/frame; A-Life pays 29.797 at 1,223.178. VirtualQuery volume, not dispatch, is now the top bridge cost.
- Item 2: scoped region cache enlarged 16 -> 64 ranges with newest-first scan (native/engine.cpp). Item 3: Texture:pzreBounds() returns width/height/offsetX/offsetY in one call; widget DrawTexture/DrawTextureColor/DrawTextureScaledUniform use it (lua_ui_assets.cpp, lua_ui_widgets.hpp; the elements literal was split to stay under the MSVC string limit). Item 4: profiler GAMEPLAY API now also reports item calls and zombie calls per mod (runtime_performance.hpp, mod_profiler.cpp, counters in lua_inventory.cpp itemProperty and lua_zombies.cpp zombieValue).
- Rebuilt dist/PZRE-Workshop-Bridge-Iteration3.exe; mod_profiler.py and launcher_order.ps1 pass; TraitIter3b 0.155 ms/frame, ZomIter3b recorded 37,864 zombie calls, zero fail rows. Fixture runtime restored.
- Real A/B still pending: replay this horde scene on the new build and compare Bandits2/UGO query ms/frame. If queries stay in the thousands per frame, the next fix is scoping the specific getters those mods call, now identifiable via item/zombie call counts.

## Iteration 4: frame-scoped memory-check cache

Tester horde capture (833 frames, 3.578 FPS): Bandits2 48.286 query ms/frame at 2,133.632 queries/frame and 40,595 zombie reads/frame; A-Life 29.797 at 1,223.178. Per-call scopes could not help because each getter is its own bridge call. The dispatch now holds one ReadableScope for the whole frame (lua_host.cpp worldFrame) and the cache holds 128 regions, newest first (engine.cpp).

Stress A/B on the fixture (8 items x 5 getters x 400 reps = 16,000 item calls/frame, profiler on): new build 450 frames at 37.394 FPS with 2.996 queries/frame and 0.054 query ms/frame; previous build's frame windows ran at p50 1,764 ms (~0.56 FPS, 52 frames in the same harness). The stress is getter-dense by design, so real-world gains will be smaller; the horde scene retest is the deciding measurement.

## Iteration 5/6 tester results + UI base-call skip

Tester (Konich) on the horde scene: 3.578 -> 14.603 FPS with Bandits2 + A-Life (bridge 263.506 -> 56.777 ms/frame; VirtualQuery 119.943 -> 1.970 ms/frame; 6,414 -> 19 queries/frame). Without NPC mods: 13.874 -> 36.112 FPS (VirtualQuery 31.150 -> 1.023 ms/frame). Bandits2 recorded 22M+ zombie reads at 0.005 queries/frame. Trait mods stay at 0.358/0.418 ms/frame (from 59.853/15.973 in Iteration 1).

Remaining bridge time is Lua UI (17.370 with NPCs, 10.415 without) and mod Lua itself (UltimateGeneratorOverhaul 15.505, A-Life 12.492). Stock ISUIElement update/prerender/render are empty functions (verified in stock ISUIElement.lua:1610-1620; ISPanel:prerender is real and untouched), so paint now skips invoking the base versions per element per frame (lua_ui_widgets.hpp callbackOn). Profiler and launcher tests pass.

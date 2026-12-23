# PZ: RE Workshop Bridge

**Windows preview 0.35.10.6** focuses on Lua mod performance: cheaper inventory, zombie and trait getters, faster zombie event dispatch and a larger shared memory-check cache. It still enables Workshop town sprite merging on `1b6561cfb`, `a56fb6516` and `d4f04ee7b`. The Bridge extends the selected installation’s town catalog and preserves existing sprite IDs. See [custom world testing and limits](verification/town-merge-0.35.10.3.md).

This build includes the [Lua profiler](#find-expensive-mods) with per-mod item and zombie call counts, faster [trait checks](verification/trait-lookup-iteration2.md) and [Bandits and A-Life updates](verification/bandits-0.35.10.1.md). See [Iteration 3 performance notes](verification/iteration3-lua-perf.md).

[Download 0.35.10.5 for Windows x64](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.10.5/PZRE-Workshop-Bridge-0.35.10.6.zip) · [Release notes](https://github.com/FadedMods/pzre-workshop-bridge/releases/tag/v0.35.10.6) · [Report a problem](https://github.com/FadedMods/pzre-workshop-bridge/issues)

The launcher runs local and Steam Workshop Build 42 mods on supported PZ: RE builds. English is the default. The Windows ZIP includes offline translation for Russian, Polish, Simplified Chinese, German and Spanish. Java support remains experimental.

The launcher creates a separate `pz-workshop.exe`, leaves `pz.exe` intact and prepares mod assets in a separate cache. It reads game files from your own installation. This project is unaffiliated with The Indie Stone and the PZ: RE authors.

## Install or update

1. Use Windows 10 or 11 x64 with .NET Framework 4.8 and a Steam installation of Project Zomboid Build 42. This preview targets PZ: RE `1b6561cfb`. The launcher checks the fork executable before starting.
2. Close the game and launcher. **Back up your saves**, including the matching `.workshop` files and the `workshop-bridge` folder. Try a fresh solo world first. Keep the same mod selection when reopening it.
3. Extract [PZRE-Workshop-Bridge-0.35.10.3.zip](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.10.3/PZRE-Workshop-Bridge-0.35.10.3.zip) into a new folder. Keep the entire `offline` folder beside `PZRE-Workshop-Bridge.exe`. Run the launcher and choose **Game language**. Extracting just the EXE skips the offline fallback. The GitHub source archives are for developers.
4. Select the fork folder containing `pz.exe`. Choose Workshop subscriptions and local mods. Review the order and dependencies below. **Load mods** saves and prepares the selection, **Launch** also starts the game, and **Restore** clears the selection. The first bake can take several minutes.
5. For the Armor Pk 2.0 setup tested in 0.35.8.0, install the mod separately, select **ArmorPk2** alone with **Replace fork UI** and try a fresh solo save.

### Offline translation

The Bridge uses installed translations first. On PZ: RE 1b6561cfb a local CPU model can also translate missing English labels in native UI and Lua mod tooltips. The ZIP includes all five models. No API key or separate Python installation is needed. Allow about 1.1 GB after extraction. If the worker cannot start, check that the Microsoft Visual C++ x64 runtime is installed.

New text can appear briefly in English while the model works. Translation is automatic and may miss or mistranslate short labels, names, mixed-language text or custom mod interfaces. Text in images and spoken audio are outside the translation system. Please report problems with the selected language, a screenshot, affected mods and **Copy logs** after reviewing the report.


The older profiles for `d4f04ee7b`, `8e26fe268`, `f95f254a1`, `5ac21e1a8`, `deb8f98f7`, `ef4deb575`, `de755460d` and `3813ee58b` remain available. They were not retested for this preview. New fork builds may require an updated bridge.

To uninstall, close the game and keep your backups. Remove the bridge copies of `pz-workshop.exe`, `pz-workshop.exe.stamp`, `PzreWorkshopRuntime.dll` and `PZRE-Workshop-Bridge.exe` from the fork folder. Preserve any settings and mod data you need before removing the bridge's `workshop-bridge` folder.

## Find expensive mods

1. Check **Profile mods** before clicking **Launch**. Profiling is off by default and adds overhead. The command-line equivalent for a prepared installation is `runtime-launch --fork "PATH" --profiler on`.
2. Play through the slowdown. After at least five seconds of gameplay, click **View profile** in the launcher. Reopen the preview for a fresh snapshot. The last profiled session stays in `workshop-bridge/runtime/mod-profile.txt` until the next profiled launch writes a report.
3. The summary ranks mods by **Avg ms**. The bars compare average time with the highest average in the run. Sort by **Peak ms** to find isolated stalls. Open **Full report** for **Longest gameplay frames** and compare the interval with the largest Lua contributor's time on that frame. A mod taking 0.3 ms in a 90 ms frame explains very little of the pause.
4. In **Gameplay**, look for high **ms/frame** for sustained costs. Check **peak/frame**, the number of frames at or above 4 ms and the slowest callback for intermittent spikes. **Startup and world entry** lists script loading and entry callbacks separately. The source line, when present, is the function definition.
5. Confirm a suspect in a disposable world or a copy of the save, keeping the scene and other mods as similar as possible. Disable profiling for the FPS comparison. Use **Copy profile** to share a snapshot with the mod list, location and steps to reproduce. Review filenames and mod IDs before posting. Nothing is uploaded automatically.

The bridge measures time inside instrumented Lua calls, including work they request from the engine. It subtracts nested timed callbacks from the parent. Helpers called directly count toward their caller. Stock scripts and unrecognized sources have separate rows. Engine phases overlap. Native simulation, Java, rendering, collection and waits can also delay frames. The report cannot assign all of that time to individual mods. Gameplay intervals require a supported gameplay hook. A session with no intervals can still show startup work.

**Query ms** is the per-frame time spent in Windows `VirtualQuery` calls from bridge memory checks during a mod's timed callbacks. It is already included in **Avg ms**. **Trait checks** counts all `hasTrait` and `CharacterTraits.get` calls across gameplay. Memory queries can come from inventory, world or other API calls too. The full report gives both the total and per-frame number of queries. Older profiles omit these columns. **Copy profile** always copies the full text.

## Large mod lists in 0.35.9.3

- Lua now collects temporary UI objects separately from the loaded scripts. The bridge does less work on each tick, reuses room scans and speeds up mod membership and texture lookups. It keeps the same graphics settings and calls registered tick listeners every tick.
- The inventory UI can query known poison and read maps. Detection uses item tags, script fields, Lua item overrides and player knowledge. Map history uses the reader's saved data and distinguishes annotated copies. Native-only changes to poison or annotations may be unavailable to Lua.
- Fixed missing player queries for buildings, visibility, inventory refresh, seating, health and death state. Added editable in-memory mod profiles, improved nested module loading and restored missing distribution and item definitions.
- Graphical tests on `a56fb6516` used Project A-Life NPCs 1.5.6 plus 192 generated scripts and a separate 512-script stress test. These are controlled solo workloads. Heavy NPC updates and uneven frame intervals with VSync can still cause stutter. Please include your mod list, scene and VSync setting when reporting a slowdown.

## Dependencies and load order

Press **Ctrl+F** to search by name, ID or source. Press **Esc** in the search field to clear it. **Selected only** hides unchecked mods. Filters leave your selection intact. Auto-sort, Load mods and Launch include checked mods hidden by a filter.

- Select a mod to see which requirements are installed, missing, blocked or built in. Checking a mod selects available requirements, including their own dependencies. The launcher leaves your Steam subscriptions unchanged.
- Uncheck dependent mods before removing a shared requirement. Removing a mod leaves its libraries checked.
- Click **Auto-sort** to put requirements first and apply `loadModBefore` and `loadModAfter` hints where possible. Optional mods stay off. Check the **Order** column and review any conflicting hints before saving. Sorting cannot resolve every conflict or guarantee higher FPS.

## Armor Pk 2.0 on 1b6561cfb

The bridge handles nested clothing locations, custom equipment slots, clothing changes and character appearance calls. In solo play it connects Lua night vision to the game renderer. First-time asset preparation may take several minutes.

In a fresh solo world, Lua created 1,361 Armor Pack items. The Wolf jacket upgrade and GPNVG-18 battery charge survived save and reload. The Fit Room opened with 27 controls. An equipped survivor blocked an upper torso scratch at the same step the unarmored control was injured. Three Armor Pack items appeared in filled world containers.

**Limits.** Night vision toggles but the green image is severely overexposed. A character preview appeared over the test scene. Full outfit coverage, multiplayer, mixed profiles and EFZ Java are unverified on this build. The distant zombie population function changed. This build leaves that function untouched, so script-owned NPCs may disappear at distance. The older A-Life results below apply only to their named game versions.

## Earlier test results

### 0.35.7 on a56fb6516

Tested with Project A-Life 1.5.6 on its own, on a disposable copy of PZ: RE `a56fb6516`, in new worlds near Rosewood that were saved and reopened in a second process. The Workshop files were not modified.

**Fixed in 0.35.7.** These fixes apply to every mod, not only A-Life.

- **Stock objects built as plain tables.** The stock API fallback now also covers objects from stock getters that the bridge builds as plain tables, such as `getGameTime()`, `getClimateManager()`, `getClimateMoon()`, `getWorld()` and `getCell()`. It also covers the bridge's own Lua classes, such as an NPC's inventory and worn items. A missing stock method there used to raise `attempt to call a nil value`.
- **New `GameTime` methods.** `getMinutesPerDay`, `getStartTimeOfDay` and `getTrueMultiplier` read the world's settings. `getNight` reads the engine's night strength. The fork has no stock helicopter event, so `getHelicopterDay` reports it parked and `setHelicopterDay` moves it. In 0.35.6, A-Life's decision loop logged 3 runtime faults on a new world and 28 after reopening it, all from `getMinutesPerDay`. A 4-minute session with every admin action logged 95. In 0.35.7 all three runs logged none.
- **Vehicle keys.** Vehicles get a key ID that is saved with the vehicle, and `createVehicleKey` makes a `Base.CarKey` for it. `haveThisKeyId` searches inventories, NPC inventories and key rings. The same key ID came back on the car and on the saved key after reopening. Before this, every A-Life car arrival failed: pull-ups, drive-bys and ground backup.
- **`setmetatable` keeps errors exact.** It keeps the stock error messages and caller positions.

**Verified working with A-Life on a56fb6516.** A-Life's self-check passed: 781 of 781 options, 197 factions and 2,112 profiles. Natural spawns and town welcomes worked. NPCs moved, talked, were struck and survived saving. A marked NPC came back with the same profile, health and carried item. Dialogue replies and speech bubbles appeared. An NPC boarded, drove and left a car. Through A-Life's own admin actions, these also worked:

- a full raid (8 raiders, the prelude and waves);
- ground backup, car pull-ups and drive-bys;
- base marking and the visit director;
- the reputation, census, picked-over, raid-voice, QA, health and blackbox tools;
- ambient gunfire, ambience and a military convoy.

A-Life's QA dump listed all 56 behaviour modules as enabled, with no errors, recoveries or callback errors and 24 active NPCs.

**Performance.** These fixes cost no measurable frame time. We ran two sessions per build with call tracing off. In the new-world phase the bridge took 15.5–17.2 ms per frame on 0.35.7 and 16.9–17.6 ms on 0.35.6. After reopening it took 8.1–10.1 ms and 7.8–8.1 ms. Both builds ran at about 45–50 FPS with A-Life alone, with 3 to 6 NPCs nearby.

**Still missing on a56fb6516.** These need engine-side work, not Lua fixes.

- **Helicopters.** A-Life's helicopters, Black Hawk, helicopter drops and natural flights are refused. The launcher converts mod vehicles only for the older `ef4deb575` build. Raids and backup fall back to ground arrivals.
- **Sound.** Mod and UI sounds are silent on the December builds (`8e26fe268`, `d4f04ee7b`, `a56fb6516`), including A-Life's radio, raid voices and helicopter sounds. The bridge's sound binding exists only for older builds.
- **Custom animations.** A-Life's custom animation sets are not converted for these builds. NPCs use the engine's own movement animations, and many A-Life pose and reaction calls get the fallback's default.
- **NPC looting.** NPCs cannot yet take world items into their inventories.
- **Car variety.** A-Life cannot list vehicle scripts, so it uses its built-in car profiles.
- **Untested.** Combat beyond a scripted strike (no shots were fired during the test), companions, captives, outposts, radio, phones and the ending were not reached.
- **Hitches.** A-Life's outpost and population scans paused the game for up to 5.7 s and 2.0 s on this build.

**Workshop Lua** went from three failures in 0.35.4.2 to zero in 0.35.5.3 with the same 46 active mods and one standalone script. Burunduk's procedural loot changes now preserve earlier edits. The bridge repairs one affected revision of a ZevonMedievalArmory script in memory. Workshop files stay untouched.

**Inventory and equipment** gained recursive searches and counts, worn-item checks, item metadata and charge handling. A half-charged battery kept its ID and remaining uses after saving and reopening a world. Tests also covered ArmorPK battery insertion and ejection, PaddedArmor material checks and cancellation, and BlanketsFade cancellation.

**Project A-Life NPCs** now use human idle and movement animations on marked survivors. The bridge projects Lua speech into the game viewport and displays local player speech. In a staged 1920x1080 solo encounter on d4f04ee7b with ProjectALifeNPCs, PZMapGPS and ProximityAutoRead, two survivors walked up, stopped and walked away. The test sent three messages through the mod's Lua chat input. We verified player text and NPC replies in the recording. The mod reported zero faults at save.

**Earlier A-Life tests on 0.35.5.3** covered a combat hit, vehicle entry, a short scripted drive and exit on a new world and again after reopening it. A-Life can recreate an NPC with a different native body ID when loading a save.

**Horse and KalyndraVale** recorded zero Lua failures in the expanded Workshop test. Horse tests covered breeds, growth stages, stamina, accessories, loot and foraging. The controller test used a simulated mount. KalyndraVale tests covered profession and outfit lookups, spell helpers, invalid items and potion cancellation.

The bridge runs an adapted Lua 5.4 runtime and uses Faded Java Loader for Java plugins.

## Limits and test results

- **Keep Deadflow disabled for playable saves.** Its population check fails. Viewpoint 0.1.7 targets 42.22 and needs a missing ZombieBuddy API.
- A separate 61-mod local test still logged four Lua failures involving Faded Feastcraft, Deadflow, the stock options screen and Water Expanded. Four Java failures were recorded separately.
- Autonomous traffic, unscripted NPC encounters, keyboard chat input, seated saves, multiplayer and long-term stability still need testing. Horse spawning, rendering, riding and animal saves remain unverified. KalyndraVale still needs a successful potion use and a complete campaign test.
- Some UI callbacks fail, and some game API calls return fallback values. A successful load does not prove a feature works. Nearby damage events can still be ambiguous during a player attack. Native crafting and character creation remain partial.
- The 0.35.5.4 fullscreen recording averaged 139.12 FPS over 2,089 post-warmup frames on one machine. The slowest sampled window had a 12.94 ms p95 frame time. This short scripted run uses the game test harness. Performance varies with scene, capture, mod selection and hardware.

## Diagnostics

1. Start the game from the bridge. Keep the launcher open while you reproduce the problem.
2. Click **Copy logs** in the upper right. This copies a plain-text report and opens a preview. It includes the launch settings, mod order, Workshop IDs, dependencies and relevant errors. If the game closed early, look for the exit code. If the clipboard is busy, copy the selected text manually.
3. Check the preview for personal details. The bridge filters common paths and credentials, but mods can write their own messages. **Report on GitHub** opens a [blank public issue](https://github.com/FadedMods/pzre-workshop-bridge/issues/new). Paste with **Ctrl+V**, edit as needed and describe what happened, how to reproduce it and whether you started a new world or loaded a save. Nothing is uploaded automatically.

**Open log folder** opens `workshop-bridge\runtime` inside the selected PZ: RE folder. `last-launch.txt` records the latest launch attempt. `loaded.tsv` is a tab-separated text file with one runtime event per line. Look for `fail` and `api-fallback` entries. Java diagnostics are in `legacy\FadedJavaLoader\logs\legacy-java.log`. A Java plugin can initialize even if the fork never calls the Java class it patches. Keep raw logs, profiles and crash dumps private.

Set these environment variables before launching to measure performance.

| Variable | Effect |
| --- | --- |
| `PZRE_WORKSHOP_LUA_API_PROFILE=1` | Every 5 seconds, logs the Lua functions and bridge calls that took the most time, with the module or texture name for `require` and `getTexture`. |
| `PZRE_WORKSHOP_FRAME_TIMING=1` | Writes frame timing per phase to `workshop-bridge\runtime\frame-timing.tsv`. |

## Build from source

The build requires the following tools and local files.

- Visual Studio 2022 Build Tools with the x64 C++ workload, CMake, and a Windows SDK
- A compatible JDK (tested with JDK 25)
- The .NET Framework 4.8 compiler (part of Windows)
- Project Zomboid Build 42 through Steam
- The Faded Java Loader agent JAR, found in the game's `FadedJavaLoader` folder or passed with `-FjlAgentJar`

```powershell
.\build.ps1 -OutputPath .\dist\PZRE-Workshop-Bridge.exe
```

The build finds `projectzomboid.jar` in your Steam libraries, or takes `-StockGameJar`. For command-line options, run the launcher with `--help`.

Run `.\tests\launcher_order.ps1` to check dependency selection, sorting and compatibility reports. Run `python tests/lua_coverage.py` to check the trace importer and performance reports. Use the Lua boot and world runners only on disposable copies with prepared test profiles. Run one game process at a time.

## Third-party software

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT, in [LICENSE](LICENSE). Third-party components keep their own licenses, listed above.

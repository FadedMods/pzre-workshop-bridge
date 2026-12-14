# PZ: RE Workshop Bridge

[Download 0.35.5.4 for Windows x64](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.5.4/PZRE-Workshop-Bridge-0.35.5.4.zip) · [Release notes](https://github.com/FadedMods/pzre-workshop-bridge/releases/tag/v0.35.5.4) · [Report a problem](https://github.com/FadedMods/pzre-workshop-bridge/issues)

This **preview** runs local and Steam Workshop Build 42 mods on supported PZ: RE builds. Version **0.35.5.4** fixes sliding Project A-Life survivors and missing on-screen dialogue. It keeps dependency selection, Auto-sort and the previous Lua fixes. Compatibility varies by mod and feature. Java support remains experimental.

The launcher creates a separate `pz-workshop.exe`, leaves `pz.exe` intact and prepares mod assets in a separate cache. It reads game files from your own installation. This project is unaffiliated with The Indie Stone and the PZ: RE authors.

## Install or update

1. Use Windows 10 or 11 x64 with .NET Framework 4.8 and a Steam installation of Project Zomboid Build 42. We tested this preview on PZ: RE `d4f04ee7b` with the 42.23.0 catalog. The launcher checks the fork executable before starting.
2. Close the game and launcher. **Back up your saves**, including the matching `.workshop` files and the `workshop-bridge` folder. Try a fresh solo world first. Keep the same mod selection when reopening it.
3. Extract [PZRE-Workshop-Bridge-0.35.5.4.zip](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.5.4/PZRE-Workshop-Bridge-0.35.5.4.zip) and run `PZRE-Workshop-Bridge.exe`. To update, replace the previous launcher with the extracted executable. The source archives on GitHub are for developers.
4. Select the fork folder containing `pz.exe`. Choose Workshop subscriptions and local mods. Review the order and dependencies below. **Load mods** saves and prepares the selection, **Launch** also starts the game, and **Restore** clears the selection. The first bake can take several minutes.
5. Use the fork UI for the A-Life tests below. For mods supplying a replacement interface, try **Replace fork UI**.

The older profiles for `8e26fe268`, `f95f254a1`, `5ac21e1a8`, `deb8f98f7`, `ef4deb575`, `de755460d` and `3813ee58b` remain available. They were not retested for this preview. New fork builds may require an updated bridge.

To uninstall, close the game and keep your backups. Remove the bridge copies of `pz-workshop.exe`, `pz-workshop.exe.stamp`, `PzreWorkshopRuntime.dll` and `PZRE-Workshop-Bridge.exe` from the fork folder. Preserve any settings and mod data you need before removing the bridge's `workshop-bridge` folder.

## Dependencies and load order

- Select a mod to see which requirements are installed, missing, blocked or built in. Checking a mod selects available requirements, including their own dependencies. The launcher leaves your Steam subscriptions unchanged.
- Uncheck dependent mods before removing a shared requirement. Removing a mod leaves its libraries checked.
- Click **Auto-sort** to put requirements first and apply `loadModBefore` and `loadModAfter` hints where possible. Optional mods stay off. Check the **Order** column and review any conflicting hints before saving. Sorting cannot resolve every conflict or guarantee higher FPS.

## What works in this preview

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

Check `workshop-bridge\runtime\loaded.tsv` in the fork folder for `fail` and `api-fallback` entries. A Java plugin can initialize even if the fork never calls the Java class it patches.

For a bug report, include the fork build, stock version, mod IDs, dependencies, whether it was a new world or a reload, and the steps that reproduce the issue. Share the relevant error lines with personal paths removed. Keep full traces private.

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

Run `.\tests\launcher_order.ps1` to check dependency selection and sorting. Run `python tests/lua_coverage.py` to check the trace importer and performance reports. Use the Lua boot and world runners only on disposable copies with prepared test profiles. Run one game process at a time.

## Third-party software

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT, in [LICENSE](LICENSE). Third-party components keep their own licenses, listed above.

# PZ: RE Workshop Bridge

[Download 0.35.4 for Windows x64](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.4/PZRE-Workshop-Bridge-0.35.4.zip) · [Release notes](https://github.com/FadedMods/pzre-workshop-bridge/releases/tag/v0.35.4) · [Report a problem](https://github.com/FadedMods/pzre-workshop-bridge/issues)

This **preview** runs local and Steam Workshop Build 42 mods on supported PZ: RE builds. Version 0.35.4 (launcher build `0.35.4.2`) adds support for `d4f04ee7b`, expands Lua compatibility and brings Project A-Life NPCs into solo worlds. Compatibility varies by mod and feature. Java support remains experimental.

The launcher creates a separate `pz-workshop.exe`, leaves `pz.exe` intact and prepares mod assets in a separate cache. It reads game files from your own installation. This project is unaffiliated with The Indie Stone and the PZ: RE authors.

## Install or update

1. Use Windows 10 or 11 x64 with .NET Framework 4.8 and a Steam installation of Project Zomboid Build 42. This preview was tested with the 42.23.0 catalog. The launcher checks the fork executable before starting.
2. **Back up your saves**, including the matching `.workshop` files and the `workshop-bridge` folder. Try a fresh solo world first. Keep the same mod selection when reopening it.
3. Extract the [release ZIP](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.4/PZRE-Workshop-Bridge-0.35.4.zip) and run `PZRE-Workshop-Bridge.exe`. To update, close the game, replace the previous launcher and run the new one. The source archives on GitHub are for developers.
4. Select the fork folder containing `pz.exe`. Choose Workshop subscriptions and local mods. **Load mods** prepares the selection, **Launch** prepares it and starts the game, and **Restore** clears it. The first bake can take several minutes.
5. Use the fork UI for the A-Life tests below. For mods supplying a replacement interface, try **Replace fork UI**.

This release was tested on `d4f04ee7b`, with separate actor, inventory and movement checks on `8e26fe268`. The older profiles for `f95f254a1`, `5ac21e1a8`, `deb8f98f7`, `ef4deb575`, `de755460d` and `3813ee58b` remain available. They were not retested for this preview. New fork builds may require an updated bridge.

To uninstall, close the game and keep your backups. Remove the bridge copies of `pz-workshop.exe`, `pz-workshop.exe.stamp`, `PzreWorkshopRuntime.dll` and `PZRE-Workshop-Bridge.exe` from the fork folder. Preserve any settings and mod data you need before removing the bridge's `workshop-bridge` folder.

## What works in this preview

**Project A-Life NPCs 1.5.5** was tested with PZMapGPS and ProximityAutoRead. NPCs spawned in solo play. Controlled tests verified dialogue replies, a combat hit, vehicle entry, a short scripted drive and exit on a new world and again after reopening it. The three-mod test reported zero Lua failures in both phases. A-Life can recreate an NPC with a different native body ID when loading a save.

**Horse and KalyndraVale** recorded zero Lua failures in the expanded Workshop test. Horse tests covered breeds, growth stages, stamina, accessories, loot and foraging. The controller test used a simulated mount. KalyndraVale tests covered profession and outfit lookups, spell helpers, invalid items and potion cancellation.

**Shared Lua support** now covers more inventory and item state, equipment slots, timed actions, traits, custom perks and XP, recipe grants, sprite properties, terrain and vehicle queries. This builds on the existing model conversion, UI and event support. The bridge runs an adapted Lua 5.4 runtime and uses Faded Java Loader for Java plugins.

## Limits and test results

- **Keep Deadflow disabled for playable saves.** Its population check fails. Echoes of Humanity also failed Java initialization in the mixed test. Viewpoint 0.1.7 targets 42.22 and needs a missing ZombieBuddy API.
- Autonomous traffic, unscripted NPC encounters, chat input, seated saves, multiplayer and long-term stability still need testing. Horse spawning, rendering, riding and animal saves remain unverified. KalyndraVale still needs a successful potion use and a complete campaign test.
- A repeated 46-mod Workshop selection plus one standalone script fell from **69 Lua failure rows to 3** compared with 0.35.3. Two Burunduk loot table replacements and one ZevonMedievalArmory script failed. A separate 61-mod test still logged four errors involving Faded Feastcraft, Deadflow, the stock options screen and Water Expanded.
- Some UI callbacks fail, and some game API calls return fallback values. A successful load does not prove a feature works. Nearby damage events can still be ambiguous during a player attack. Native crafting and character creation remain partial.
- Large or mixed selections can be slow. With detailed tracing enabled on the test machine, the three-mod A-Life profile averaged about 47 FPS during creation and 57 FPS after reload, compared with 20 and 23 FPS for the ten-mod profile. Those are post-warmup diagnostic samples. The ten-mod selection also had mod errors. Normal gameplay performance will vary.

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

Run `python tests/lua_coverage.py` to check the trace importer and performance reports. Use the Lua boot and world runners only on disposable copies with prepared test profiles. Run one game process at a time.

## Third-party software

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT, in [LICENSE](LICENSE). Third-party components keep their own licenses, listed above.

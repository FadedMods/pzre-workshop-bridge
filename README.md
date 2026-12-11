# PZ: RE Workshop Bridge (preview)

Runs Project Zomboid Build 42 Workshop and local mods on PZ: RE fork builds, without changing the mods. Lua mods are the focus. Java mods are experimental.

This is a preview. Many Lua mods run, some do not yet, and Java mods mostly load without taking effect. The status section below lists what was tested.

Not affiliated with The Indie Stone or the PZ: RE authors. No game or fork files are included: the launcher reads them from your own installs.

## How it works

PZ: RE is a native rewrite of Project Zomboid, so it has no Kahlua Lua engine and no Java game classes for mods to call. The bridge supplies them:

- It writes `pz-workshop.exe` beside your fork's `pz.exe`, with hooks into its runtime library. `pz.exe` itself is never modified.
- It runs each mod's unchanged Lua in an embedded Lua 5.4 that is modified to behave like Kahlua (numbers, `%`, `math.atan2`, `loadstring` and so on), and answers the game API calls the mods make from the fork's own data.
- It bakes the mods' items, recipes and loot with the fork's own baker, into a separate folder.
- It loads Java mods into an embedded JVM through Faded Java Loader. Most Java mods patch Project Zomboid's Java classes, which the fork never runs, so they load but change little.

## Requirements

- Windows 10 or 11, 64-bit.
- A supported PZ: RE build. The launcher checks the SHA-256 of `pz.exe` and refuses other builds.
  - Tested for this release: `8e26fe268`.
  - Older profiles still included, not retested: `f95f254a1`, `5ac21e1a8`, `deb8f98f7`, `ef4deb575`, `de755460d`, `3813ee58b`.
- Project Zomboid Build 42 installed through Steam. The bridge reads stock Lua, translations and the bundled Java runtime from it.
- The mods you want: subscribed on the Steam Workshop, or in your `Zomboid\mods` folder.

## Install and use

1. Download the zip from [Releases](../../releases) and extract it anywhere.
2. Run `PZRE-Workshop-Bridge.exe`. It finds a fork in a `PZRE` folder on any drive, or next to itself. Otherwise click **Browse** and pick the folder that contains `pz.exe`.
3. Tick the mods you want and click **Launch**. The first launch after changing mods takes a few minutes while the bridge bakes their items and recipes.
   - **Load mods** saves the selection without starting the game.
   - **Restore** clears the selection.

Keep backups of saves you care about. A save made with mods expects those mods.

To uninstall, delete these from the fork folder: `pz-workshop.exe`, `PzreWorkshopRuntime.dll`, `PZRE-Workshop-Bridge.exe`, and the `workshop-bridge` and `FadedJavaLoader` folders.

## Status

Tested on fork build `8e26fe268` with a set of 61 Workshop and local mods. Each test created a world, played briefly, saved, and reopened it.

- **Lua:** 45 of the 61 mods ran all their Lua without an error. The other 16 call game features the bridge does not provide yet. A short session does not open every menu or use every action, so "no errors" does not prove every feature of a mod works.
- **Stock Lua:** parts of Project Zomboid's own Lua still fail, including character creation (traits and professions), right-click menus and foraging.
- **Java (experimental):** 29 Faded Java Loader plugins started, 3 failed (Deadflow, Echoes of Humanity, Faded Field Operations) and 4 were skipped as server-only. A plugin that starts usually does nothing visible, for the reason above.
- **Not available on 8e26fe268:** animals (`getCell():getAnimals()` returns an empty list), and `MapObjects` callbacks when chunks load.
- **Performance:** with all 61 mods, a median of 47 FPS on an empty lot and 84 FPS with 96 zombies, uncapped, on the test PC. The fork alone ran about 470 FPS there. Most of the remaining cost is the mods' own Lua.
- **Fork updates:** each new fork build needs a new bridge release.

## Diagnostics

The launcher records each Lua file and Java plugin it loaded, with `ok` or `fail` and the error, in `workshop-bridge\runtime\loaded.tsv` inside the fork folder.

Set these environment variables before launching to measure performance:

| Variable | Effect |
| --- | --- |
| `PZRE_WORKSHOP_LUA_API_PROFILE=1` | Every 5 seconds, logs the Lua functions and bridge calls that took the most time. |
| `PZRE_WORKSHOP_FRAME_TIMING=1` | Writes frame timing per phase to `workshop-bridge\runtime\frame-timing.tsv`. |

## Build from source

You need:

- Visual Studio 2022 Build Tools with the x64 C++ workload, CMake, and a Windows SDK
- A JDK 17 or later
- The .NET Framework 4.8 compiler (part of Windows)
- Project Zomboid Build 42 through Steam
- The Faded Java Loader agent JAR, found in the game's `FadedJavaLoader` folder or passed with `-FjlAgentJar`

```powershell
.\build.ps1 -OutputPath .\dist\PZRE-Workshop-Bridge.exe
```

The build finds `projectzomboid.jar` in your Steam libraries, or takes `-StockGameJar`. Command-line use: run the launcher with `--help`.

## Third-party software

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

MIT, in [LICENSE](LICENSE). Third-party components keep their own licenses, listed above.

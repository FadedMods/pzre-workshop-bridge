# PZ: RE Workshop Bridge

[Workshop Bridge 0.35.10.3 for Windows x64](https://github.com/FadedMods/pzre-workshop-bridge/releases/download/v0.35.10.3/PZRE-Workshop-Bridge-0.35.10.3.zip) includes all five offline language packs and enables Workshop town sprite merging on `d4f04ee7b`, `a56fb6516` and `1b6561cfb`. If using a custom world, finish baking first, select the generated game folder in the Bridge, then click **Load mods**. Repeat after each rebake. See [custom town tests and limits](verification/town-merge-0.35.10.3.md).

The 0.35.10.1 source preview adds physical Bandits V2 spawning and reduces Project A-Life startup and outpost costs. See [test results and remaining limits](verification/bandits-0.35.10.1.md).

The private 0.35.10.0 build adds a [Lua mod profiler](#find-expensive-mods) and performance changes for large selections. See the [benchmarks and Bandits compatibility notes](verification/mod-profiler-0.35.10.0.md).

[Frame pacing and inventory testing](verification/frame-pacing-0.35.9.3.md) covers the 0.35.9.3 Windows preview, real-time FPS measurements and map history checks across saves.

[Large profile testing](verification/large-profile-0.35.9.2.md) covers the 0.35.9.2 private test build, local player queries, event rollback and scaling up to 512 mod IDs.

[Session 7896 testing](verification/session-7896-0.35.9.1.md) covers the private 0.35.9.1 launcher, Lua compatibility and frame timings with Project A-Life NPCs.

The Windows x64 package installs an **in-process Lua and Java runtime** for PZ: RE. It generates a separate `pz-workshop.exe` and its companion runtime beside the fork. The launcher checks the original executable’s SHA-256 before reusing a cached installation. It recognizes `a56fb6516`, `d4f04ee7b`, `8e26fe268`, `f95f254a1`, `5ac21e1a8`, `deb8f98f7`, `ef4deb575`, `de755460d`, and `3813ee58b`.

**0.35.6 preview** adds PZ: RE `a56fb6516` (pz.exe SHA-256 `c35d3ae0e0bb283645ad4f1c54cd42a531b05625eb443a32eb7c67b3fd48045c`). The launcher patches its launch hooks and the native runtime reads the `a56` data and code addresses for the December layout family. The installed copy at `E:\PZRE\pz_a56fb6516` passed headless startup and a graphical create/reopen pair with the nine selected local mods, including terrain, grid, room, vehicle, container, tile-object, save, inventory, timed-action, event and replacement-UI probes. Deadflow still fails its own population check and Echoes of Humanity still fails Java initialization, matching d4.

**0.35.5 preview (build 0.35.5.3)** adds automatic dependency selection, a dependency line and one-click load ordering for local and Steam mods. On d4f04ee7b the [three remaining Workshop Lua failures](verification/lua-failures-0.35.5.csv) passed on the same 46 active mods plus one additional Lua file. This tests startup and selected actions. Horse riding, native animal persistence and a full Kalyndra campaign remain unverified. [Release notes](docs/0.35.5-preview.txt) · [Coverage and limits](docs/lua-coverage.md) · [Performance results](verification/lua-performance-0.35.5.md) · [Per-run data](verification/lua-performance-0.35.5.csv)

**Project A-Life NPCs 1.5.5** works best in the tested solo selection with `ProjectALifeNPCs`, `PZMapGPS` and `ProximityAutoRead`. Use the fork UI, start a new world and keep backups. The [earlier persistence test](verification/d4f04ee7b-0.35.1.json) followed five characters through three reloads. The [interaction test](verification/d4f04ee7b-0.35.5.3.json) arranges a conversation, a strike and a short vehicle trip with a naturally spawned, non-hostile actor. Autonomous traffic, unscripted encounters, player chat input, seated saves and multiplayer still need separate tests.

**Keep Deadflow disabled for playable saves.** Its Java population system fails the mod's own startup check. A-Life interaction results in mixed selections apply only to the actions observed. Other mods in the same selection can fail.

**Viewpoint 3D (Workshop ID `3809306528`)** now runs in full 3D First-Person (`O`) and Third-Person (`Shift+O`) on PZ:RE `a56fb6516` and `1b6561cfb` with textured rooms, furniture, lighting, volumetric clouds, 360° mouse-look, WASD movement, interactive Settings (`Delete`), and Vulkan scene compositing so PZ:RE's native HUD, inventory, and looting panels render cleanly on top of the 3D view. See [docs/VIEWPOINT.md](docs/VIEWPOINT.md) for setup instructions, known limits, and the Option 2 roadmap for Viewpoint's own 3D inventory UI. Native animal support remains incomplete on d4.

## Install and launch

1. Run `dist/PZRE-Workshop-Bridge.exe` and select the fork folder that contains `pz.exe`. The Windows launcher needs .NET Framework 4.8.
2. Check a mod to select its installed requirements too. **Dependencies** shows what is checked, available, missing, blocked or built in. Uncheck dependent mods first to remove a requirement. Libraries stay selected until you uncheck them. **Local mods** includes local installs and Workshop drafts. **Refresh** rescans the packages.
3. Click **Auto-sort** to order checked mods by requirements and optional load-before and load-after rules. Check the **Order** column. The sorter preserves the existing order among mods ready to load together. It leaves optional mods unchecked and reports conflicting rules. Review the result before changing an existing save's load order.
4. Click **Launch** to save the selection and start the game. **Load mods** saves it without starting the game. **Restore** clears it.

Press **Ctrl+F** to search by name, ID or source. Press **Esc** in the search field to clear it. **Selected only** hides unchecked mods. Filters leave your selection intact. Auto-sort, Load mods and Launch include checked mods hidden by a filter.

On `d4f04ee7b`, `8e26fe268`, `f95f254a1`, `5ac21e1a8` and `deb8f98f7`, select **Replace fork UI** for mods that supply their own interface. A Lua panel can claim the screen with `UIManager.setSceneReplacement(panel, true)`. The bridge also recognizes legacy HUDs that hide or move the stock moodle widget while drawing their own. The fork's native UI drawing and input pause while the replacement is visible. Ordinary popups render over the fork HUD, which returns when the replacement gives up control.

**Language** at the top of the window sets the language of the launcher, the game and mods: English, Russian, Polish, Simplified Chinese, German or Spanish. Text without a translation stays in English, and so do logs. The launcher text is in `assets/bridge-ui.tsv`.

**Older Intel GPU** is an experimental option for cards such as Intel UHD Graphics G1, where the game stops at startup because `shaderInt64` or `VK_EXT_extended_dynamic_state3` is missing. It does nothing on cards that have both. If the game still crashes, select **Safe Vulkan** too.

The scanner discovers Steam Workshop app `108600` across configured libraries and layers the eligible Build 42 folder over `common`. The stock build field defaults to `42.23.0`. Each launcher start passes a copy of the prepared profile to both Lua and Java. The bundled FJL 0.6.19 and ZombieBuddy adapter were tested together on Windows x64 Java 25. The launcher can use the Steam game’s `jre64`. The fork writes startup results to `workshop-bridge/runtime/loaded.tsv` and Java diagnostics to `workshop-bridge/runtime/legacy/FadedJavaLoader/logs/legacy-java.log`. [The Indie Stone’s Build 42 mod layout](https://projectzomboid.com/blog/news/2024/08/tidy-up-time/)

The launcher satisfies `FadedJavaLoaderBridge` dependencies for selected mods that carry FJL archives. Lua can query the embedded loader’s availability, version, and plugin manifest and call registered Java exports through `FadedJavaLoaderBridge`. The original helper mod remains available as a separate, explicit selection.

With **KJ Character Studio** selected, open **Characters → New or Edit → Appearance** in the fork. Choose **Open KJ outfits** and select the original `saved_outfits.txt`. Use the arrows to select a preset, then **Apply outfit** to update the current character. The fork’s **Save** persists the resulting character.

## Find expensive mods

1. Check **Profile mods** before clicking **Launch**. Profiling is off by default and adds overhead. The command-line equivalent for a prepared installation is `runtime-launch --fork "PATH" --profiler on`.
2. Play through the slowdown. After at least five seconds of gameplay, click **View profile** in the launcher. Reopen the preview for a fresh snapshot. The last profiled session stays in `workshop-bridge/runtime/mod-profile.txt` until the next profiled launch writes a report.
3. The summary ranks mods by **Avg ms**. The bars compare average time with the highest average in the run. Sort by **Peak ms** to find isolated stalls. Open **Full report** for **Longest gameplay frames** and compare the interval with the largest Lua contributor's time on that frame. A mod taking 0.3 ms in a 90 ms frame explains very little of the pause.
4. In **Gameplay**, look for high **ms/frame** for sustained costs. Check **peak/frame**, the number of frames at or above 4 ms and the slowest callback for intermittent spikes. **Startup and world entry** lists script loading and entry callbacks separately. The source line, when present, is the function definition.
5. Confirm a suspect in a disposable world or a copy of the save, keeping the scene and other mods as similar as possible. Disable profiling for the FPS comparison. Use **Copy profile** to share a snapshot with the mod list, location and steps to reproduce. Review filenames and mod IDs before posting. Nothing is uploaded automatically.

The bridge measures time inside instrumented Lua calls, including work they request from the engine. It subtracts nested timed callbacks from the parent. Helpers called directly count toward their caller. Stock scripts and unrecognized sources have separate rows. Engine phases overlap. Native simulation, Java, rendering, collection and waits can also delay frames. The report cannot assign all of that time to individual mods. Gameplay intervals require a supported gameplay hook. A session with no intervals can still show startup work.

**Query ms** is the per-frame time spent in Windows `VirtualQuery` calls from bridge memory checks during a mod's timed callbacks. It is already included in **Avg ms**. **Trait checks** counts all `hasTrait` and `CharacterTraits.get` calls across gameplay. **Item calls** and **Zombie calls** count item and zombie property reads per mod, so a callback that hammers one getter stands out. Memory queries can come from inventory, world or other API calls too. The full report gives both the total and per-frame number of queries. Older profiles omit these columns. **Copy profile** always copies the full text.

## Report a mod compatibility problem

1. Start the game from the bridge. Keep the launcher open while you reproduce the problem. If the game exits early, leave the launcher on that installation.
2. Click **Copy logs** in the upper right. This copies a plain-text report and opens a preview. You can do this even if the game never finished starting.
3. Check the preview for personal information. The bridge filters common paths and credentials, but mods can write their own messages. **Report on GitHub** opens a [blank public issue](https://github.com/FadedMods/pzre-workshop-bridge/issues/new). Paste with **Ctrl+V**, edit as needed and describe what you expected, what happened, and how to reproduce it. Say whether you started a new world or loaded a save. Nothing is sent automatically.

The report includes launch settings, the ordered mod IDs and Workshop IDs, dependencies, and a short selection of errors. Run **Copy logs** again after a gameplay problem to pick up later errors. If the clipboard is busy, copy the selected preview text manually.

**Open log folder** opens `workshop-bridge\runtime` inside the selected PZ: RE folder. `last-launch.txt` keeps the most recent launcher attempt, including the exit code if the launcher observed it. `loaded.tsv` is a tab-separated text file with one runtime event per line. Java logs are under `legacy\FadedJavaLoader\logs`. Raw files can contain personal paths. Keep full logs, profiles and crash dumps private.

## PZ: RE `5ac21e1a8`

Bridge 0.34.37 ran the original CSR and ClearView together on a disposable copy using the installed `42.23.0-RC2` stock API revision. Both HUDs drew in the same frame. The stock radial menu responded to a click, and ClearView delivered a local Say message with an overhead bubble and a Radio message on channel 88000. [Combined test](verification/5ac21e1a8-plugin-ui-v03437.json) · [Speech bubble](verification/5ac21e1a8-chat-bubble-v03437.png) · [Radio transcript](verification/5ac21e1a8-radio-transcript-v03437.png)

The original CSR Apartments plugin denied an outsider's native pickup and allowed it after membership. Concealment made an actively pursuing zombie drop its target and the zombie reacquired the player after release. Nearby counted both live zombies. The shared Handcraft API processed a stock recipe through the native queue. Hybrid still fails its required `IsoGameCharacter.canRagdoll()` preflight. Its ragdoll lifecycle and stock vehicle packet hooks need engine bindings. The game tests covered standalone play and filled the chat entry through its stock setter before clicking the original Send controls.

## PZ: RE `deb8f98f7`

Bridge 0.34.35 supports the stock per-player widget API used by CSR's moodle fallback and other Build 42 UI packages. The bridge draws a player-scoped widget when that player is present. A disposable test verified that a widget assigned to the absent second player produced no drawing or hit target, then switched it to the active player and verified that it could replace and restore the fork HUD. [Player-scoped HUD verification](verification/deb8-workshop-launch-v03435.json)

Bridge 0.34.34 loads the installed Build 42 `PZAPI.ModOptions` library before mod scripts run. The bridge stores Lua preferences under the fork's `workshop-bridge/runtime/lua-cache` folder and restores saved values after mods register their options. The standalone test used the unchanged settings modules from Common Sense Reborn and ClearView UI and verified that both recovered saved values after restarting. Zombie Age and FJL Water Expanded also passed a disposable in-game launch. The original CSR and ClearView interfaces still need a full in-game pass. [Settings and launch verification](verification/deb8-workshop-launch-v03434.json)

Bridge 0.34.33 keeps the native HUD visible under ordinary popups. The disposable test also restored the fork HUD with the popup still open after a replacement panel closed. Lua and Java now read the fork's live nutrition and thermoregulation, including all 17 body regions. A test panel drew those readings, and nutrition changes survived save and reopen. [HUD and character verification](verification/deb8-workshop-launch-v03433.json)

Bridge 0.34.32 connects the legacy moodle and character-stat APIs to the fork's live player state. Lua HUD mods can draw from zero-size widgets without intercepting mouse input, and can move or hide the shared `MoodlesUI` widget. In the disposable test, Lua changed hunger, Java changed thirst, and both matched the fork's own moodle readings. The replacement HUD suppressed the fork's drawing and input and restored both when it closed. The original Common Sense Reborn and ClearView UI packages still need end-to-end testing. [HUD and launch verification](verification/deb8-workshop-launch-v03432.json)

Bridge 0.34.31 connects the stock skills list to the fork's XP curves and exposes live body damage and treatments to Lua and Java. In the disposable game, the stock skills tab rendered 35 progress bars and the health tab changed its bandage sprite when treatment changed. XP, the Lua bandage, and the Java splint survived save and reopen. The stock health detail list and equipment sidebar still need additional bindings. [Character UI and treatment verification](verification/deb8-workshop-launch-v03431.json)

Bridge 0.34.30 composites the live world view behind replacement panels in both play and debug modes. The shared `ISUI3DModel` API renders the active character in stock Lua panels and supports independent rotation. Full-window captures verified both portraits and the world view while the fork UI was suppressed. [UI replacement and portrait verification](verification/deb8-workshop-launch-v03430.json)

Bridge 0.34.29 connects the stock Lua speed buttons to the fork's actual simulation speed, with pause and resume restoring the previous speed. Inventory sorting matches the installed vanilla Lua runtime when entries tie. Stock loot scripts can read live vehicle seat occupancy. The full stock loot window still needs the vehicle interaction lookup. [UI, inventory, and launch verification](verification/deb8-workshop-launch-v03429.json)

Bridge 0.34.28 verified the shared UI takeover during gameplay and on the title and pause screens. The disposable tests clicked stock Lua buttons and restored the fork's drawing and input when those panels closed. Lua also read live character traits and skill levels and awarded XP that persisted after reopening. [UI takeover, character traits, and launch verification](verification/deb8-workshop-launch-v03428.json)

Bridge 0.34.27 loads the original Build 42 controller UI setup and connects stock vehicle calls to the fork's vehicle parts, storage, and access rules. In the disposable game, Lua found the spawned car and recovered the same hammer from its front-seat storage after reopening. [Controller, vehicle, and launch verification](verification/deb8-workshop-launch-v03427.json)

Bridge 0.34.26 connects stock loot controls to the fork's shelves and secondary freezer compartments. The stock Take All filter and mods that call the legacy unwanted-item API share the player's saved preferences. The disposable game reopened the same freezer item and preferences. [Loot controls and launch verification](verification/deb8-workshop-launch-v03426.json)

Bridge 0.34.25 lets stock inventory widgets detect changes through the fork's container revision counter. Stock loot calls enumerate corpses and open their actual native inventories. In the disposable game, the same corpse and its added item were present after reopening. [Corpse inventory and launch verification](verification/deb8-workshop-launch-v03425.json)

Bridge 0.34.24 connects the stock loot pane's floor view to live dropped items. The Lua view filters item categories and can be cleared without moving or deleting items. In a fresh world and after reopening, the stock reach call accepted an open neighbor and rejected a closed door through the fork's collision routine. [Inventory UI and launch verification](verification/deb8-workshop-launch-v03424.json)

Bridge 0.34.23 adds the shared UI takeover path. A stock Lua panel rendered and accepted button clicks in a disposable world with Zombie Age and Water Expanded selected. The native UI draw and event feed stopped during takeover and resumed when the test closed the panel. The same panel worked as an overlay with takeover disabled. Full HUD and inventory coverage for Common Sense Reborn and Clear View still needs verification in their original packages. [UI and launch verification](verification/deb8-workshop-launch-v03423.json)

Bridge 0.34.22 connects Lua and Java item creation, transfers, container capacity, and item condition to the native inventory. In the disposable game, both languages edited the same items and the native save kept the changed shelf capacity, tool conditions, and Water Expanded container. The Java item factory also resolved stock definitions before world entry. [Inventory and launch verification](verification/deb8-workshop-launch-v03422.json)

Bridge 0.34.21 adds shared zombie state, crawler controls, attachment reads, and Lua variable slots. Zombie Age’s original callback applied its baby outfit in a fresh world and again after reopening it. Native draw data confirmed the Workshop mesh and crawler state. The child outfit passed in a separate run, and Water Expanded’s FJL plugin reached `GAME_READY` throughout. [Zombie API and launch verification](verification/deb8-workshop-launch-v03421.json)

Bridge 0.34.20 publishes the active native player and cell to Java before the FJL world callbacks. Java and Lua now read the same streamed squares, rooms, sprite stacks, actors, and inventories. A diagnostic compiled against vanilla Build 42.22.2 matched the native drops and shelving inventory in a fresh world and after reopening. Water Expanded’s original FJL callback ran in both launches. [Java world and launch verification](verification/deb8-workshop-launch-v03420.json)

Bridge 0.34.19 connects Lua’s cell, square, chunk, room, building, sprite, and inventory queries to the fork’s streamed world. Water Expanded’s original Lua recognized a placed collector and resolved an indoor building via these calls. The native diagnostics matched the sprite and loot counts, and the saved item IDs and collector contents matched after reopening. [World query and launch verification](verification/deb8-workshop-launch-v03419.json)

Bridge 0.34.18 connects legacy Lua item and body visual calls to the native wardrobe builder. In a fresh world and after reopening the save, a diagnostic added Zombie Age’s baby mesh, added a modeled hat through `getBodyVisuals()`, and restored the original outfit. Water Expanded’s collector changes survived the same save and reload. Zombie Age’s own callback still stops at `IsoZombie:isSkeleton()`. [Wardrobe and launch verification](verification/deb8-workshop-launch-v03418.json)

Bridge 0.34.17 connects Lua’s `HumanVisual` skin methods and `IsoZombie:resetModelNextFrame()` to the native zombie renderer. A Lua test changed a live zombie’s skin and restored it in a fresh world and after reopening the save. The renderer kept the same nine other model parts in each test. Both selected mods loaded, and Water Expanded’s collectors kept their water on reload. Zombie Age’s original callback still stops at `IsoZombie:isSkeleton()`. [Renderer and launch verification](verification/deb8-workshop-launch-v03417.json)

Bridge 0.34.16 builds clothing that uses mod-defined body locations. The launcher baked 401 Zombie Age clothing entries and its baby mesh, then the game read all seven authored clothing slots. A live named-outfit test reached Zombie Age’s appearance callback, which stopped at `IsoZombie:isSkeleton()`. Water Expanded’s collector changes carried through a new save and reload. Startup reporting retained both selected mods while another process held the report open for reading. [Wardrobe and launch verification](verification/deb8-workshop-launch-v03416.json)

Bridge 0.34.15 connects Lua’s `ScriptManager:getGameEntityScript()` to the fork’s fluid definitions. Water Expanded’s original script updated all six collector definitions. Two placed collectors held 250 L and 750 L at the default 250% setting and kept their contents after reopening. At 175% they held 175 L and 525 L. Reopening that save at 250% restored the higher limits and preserved its water. [Collector and launch verification](verification/deb8-workshop-launch-v03415.json)

Bridge 0.34.14 adds Workshop town asset baking on this build. In a fresh world and after reopening it, Lua looked up Water Expanded’s cistern and tank in the native sprite catalog and read the tank’s authored properties. The engine loaded the rebuilt wardrobe, and Java read all 249 stock outfits. The test found the missing API for capacity overrides and the baker’s omission of Zombie Age’s custom body meshes. [Asset and launch verification](verification/deb8-workshop-launch-v03414.json)

Bridge 0.34.13 loaded Steam Workshop’s Zombie Age and the original Water Expanded FJL plugin on a disposable graphical launch. The fresh world ran for 482 frames and the reopened world ran for 422. In both runs, Water Expanded reached `GAME_READY` and matched a fixture to a collector through its original Java callback. Zombie Age received live `OnZombieUpdate` callbacks. The offline inventory found 13 original FJL JARs that need additional Mixin targets. [Launch verification](verification/deb8-workshop-launch-v03413.json)

Bridge 0.34.11 first added the startup profile for the pinned build. That release started Lua and Java from the native loot read after the engine loaded item definitions. Its offline migration kept all four selected mods, rebuilt their item registry and icon atlas, and checked 222 native sandbox settings. [Offline checks](.work/deb8f98f7-port/offline-verification.json) · [Installed profile receipt](.work/deb8f98f7-port/installed-verification.json)

## PZ: RE `ef4deb575`

Bridge 0.34.2 adds a SHA-256-pinned launch profile for `ef4deb575`. It remaps native item startup, world ticks, squares, zombie rows, inventory and save slots. The graphical Common Sense Reborn fixture verified nearby zombies and restored the broken hammer and saved Quick Sit preference on reload. [Hook map and decompilation archive](docs/ef4deb575-decompilation.md) · [Inventory reload log](verification/ef4deb575-inventory-reopen-graphical.log)

The combined Faded Performance Evolution 0.3.6 and Echoes of Humanity 0.25.1 test attempted both mods’ Java exports inside the native fork. FPE’s 3D command reaches its dependency on stock `IsoPlayer`. Echoes requires the stock `IsoGameCharacter` mixin target before its encounter runtime can register. [Combined test log](verification/ef4deb575-fpe-echoes-v0342-create.log)

The 61-mod profile ran 899 graphical frames in the new world and 464 after reopening. It verified ground items, `getObjects()`, town containers, vehicle state, global objects, and XP and level persistence. The reopened run recorded 290 distinct Lua failures across 38 mods, and 10 of 28 FJL plugins started. [61-mod report](verification/ef4deb575-playable-61-v0342.json)

Bridge 0.34.3 also implements the `FpeSimulation` v1 Lua API on `ef4deb575` and `de755460d`. Each build passed batched neighborhood checks against 320 live zombies before and after a graphical save and reload. [API and test results](docs/ef4deb575-decompilation.md#fpe-simulation-lua-api)

Bridge 0.34.4 binds Java `IsoPlayer` and the local player's `IsoGameCharacter` methods on `ef4deb575`. It also exposes the native camera and streamed town tiles to Java. The stock-compiled probe passed save and reload. FPE 3D and Echoes still require native renderer and survivor integration. [Actor and renderer tests](docs/ef4deb575-decompilation.md#java-actors-and-renderer-input) · [Combined mod result](docs/ef4deb575-decompilation.md#combined-fpe-and-echoes-test)

Bridge 0.34.5 adds the stock Java timed-transfer hook, independent fork survivors with a native draw and save path, and a stock `IsoCell.render()` callback. Their probes passed native save and reload. The original FPE and Echoes packages still stop at additional stock dependencies. [Results](docs/ef4deb575-decompilation.md#transaction-survivor-and-cell-render-verification)

Bridge 0.34.6 adds Lua `ArrayList` and native `ItemContainer` collection queries. Their reload probe passed. The full 61-mod replay cleared all missing `ArrayList` reports and reduced distinct Lua failures from 290 to 285. Ten of 28 Java plugins started. [Full-stack report](verification/ef4deb575-playable-61-v0346.json)

The source-linked Bridge exposes 222 native sandbox settings through Lua and Java on `ef4deb575`. It reads typed mod defaults from `media/sandbox-options.txt`, using the active Build 42 file when both it and `common` define options. `SandboxOptions.toLua()` refreshes the native values when a world opens and publishes Lua option changes for Java readers. [Offline sandbox verification](.work/goal-java-sandbox-bridge-ef4deb575/offline-verification.json)

Lua and Java `ScriptManager` can look up and enumerate craft recipes on `ef4deb575`. The Bridge reads the configured recipe tables during mod startup and switches to the native registry once it loads. Lua mods can clear and replace inputs and outputs during startup. The engine receives those edits through temporary copies of the recipe and entity tables. The offline tests enumerated all 1,157 pinned recipes and verified both table rewrites. [Offline recipe verification](.work/goal-craft-rule-edits-ef4deb575/offline-verification.json)

Lua mods can inspect required perks and levels, append requirements with `addRequiredSkill`, and replace them through `CraftRecipe:Load()`. Time and skill edits reach the native recipe during world callbacks. The isolated fixture verified the requirement field separately from XP, including rollback when a combined time and skill edit runs out of memory. [Offline skill verification](.work/goal-craft-skill-bridge-ef4deb575/offline-verification.json)

Lua recipe input and output lists expose quantities, ranges, item choices, and explicit output mapper patterns. Item choices use the same `Item` objects as `ScriptManager`. The fixture read all 4,041 inputs and 982 outputs in the pinned startup tables and checked the native layouts on synthetic records. [Offline rule verification](.work/goal-craft-rule-readers-ef4deb575/offline-verification.json)

During a standalone world callback, Lua mods can call `recipe:canCraft()` and `recipe:queueCraft()`. Java mods can call `NativeCraftRecipes.canCraft(world, name)` and `NativeCraftRecipes.queueCraft(world, name)` with the local player's world ID. Both use the engine's checks for skills, learning, light, nearby benches, and ingredients. A successful request queues one timed craft. [Offline request verification](.work/goal-craft-requests-ef4deb575/offline-verification.json)

Both APIs also expose `previewInputs`, `maxCrafts`, and `queueCrafts`. The preview returns the current inventory items grouped by recipe input. The maximum comes from the engine's reservation planner, which caps a batch at 99. Batch submission reports the number of timed crafts the engine queued. [Offline selection verification](.work/goal-craft-selection-ef4deb575/offline-verification.json)

Lua mods can read local crafting results with `getScriptManager():getNativeCraftOutcomes(sequence)`. In Java the equivalent is `NativeCraftRecipes.outcomesAfter(world, sequence)`. The history records completion, missing inputs at completion, refusals, and interruptions for native and mod-queued crafts. Begin at sequence zero for each world, then pass the last sequence read. The simulation thread retains the latest 256 results. [Offline outcome verification](.work/goal-craft-outcomes-ef4deb575/offline-verification.json)

Lua `getScriptManager():getNativeCraftOutcomeItems(sequence)` and Java `NativeCraftRecipes.itemsForOutcome(world, sequence)` return the item IDs matched for each input rule and the items created by that craft. Each created item includes the container ID observed at completion. A container ID of zero means no container was found. These records are snapshots of the completed action. [Offline item verification](.work/goal-craft-result-items-ef4deb575/offline-verification.json)

Lua `recipe:queueTrackedCrafts(count)` and Java `NativeCraftRecipes.queueTrackedCrafts(world, name, count)` return a ticket for each accepted timed craft, in queue order. Lua `getScriptManager():getNativeCraftOutcomeForTicket(ticket)` and Java `NativeCraftRecipes.outcomeForTicket(world, ticket)` return its result when available in the current world's history. Use the result's sequence to read its input and output items. [Offline ticket verification](.work/goal-craft-tickets-ef4deb575/offline-verification.json)

## Native world support on `de755460d`

The bridge reads the active player, game clock, loaded grid squares, and simulated zombies from the fork. Vanilla Lua mods can call `getCell():getZombieList()` with zero-based `get(index)` and read each zombie’s position and death state. The list stays stable across frames. Common Sense Reborn uses the returned coordinates to compute its existing nearby count. [Fork knowledge base](docs/fork-knowledge.md)

Lua can read the player’s live inventory and nested bag containers through `getInventory()`. Item handles follow native condition changes and expose ownership, tags, weight, and capacity. Global, player, item, and square ModData reload with the selected native save slot. The bridge calls `OnSave` before native encoding and dispatches `OnPostSave` after the native commit, including saves made when leaving the world.

`IsoGridSquare:getWorldObjects()` reads the live dropped items on each tile. Mods can get the underlying inventory item, find its square, and follow `InventoryItem:getWorldItem()` back to the same floor object.

`IsoGridSquare:getObjects()` uses the fork's live tile stack and includes dropped items. Lua can read sprite names, stock sprite properties, square coordinates, and object ModData. `getCell():getVehicles()` exposes the native vehicle list with IDs, positions, script names, skins, and ModData.

The bridge runs a single-player animal simulation on `de755460d`. It uses the installed Build 42 species and breeds to populate the fork's ranch zones and exposes live actors through `getCell():getAnimals()`, `addAnimal()`, and `IsoAnimal.new()`. The actors walk on the fork's loaded tiles, and their IDs, positions, needs, and ModData reload with the world. The renderer reads installed meshes, breed textures, and animation clips and submits the posed models through the fork's world renderer. The bridge uses the original local assets directly.

Ranches and mod-created animals share the same runtime. Current support covers spawning, identification, movement, basic needs, and the completion step of vanilla petting. Cargo, equipment attachments, breeding, animal transport, and multiplayer replication require additional integration. [Fork animal mappings](docs/fork-knowledge.md#live-animals)

Lua and Java `ScriptManager` calls read the native item definitions at startup. Weight edits reach the live inventory, and Lua distribution callbacks update supported pools before the fork generates loot. Loaded squares expose native room names and building definitions with bounds and room lists. [Startup and room verification](verification/de755460d-startup-rooms.log)

Mods can bind stock `Perks` to live player levels and XP. The fork applies XP awards through its own progression rules and saves them with the character. Lua levels use the vanilla 0–10 range. The stock Lua global-object classes use the bridge's `SGlobalObjects` and `CGlobalObjects` APIs to register systems, find objects on live squares, and exchange commands in single-player worlds. The bridge persists fields declared by the system with the native save slot. [Graphical skill and global-object checks](verification/de755460d-skills-global.log)

## Compatibility on `3813ee58b`

| Payload | Behavior |
| --- | --- |
| Lua libraries | The launcher runs unchanged Lua files from the selected packages. `require` resolves selected modules and libraries from the installed Steam copy. `getText` and `getTextOrNull` read the stock and selected mods' English JSON translations. `getTextManager()` uses stock English 1× font metrics. `getActivatedMods()` includes resolved dependencies. |
| Lua lifecycle | The runtime keeps callbacks alive in the single-player world. It dispatches `OnCreatePlayer`, `OnGameStart`, `OnLoad`, `OnPlayerUpdate`, and `OnTick` from the fork's simulation. `getPlayer()` and `getSpecificPlayer(0)` expose the local player's identity, position and live inventory. `getCell():getGridSquare()` resolves loaded solid-floor squares and their neighbors. Lua can read the game clock, register minute, hour and day callbacks, and declare and trigger mod events through `LuaEventManager` and `triggerEvent`. |
| Vanilla item definitions | Lua `getScriptManager()` and Java `zombie.scripting.ScriptManager.instance` expose `FindItem`, `getItem`, and `getAllItems` during startup. `Item` exposes its vanilla name, module, full type, and weight methods. Both languages edit the same native registry. |
| Lua loot mods | `Items/ProceduralDistributions`, `Items/SuburbsDistributions`, and `Vehicles/VehicleDistributions` expose editable entries and whole-number rolls for existing procedural, direct room, zombie, and named vehicle pools. The bridge supports `items` and `junk` and runs the stock loot callbacks in order. |
| Crafting data | Applying a runtime profile uses the fork's `pzrbak.exe` to bake the selected mod scripts with the installed stock media. The launcher loads changed recipes, build entities, timed actions, fixing, scrapping, and evolved recipes when the baker recognizes their definitions. The generated tables stay in the local fork's `workshop-bridge/runtime/baked` folder. |
| Item assets | The launcher automatically bakes item scripts and their icon atlas with the fork's baker. It adds loose `Item_*.png` icons and preserves the qualified IDs of items that share a short name. Subsequent profiles can reuse the same bake when its input files match. Items with unresolved artwork use the fork's question-mark icon. |
| PZ: RE Java plugins | The companion starts a real JVM in the game process and invokes `pzre.bridge.Mod.onGameBoot()`. JARs declare their class with the `Pzre-Entrypoint` manifest attribute. The Java startup API exposes the same native item weights. It discovers stock PZ's installed `jre64` or accepts `--java-home` for a Windows x64 Java 17+ runtime. |
| FJL | The embedded runtime reads original `META-INF/faded-java-mod.json` manifests and starts their entry points through FJL's plugin API. `FadedJavaLoaderBridge.callJava` calls typed exports from FJL's runtime service, which runs on the fork's simulation thread. Compatible Mixins can participate in `LuaManager.init()` and the native Lua script load. Original Java functions can read Lua tables and return values to the Lua caller. The Java wardrobe binding passes hide-model edits to the native loader. FJL checks Mixin targets in the embedded JVM. [FJL](https://www.nexusmods.com/projectzomboid/mods/462?tab=description) |
| ZombieBuddy | FJL's embedded ZombieBuddy 2.4 compatibility provider reads the original `javaJarFile` and `javaPkgName` metadata. It validates patch targets and applies advice to Java classes the fork calls. This build binds `MainScreenState.renderBackground()` and `TextManager.DrawString` to the native menu renderer. Packages requiring ZombieBuddy 3.x only or unbound game APIs still need more bridge support. [ZombieBuddy modding guide](https://github.com/zed-0xff/ZombieBuddy/blob/master/doc/ModdingGuide.md) |
| KJ Character Studio 0.9.18 | Partial support. The original Workshop Java entry point registers its preview API with the embedded ZombieBuddy provider. The original Lua drag handler and Java rotation method drive the native character preview. The original preset reader imports compatible outfits into the native Appearance tab. The full Studio screen, custom skin tints, and outlines still need their game bindings. |
| Project Viewpoint 0.1.7 | The bridge discovers the Workshop package, reports its Java patch targets, and captures the live camera and nearby streamed tiles. Viewpoint's first-person renderer still needs its game bindings. |
| Item-weight data conversion | Clear **In-process runtime** to use the earlier converter. It recognizes literal weight edits in simple Lua calls or plain `media/scripts` item declarations. **Restore** in this mode restores the baked item table from the local backup. |

The tested **Faded More Variety Loot** package adds zombie loot at its default rate using its original Lua and metadata. Legacy Java compatibility is verified for the **Spongie's Clothing** FJL layering plugin and the upstream **ZBHelloWorld** 2.x JAR. Workshop Java and Lua that call other stock APIs need the corresponding native bindings.

The item binding follows the documented vanilla `ScriptManager` and `Item` names. The Lua and Java APIs enumerate native item definitions and support weight edits. The loot binding exposes native pools in the vanilla tables and passes accepted edits to the fork's own parser. Room routing and vehicle definitions still need their own asset bindings. [The Indie Stone’s ScriptManager](https://projectzomboid.com/modding/zombie/scripting/ScriptManager.html) · [Item](https://projectzomboid.com/modding/zombie/scripting/objects/Item.html) · [ItemPickerJava](https://projectzomboid.com/modding/zombie/inventory/ItemPickerJava.html)

## Build and verify

Release numbers follow [VERSIONING.md](VERSIONING.md).

Run `.\build.ps1` with CMake, Visual Studio 2022 Build Tools for x64 C++, a Windows SDK, a JDK, and the .NET Framework compiler. The build reads the FJL agent from the stock game’s `FadedJavaLoader` folder. Use `-FjlAgentJar` to supply a build-time FJL agent JAR from another location. The Windows EXE packages that runtime, the JNI bridge, and Lua’s license. The Lua source is the Lua 5.4.9 distribution used by the VEIN framework. The EXE uses the player’s installed Java runtime. [Lua license](https://www.lua.org/license.html) · [JNI Invocation API](https://docs.oracle.com/en/java/javase/25/docs/specs/jni/invocation.html)

```powershell
$bridge = '.\dist\PZRE-Workshop-Bridge.exe'
$fork = 'D:\path\to\pzre'
& $bridge runtime-install --fork $fork | Out-Host
New-Item -ItemType Directory -Force '.\.work\java-example' | Out-Null
javac --release 17 -cp "$fork\workshop-bridge\runtime\bridge.jar" -d '.\.work\java-example' '.\examples\RuntimeJava\HammerWeight.java'
jar --create --file '.\.work\HammerWeight.jar' --manifest '.\examples\RuntimeJava\MANIFEST.MF' -C '.\.work\java-example' .
& $bridge runtime-config --fork $fork --local '.\examples' --mods PZRELuaRuntimeExample --java '.\.work\HammerWeight.jar' | Out-Host
& $bridge runtime-launch --fork $fork | Out-Host
```

Run the EXE with `--help` for CLI usage. `runtime-config` accepts repeatable `--lua PATH` and `--java JAR` inputs, along with explicit Steam or Workshop roots. Running it with an empty selection clears the selected mods. On `de755460d`, a profile with the installed stock game also enables ranch animals.

### Package the source-linked `ef4deb575` engine

Pass `-SourceLinkedWorkshop` to `build.ps1` with the rebuilt Workshop executable. Keep its `.build.json` receipt and matching `PzreWorkshopRuntime.dll` beside it. The build checks the executable's digest and the runtime DLL. The default output for this option is `dist/PZRE-Workshop-Bridge-SourceLinked.exe`.

The source-linked package uses the normal `runtime-install` and `runtime-config` commands. It verifies the pinned `ef4deb575` hook layout and installs the rebuilt engine as `pz-workshop.exe`. The package and the standard build can use the same runtime profile. [Source-linked build and verification](docs/engine-rebuild-handoff.md)

In a headless run on an isolated 3813ee58b copy, the Lua mod read the hammer weight as `1.50` and set it to `0.75`. The Java plugin read `0.75` from the same native registry and set it to `0.60`. The game harness spawned a hammer and reported `0.60`. A fresh launch with an empty profile reported `1.50`. The original executable and baked item data matched their pre-test hashes.

In v0.8 a FJL plugin compiled against the vanilla Project Zomboid JAR used `ScriptManager` to find the same hammer that the Lua mod edited. The harness spawned it at the Java-edited weight of `0.29`. A graphical test cleared the stock `PotteryBooks` distribution and confirmed that all ten targeted shelves loaded empty.

The v0.9 graphical batch selected 61 local Playable packages together and reached a simulated world. The fork loaded two crafting tables generated from that selection. Its recipe registry listed `WEX_Surface_ForgeMetalPipe` from Water Expanded, and Lua observed the same player position as the fork through the native world and tick callbacks. A Lua probe called PZ Optimized's original `pzoptimized_status` Java export in the same run. The launch still reported missing gameplay globals and Java patch targets.

The unmodified Faded More Variety Loot package added 125 item and chance pairs to **each** zombie inventory pool. A read-only check of the fork's parsed registry measured the female pool at `52 → 177` and the male pool at `50 → 175`. The archived package and a separate authored revision from the E: drive both ran with their original tuning. Both source scripts and the baked loot file matched their pre-test hashes. The headless zombie spawn command crashed on the original build as well, so the loot test measures the parsed pools.

The Spongie's Clothing Java JAR reduced the wardrobe hide rules from 242 to 181. The native loader accepted that overlay in headless and graphical runs. In the same client run, the unchanged ZBHelloWorld 2.x JAR drew its message through the native menu. The test used the author's package and its original `mod.info`, including the version bounds that select the 2.x JAR. A separate run with FJL's original Startup Log example verified that its Mixin changed the target method's return value. [ZBHelloWorld upstream package](https://github.com/zed-0xff/ZBHelloWorld)

The Java loader writes `workshop-bridge/runtime/legacy/FadedJavaLoader/logs/patch-targets.tsv` under the fork. The report enumerates direct ZombieBuddy patch declarations and checks for Java class resources and method names. Full patch signature validation still runs in the loader.

KJ Character Studio opens its Studio screen through `OptionScreens/CharacterCreationMain` and uses `ISUI/ISPanel`, `ISUI/ISTextEntryBox`, and `ISUI/ISUI3DModel`. The native preview binding covers rotation. The original ZombieBuddy JAR also patches `AnimatedModel.DrawChar` for outlines and `ModelInstanceTextureCreator.init` and `createFullCharacterTexture` for skin tones.

In a graphical test with both original Workshop packages selected, dragging the avatar under **Characters → New** rotated it on screen. The runtime recorded `Original KJ Lua and Java rotated the native avatar preview` and a turn of 1.099185 radians. Both Workshop JARs and the original fork executable matched their recorded SHA-256 hashes. An existing v0.4 launch image upgraded to the v0.5 image.

The v0.5.1 client also ran the unchanged `kjcs.Main.main`. KJ reported `Java 0.9.18 loaded - preview bridge ready (ok)`. The original Lua drag callback and Java method still supplied the angle used by the native draw.

The v0.6 client loaded a two-preset test file through the unchanged `KJCS_Presets.lua`. It applied a preset with a namespaced clothing slot and changed the live name, body, skin swatch, voice pitch, and shirt tint. The normal Save button wrote the character to `characters.txt`, and reopening the character showed the same appearance. A second preset exercised the unsupported-choice message for a custom skin tint.

Viewpoint declares 160 direct patches across 79 Java classes. The current bridge has no matching targets for those patches. The list covers the stock camera, world and sprite renderers, input, and audio. The embedded provider also rejects Viewpoint's bundled LWJGL Vulkan classes. [Project Viewpoint Workshop page](https://steamcommunity.com/sharedfiles/filedetails/?id=3809306528)

The installed RaxBuildMode package reports missing stock modules such as `ISUI/ISPanel`. Spongie's Java layering test covers the baked wardrobe rules. Its custom clothing assets and the stock Lua modules it imports still need separate support.

Run `python tests/native_runtime.py <fork directory>` to reproduce the headless tests for item lookup, editing loot pools, dependency IDs, missing modules, and callback rollback. Add `--stock <stock Project Zomboid 42.22.2 directory>` to compile and run a FJL test plugin against the actual vanilla Java classes. Add `--room-loot` to test live loot on pottery workshop shelves and the `de755460d` room and building lookups. Add `--viewpoint-workshop <Steam Workshop 108600 directory>` to verify Viewpoint's live world feed. With `--stock` and `--viewpoint-workshop` together, the test also runs the unchanged Viewpoint mesher and floor renderer. The test prepares a disposable copy of the fork.

For `de755460d`, run `python tests/native_runtime.py <fork directory> --zombies` to verify the listed world bindings. Add `--common-sense <Common Sense Reborn mod directory>` to run the original HUD scheduler against the same native zombie fixture. The probe checks an empty world, three spawned zombies with two in range across adjacent blocks, their death flags, and removal from the list.

Use `--inventory-save` to test live items, in-game saves, a separate process reload, and an isolated second world. With `--common-sense`, the probe also uses the original mod’s inventory lookup and Quick Sit preference. [Inventory and save verification](verification/de755460d-inventory-save.log)

Use `--dropped-items` to verify live floor lists and dropped-item IDs across a new graphical process. Add `--common-sense <mod directory>` to exercise Common Sense Reborn’s original item-on-square reader in both launches. Use `--playable-mods verification/playable-mods.txt --local-mods <mods directory> --stock <stock directory>` to run that scenario with the full Playable selection and write a per-mod activation and diagnostics report. [Dropped-item verification](verification/de755460d-dropped-items.log)

Add `--tile-objects` and `--vehicles` to check native chunks, sprite stacks, explored town containers, and vehicles across the same save and reopen. The Playable batch runs both probes. Pass `--playable-baseline <earlier report>` to compare Lua nil-access diagnostics for the same ordered mod IDs in both launches. [Native hook verification](verification/de755460d-chunks-containers.log)

Use `--animals --stock <stock directory>` to check a hen's spawn, movement, appearance, and persistent state, then revisit a populated poultry ranch. The Playable batch also checks that ChocoboGo's original Lua recognizes the animal it registered.

Use `--skills --global-objects --stock <stock directory>` to compare live skill reads and XP awards with the fork's own reports and verify that both the skill state and declared global-object fields reload. The Playable report records the result of each exercised mod feature for both launches alongside the Lua and FJL diagnostics.

The `0.16.0.0` Playable run saw all 61 selected IDs in Lua during both graphical launches. The fork ran 599 frames in the new world and 302 frames after reopening, with matching dropped-item IDs and ModData. The report records Lua failures in 42 mods and skips for 19 of the 28 FJL plugins, including server-only plugins in this client test. [61-mod report](verification/de755460d-playable-61.json)

The `0.21.0.0` Playable run confirmed all 61 selected IDs during 746 frames in the new world and 449 frames after reopening. Common Sense Reborn found both bathtub pieces and restored their water amount. Town shelf item IDs and vehicle identity also survived reopening. Reload diagnostics fell from 371 to 326 distinct mod Lua failures, with 41 mods still reporting errors. Nine of the 28 FJL plugins started. [Updated 61-mod report](verification/de755460d-playable-61-v021.json)

The `0.26.0.0` run verified Common Sense Reborn's native trailer lookup, retained the poultry ranch's six animal IDs after reopening, and recognized ChocoboGo's registered species in both launches. The reload recorded 315 distinct Lua failures in 39 selected packages. [61-mod animal and world report](verification/de755460d-playable-61-v026.json)

The `0.29.0.0` run verified the installed hen walk and idle clips and the original ChocoboGo model in the full profile. The subsequent controlled test with 25 animals reduced median native frame work from 1.95 to 1.70 ms and shortened the hen's route from 5.00 to 3.61 tiles. [61-mod save and reopen](verification/de755460d-playable-61-v029.json) · [Animal performance](verification/de755460d-animal-performance.md)

The `0.33.2.0` run confirmed all 61 selected IDs during 971 frames in the new world and 536 frames after reopening. It verified skill XP, saved global objects, and Solar Never Faded's original Power Bank registry in addition to the existing probes. Distinct Lua failures after reopening decreased from 315 to 290 across 38 packages. Nine of the 28 FJL plugins started, and the report lists the remaining diagnostics. [Latest 61-mod report](verification/de755460d-playable-61-v0332.json) · [Stock loot verification](verification/de755460d-loot-aliases.log)

In the 96-zombie performance fixture, v0.33.2 with the 61 mods recorded a 14.45 ms median and a 28.44 ms 95th-percentile frame time. The empty-profile control and earlier bridge measurements are in the same report. [Full-stack performance](verification/de755460d-stack-performance.md)

The Rust probe statically links a Rust item-weight adapter into a temporary companion. Lua `Item` and Java `ScriptManager` calls share that adapter and use the fork's actual item weights. The full startup test verified the changed hammer weight, rollback, and a clean launch after clearing the test profile. Reproduce it with `python tests/rust_item_bridge.py <rustc> <disposable fork under .work> <stock directory> <JDK directory>`. The packaged release continues to use the C++ adapter. [Rust proof source](tests/RustItemWeightBridge.rs) · [Rust verification](verification/de755460d-rust-item-bridge.log)

## Completing Workshop compatibility

`tools/StockCallInventory.py` reads the launcher’s `scan --json` catalog. `--by-contract` groups Lua reference names, exact Java references, and explicit Mixin method selectors by the mods that use them. `--profile` limits the scan to assets in one launch profile. A Lua method name can have multiple receiver types, and a Java definition can exist before its native behavior is wired. Use those reports to identify shared API work and check it in the game against the recovered native routines.

### KJ Character Studio

The original KJ JAR's three ZombieBuddy declarations compiled against the stock Build 42.22.2 Java classes. The preset import now uses the fork's editor and save path for native skin swatches, appearance fields, and baked `Base.*` clothing with RGB tints. Custom skin and beard tints, numeric texture variants, and assets absent from the fork report as unsupported choices.

KJ's Lua entry point hooks `CharacterCreationMain:setVisible` to open the full Studio. Connect the Appearance tab to that lifecycle and expose the active character through `SurvivorDesc` and `HumanVisual` adapters. The Studio needs Lua panel, text entry, texture, and model widgets for its own UI. Its in-game editing and writing of original KJ preset files need their corresponding bindings.

The preview and geometry calls at RVAs `0x1fcc14` and `0x1e9552` provide the native drawing and projection entry points. Custom skin colors need a per-character tint in the texture composition path. Outlines need the preview's model draw pass. A complete test should open the original Studio from Appearance and verify that an edit made there survives a save and reopen.

### Project Viewpoint

Viewpoint's original `BuildPin.supported()` accepted the installed vanilla `projectzomboid.jar`. Its SHA-256 is `3C4A7C5F149D784758C6FB5F8FA85F3A21D572E38BC081400E89035F8120D287`. Against that classpath, the FJL patch compiler reached Viewpoint's add-on trust code and refused the five-argument `ZBSVerifier.verify` overload missing from the embedded provider. Use a compatible ZombieBuddy provider that implements the original signature check. Supply the bundled LWJGL Vulkan module in the renderer's Java environment with the matching stock LWJGL core and OpenGL classes. [ZombieBuddy mod signing](https://github.com/zed-0xff/ZombieBuddy/blob/master/doc/ModSigning.md)

The original `VulkanDevice`, `SharedImage`, and `Crossing` classes transferred an 8×8 image from OpenGL to Vulkan on the RTX 5060 Ti. The Vulkan readback matched all 64 pixels. That test used a separate Vulkan device on the same adapter, so live integration still needs to import the shared image into the fork's Vulkan device and synchronize presentation.

Version 0.7 adds `NativeWorld.captureAfter` for the embedded JVM when Viewpoint is selected. It returns the latest town camera coordinates in world tiles, zoom, and copies of nearby 8×8 chunks from the fork's stream. `Chunk.tiles` decodes local coordinates, signed floor levels, and sprite stacks. `TownSprites` resolves the sprite IDs against the installed town catalog.

In the graphical regression, a Java probe verified that camera movement from (8066.5, 11711.5) to (8180.5, 11690.5) changed the center chunk from (1008, 1463) to (1022, 1461). The probe decoded 64 tile floor records in each center chunk and resolved their original sprite names. The feed samples tile stacks at chunk load time. It needs live actors, changes to loaded tiles, light, weather, and camera controls before it can drive Viewpoint's full scene and gameplay.

The off-screen probe used real stock textures to map the first captured street chunk to `IsoChunk`, `IsoGridSquare`, and `IsoObject`. The original Workshop `WorldMesher` and `FloorBaker` rendered its 73 sprite layers into a floor texture with 16,640 nontransparent pixels. In-game rendering needs these stock-object bindings across the live world and a `SceneData` adapter.

The fork's Vulkan device extension list omits the Win32 external memory and semaphore extensions required for importing the original renderer's shared images. A separate experiment added both extensions at device creation on a disposable copy. PZ: RE exposed the Win32 handle functions on its actual device and completed a 62-frame scenario. The v0.7 installer contains the world feed. The remaining presentation work is to import Viewpoint's image into the fork and synchronize ownership each frame.

`StockPatchCheck` compiles advice using FJL and the nested `META-INF/fjl/zombiebuddy-api.jar`. Its arguments are the stock JAR, original mod JAR, its `mod.info`, mod ID, Java package, and minimum ZombieBuddy version. Run `ViewpointFrameProbe` with the stock JAR and Viewpoint JAR on the classpath, stock `jre64`, and `--enable-native-access=ALL-UNNAMED`. Its argument is the original Viewpoint JAR path.

## Native integration

REA traced the native item loader at RVA `0x3f3bf0` into the loot loader at RVA `0x0b32e0`. The current launch image hooks its loot file read at RVA `0x0b36f3`, after the item registry has been populated. The runtime dispatches the stock Lua callbacks, applies item changes to the registry, and supplies a temporary loot overlay to the original reader when the loot lists change. The fork parses and owns the resulting lists. The client and headless routes both enter this initialization.

The wardrobe readers at RVAs `0x0347a4` and `0x054948` accept an edited wardrobe container through their original ZDF loader. The native menu calls the Java background method at RVA `0x2ebaeb` before closing its window's draw list. Java advice that calls `TextManager.DrawString` uses the same native label commands as the fork's autosave indicator.

The character preview calls the fork's `avatar_frame` at RVA `0x1fcc14`. The caller updates yaw from captured pointer movement at RVA `0x1fcd22`. The bridge uses that input to run `KJCSAvatar:onMouseMove` from the installed Workshop Lua and passes the result of the original `kjcs.Api.setAngle` back to `avatar_frame`.

The Appearance tab calls its native panel at RVA `0x1fc383`. The outfit adapter takes a native character snapshot through `0x1f2460`, serializes with `character_line` at `0x1ef230`, and parses the merged appearance with `character_parse` at `0x1f0230`. The editor reloads the record through `0x1f1ff0`. Its original Save button uses `creator_save` at `0x1f6240`.

The world feed samples `town_frame` at RVA `0x312144` and copies the result of `town_read_chunk` at RVA `0x6ee6a3`. The fork still owns allocation, chunk construction, and rendering. The Java snapshot copies nearby records from a bounded cache.

The native Vulkan device creation call is at RVA `0x33a15a`. The default device extension table starts at `0xb7bd90`.

- REA loader and item layout evidence `ev_35c9890d0a4e9de3ece8b438044fb89d4897a757fdb33ab5c50ef727f0a45728`.
- REA startup caller evidence `ev_7adbfc5b31a182cf2fd1bc350f4ad9b729a691c2469627229416d1422fa60ad0` and call-path evidence `ev_a84a116a706805693ea9405e0c29eb9aa8fd0b4b0fd8946c7c78eddfddc1305c`.
- REA loot parser evidence `ev_1d0825cf68028195f7c17423b5987d728e3957916bb54c7e8d3089a4a7957524` and native corpse loot lookup evidence `ev_38d118983859051c21722c744e6a15fdb965e2a03aba13377f48a22e64523921`.
- REA wardrobe loader evidence `ev_6bf2ea920255020a051e44446a8ac567be94f7f709c7b371919331451d062bc1` and menu label evidence `ev_69ea8baed849b655216a6ffcbd1373e363badc8c1e7e124cfe5d70992785938d`.
- REA town frame call-site evidence `ev_8ba3c8fb0cf7ec2da87db3e44088945c0d349f93f770cc6d51eb963bf483918d`.
- Target executable SHA-256 `261865d222b335459b06de4996a4a4bfbf0259c26c9a5f101f738a1b961e8a2a`.

DeadCode and the installed Project Zomboid JAR established the vanilla contracts for `OnInitWorld`, `ScriptManager`, `ItemPickerJava`, and the Java `BodyLocations` classes. The installed `media/lua/server/Items/SuburbsDistributions.lua` defines the Lua table contract used by the original loot mod. The original Spongie JAR and the FJL 0.6.10 runtime came from the local E: drive projects and mod packages.

For the preview, DeadCode and the stock Project Zomboid bytecode identified the `UI3DModel` and `AnimatedModel` fields and the `setAngle(Vector2)` method used by the original KJ JAR. The E: drive Character Creator project notes document the stock character creation flow and the installed Workshop packages supply the Lua and Java used by the runtime.

The E: drive PZ-F3D camera and combat notes also document the stock renderer ownership taken over by Viewpoint. REA identified the installed PZ: RE image. Native disassembly resolved the preview call and drag state after the REA decompiler timed out.

The project packages companion code and generates the patched launch image from each player's installed fork. Keep the fork's baked `data` directory local.

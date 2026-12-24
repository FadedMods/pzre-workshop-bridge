# Viewpoint 3D on PZ:RE (Workshop Bridge)

This guide documents how **Viewpoint** (Steam Workshop ID `3809306528`) runs on **PZ:RE** through the Workshop Mod Bridge, what works today, how to set it up, and the technical roadmap (**Option 2**) for wiring Viewpoint's own 3D inventory & looting UI.

---

## Current Status (Verified Live on PZ:RE `a56fb6516` and `1b6561cfb`)

### What Works
- **Full 3D First-Person (`O`) and Third-Person (`Shift+O`)** rendering via Viewpoint's OpenGL 4.6 pipeline:
  - All 160/160 ZombieBuddy patch targets weave cleanly (`[Viewpoint] compat: all 160 patch targets and 126 private members found`).
  - Full textured rooms: floors, walls, ceilings, doors, windows, curtains, counters, furniture, appliances, props, grass, trees, sky, volumetric clouds, lighting, shadows, and ambient occlusion.
  - Stock `media/tileGeometry.txt` (217 tilesets / 5,109 tiles) and `media/tileDepthTextureAssignments.txt` (31,709 assignments) are loaded by `TileGeometryManager` / `TileDepthTextureAssignmentManager`, with town atlas pages lazily uploaded from PZ:RE's `data/town/pages.twpg.cbor` via `NativePerspectiveAtlas`.
- **Vulkan Scene Composite (Option 1 — Native PZ:RE UI on Top of 3D)**:
  - Viewpoint's offscreen OpenGL 4.6 frame is composited directly into PZ:RE's Vulkan world color target (`native/viewpoint_vulkan.cpp`) right before `PzreDrawNativeUi` draws PZ:RE's native Vulkan UI.
  - PZ:RE's native **Hotbar, Inventory, Loot, Crafting, Health, Map, and Pause Menu** render cleanly **on top of** the 3D view.
- **Controls & Interactive GUIs**:
  - **360° mouse-look** in First-Person and Third-Person (`StockGameLoopDriver` + `NativeInput`).
  - **WASD** movement in 3D.
  - **Automatic cursor release for PZ:RE native UI**: pressing `I` / `Tab` (Inventory/Loot), `B` (Crafting), `H` (Health), `M` (Map), `Esc` (Pause), or `Left Alt` (manual toggle) releases mouse capture so you can hover, click, drag, and loot in PZ:RE's native panels, then recaptures when closed.
  - **Viewpoint Settings GUI (`Delete`)**: fully interactive (tabs, sliders, checkboxes).
- **Performance (Profiler Off, 1920×1080, RTX 5060 Ti)**:
  - Isometric baseline: **55–60 FPS**
  - Active Viewpoint 3D (Vulkan composite): **38–40 FPS** steady-state
- **Main Menu Branding**:
  - Updated `assets/pzre-re.png` renders the condensed woodcut `: RE` with bottom-quarter blood splatter on the main menu `PROJECT ZOMBOID : RE` logo.

### Known Limitations (Not Working Yet)
- **Audio (FMOD takeover)**: Viewpoint's FMOD takeover completes (`fmodintegration64.dll` + pre-init), but loads **0 banks / 0 events** under the fork's media layout, so in-game audio is currently silent while Viewpoint is active.
- **Viewpoint's own 3D inventory & looting panels**: Not yet wired to PZ:RE's native containers. Use **PZ:RE's native Inventory & Loot UI (`I` / `Tab`)**, which now renders directly on top of the 3D view and releases the cursor automatically.
- **Performance Overlay (`'`)**: Viewpoint toggles its `PerformanceOverlay` mode, but its 2D `TextManager` overlay text is not yet routed into the Vulkan/overlay HUD.
- **First 3D Entry Hitch**: The first time you press `O` in a session, Viewpoint uploads nearby town atlas pages into OpenGL (~4–5 s one-time hitch; subsequent toggles are instant).
- **Build Support**: Vulkan scene compositing and town atlas loading support both **PZ:RE `a56fb6516`** and **PZ:RE `1b6561cfb`** (other builds fall back to the `PzreModDraw` Win32 layered overlay).

---

## How to Run Viewpoint on PZ:RE

1. **Prerequisites**:
   - **PZ:RE** build `a56fb6516` or `1b6561cfb`.
   - **Steam Project Zomboid Build 42** installed (the bridge uses its stock `projectzomboid.jar`, `jre64`, `media/tileGeometry.txt`, and `media/tileDepthTextureAssignments.txt`).
   - **Viewpoint** subscribed on Steam Workshop (`3809306528`) or placed in your local mods folder.
2. **Launch with Workshop Bridge**:
   - Open `PZRE-Workshop-Bridge.exe` and select your PZ:RE `a56fb6516` folder.
   - Check **Viewpoint** in the mod list (leave **Profile mods** unchecked for best FPS).
   - Click **Launch**.
   - Start a **fresh save** (recommended when testing 3D for the first time).
3. **In-Game Controls**:
   - `O` — Toggle 3D First-Person view on/off
   - `Shift + O` — Toggle Third-Person view
   - `W A S D` + Mouse — Move & 360° look
   - `Delete` — Open/close Viewpoint Settings GUI
   - `I` / `Tab` — Open/close PZ:RE native Inventory & Loot (automatically frees cursor)
   - `B` / `H` / `M` — Open/close PZ:RE Crafting / Health / Map (automatically frees cursor)
   - `Left Alt` — Manually toggle free cursor on/off in 3D

---

## Architecture Summary

1. **Stock Skeletons & Geometry (`native/java/zombie/**`)**:
   - Complete stock method signatures for all 160 Viewpoint patch targets.
   - `TileGeometryManager` and `TileDepthTextureAssignmentManager` parse stock `tileGeometry.txt` and `tileDepthTextureAssignments.txt` so Viewpoint's mesher builds true 3D furniture, counters, appliances, and depth-assigned props.
   - `TextureID` lazily uploads PNG pages from `NativePerspectiveAtlas` (`a56` town atlas RVAs in `native/fork_perspective.cpp`).
2. **Per-Frame Stock Game-Loop Driver (`StockGameLoopDriver.java`)**:
   - Driven from `native/engine.cpp` next to `runFjlWorldFrame` in stock order (`KeyboardStateCache.poll` / `MouseStateCache.poll` -> `IsoWorld.update` -> `IngameState.update` -> `IsoCell.render` -> `IngameState.renderframeui` -> `Core.EndFrame`), with per-stage dormancy on failure.
3. **Offscreen GL 4.6 -> Vulkan Scene Composite (`ViewpointRenderBridge.java` + `native/viewpoint_vulkan.cpp`)**:
   - Runs Viewpoint's `SceneDrawer` and ImGui passes in a hidden offscreen OpenGL 4.6 context, reads back the RGBA framebuffer, flips rows into a 3-slot ring-buffered host-visible `VkBuffer`, and copies/blits into PZ:RE's Vulkan world `colorTarget` right before `PzreDrawNativeUi` draws the native HUD and inventory panels.

---

## Option 2 Roadmap: Wiring Viewpoint's Own 3D Inventory & Looting

Currently, inventory & looting in 3D uses **PZ:RE's native Vulkan UI** composited on top of Viewpoint's 3D scene (**Option 1**). Below is the design for **Option 2** — enabling Viewpoint's own world-space 3D container interaction and `Viewpoint_Inventory.lua` / `Viewpoint_Loot.lua` panels directly:

### 1. Container Discovery on `IsoObject` & `IsoGridSquare`
Viewpoint's 3D container picker raycasts into the 3D scene and queries the hit `IsoObject` / `IsoGridSquare` for containers:
- In `native/java/zombie/iso/IsoObject.java`:
  - Wire `getContainer()`, `getContainerCount()`, and `getContainerByIndex(int index)` to query the live PZ:RE town container(s) on the object's square (`IsoGridSquare.getX/Y/Z()`).
  - Reuse the existing native bridge in `native/java_transactions.cpp` (`NativeTransactions.townContainer(world, x, y, z, index)`) and `native/lua_inventory.cpp` so Java `ItemContainer` instances wrap the real PZ:RE native container handle (shelves, fridges, counters, freezers, floor, corpses).
- Ensure `ItemContainer.getItems()`, `getCapacity()`, `getContentsWeight()`, `getType()`, and `getSourceGrid()` delegate to the live native container snapshot using the frame-scoped `ReadableScope` discipline (avoiding per-getter `VirtualQuery` overhead).

### 2. Transfer & Looting Actions (`Viewpoint_Inventory.lua` / `Viewpoint_Loot.lua`)
- Viewpoint's client Lua (`Viewpoint_InvScreen.lua`, `Viewpoint_Inventory.lua`, `Viewpoint_Loot.lua`) hooks `ISInventoryPage` / `ISInventoryPane` and queues `ISInventoryTransferAction` when the player loots or moves items.
- Bridge `ISInventoryTransferAction` and `ItemContainer.DoAddItemBlind` / `Remove` calls through `NativeTransactions` (`PzreNativeItemMove` / native item transfer path) so transfers made through Viewpoint's UI immediately mutate PZ:RE's native inventory and persist across save/reload.
- Route `IsoObjectPicker.ContextPick` / `PickDoor` / `PickWindow` / `PickCorpse` results from Viewpoint's 3D raycast into PZ:RE's interaction/context-menu pipeline so looking at a container or door in 3D highlights and interacts with the exact object under the crosshair.

### 3. 2D HUD & `PerformanceOverlay` (`'`) Routing
- Capture `TextManager.DrawString(...)` and `UIManager.DrawTexture(...)` calls emitted during `IngameState.renderframeui()` and forward them as `ModDraw` commands (or Vulkan UI quads in `drawModUi`) so Viewpoint's `'` performance overlay and reticle/interaction prompts render crisply over the 3D view.

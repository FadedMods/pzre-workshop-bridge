# PZ: RE Native UI Architecture & Replacement Analysis (`1b6561cfb`)

> Reverse-engineered from `pz.exe` (`1b6561cfb`, Stock 42.23.0), `spv/imgui.*`, `data/textures/ui/`, `pzre/`, and `fork-analysis/ef4deb575-*`.

---

## 1. Core UI Engine (`imgui*.odin`)

Despite the internal package name `imgui`, PZ:RE does **not** use C++ Dear ImGui, vanilla Java/Lua `ISUIElement`, or HTML/CEF for its in-game UI. It uses a **100% custom Odin immediate-mode UI framework** built in the RAD/Fleury retained-key box-tree + signal + constraint-layout style.

| Layer | Odin Modules | Key Procedures & Responsibilities |
| :--- | :--- | :--- |
| **Core & Box Tree** | `imgui.odin`, `imgui_box.odin`, `imgui_hash.odin`, `imgui_internal.odin` | `context_init`, `begin`, `end`, `feed_event`, `box_make` — per-frame immediate-mode declaration backed by hashed retained box state. |
| **Layout & Focus** | `imgui_layout.odin`, `imgui_signal.odin`, `imgui_rows.odin` | `layout_enforce_constraints`, `box_ensure_text`, `register_window`, `focus_window_from`, `apply_tab_focus`, `sort_root_layers`, `text_w` — 2-axis (`Axis.X/Y`) constraint layout, z-ordering, hover/click/focus signals. |
| **Widgets & Text** | `imgui_widgets.odin`, `imgui_text.odin`, `imgui_anim.odin`, `imgui_node.odin` | Reusable buttons/sliders/scroll lists, editable text buffers (`edit_insert`, `edit_remove`, `layout_text_lines`), UI animations (`anim`, `anim_tick`, `anim_prune`), vector node/pin graphs (`emit_node_pin_mark`, `emit_node_strokes`). |
| **Docking System** | `imgui_dock.odin` | Split/tab/float docking tree (`Dock_Side` `Center/North/South/East/West`, `dock_tree_init`, `dock_split_panel`, `dock_tab`, `dock_undock`, `dock_load`, `dock_pick_drop`). Editor layout persists to `editor_layout.txt`. |
| **App & Input** | `imgui_app.odin`, `app.odin`, `app_sdl2.odin`, `app_input.odin`, `app_hit.odin` | SDL2 event pump → `app_events_into` → `feed_event` → UI hit-testing consumes clicks/keys before world input. |

### Other Non-Gameplay UI Components
- `pz_web.odin` + `pzre/web/` (`admin.*`, `pulse.*`): Embedded HTTP server for remote server admin & telemetry — not used for in-game UI.
- `spv/microui.entry.{vsmain,fsmain}.spv`: Small legacy/debug shader pair.

---

## 2. GPU Rendering & Typography Pipeline

### Bindless Vulkan Pipelines (`imgui_draw.odin` + `spv/imgui.*`)
All native UI rendering uses bindless Vulkan (`GL_EXT_buffer_reference` + `GL_EXT_nonuniform_qualifier` descriptor arrays `texture2D _5[]`, `sampler _61[]`) across 3 pipeline families (each with linear `target 19` and gamma `target 18` variants):

1. **`quad_pipeline` / `quad_gamma_pipeline`** (`imgui.entry.quad_vs.spv` / `quad_fs.spv`, `topology 0`):
   - Instanced SDF rounded rectangles with corner radius, border thickness, border color, clip rect, and tint/gradient fills.
2. **`main_pipeline` / `main_gamma_pipeline`** (`imgui.entry.vs.spv` / `fs.spv`, `topology 1`):
   - Textured UI sprites (from `data/textures/ui/game_ui.png`) and alpha-mask font glyphs from the FreeType glyph atlas.
3. **`stroke_pipeline` / `stroke_gamma_pipeline`** (`imgui.entry.stroke_vs.spv` / `stroke_fs.spv`, `topology 1`):
   - Anti-aliased vector strokes/lines (`imgui_draw_strokes`, node wires, dividers).

**Submission flow (`imgui_draw.odin`):**
`draw_reset` → `emit_rect` / `emit_quads` / `emit_image` / `emit_glyph` / `push_clip_cmd` → `flatten_draw_list` → `imgui_flush_range` → `imgui_draw_ui` / `imgui_draw_quads` / `imgui_draw_strokes`.

### Typography (`typo.odin`, `typo_cache.odin`, `freetype.odin`)
- FreeType rasterizes `pzre/font/noto_sans/static/NotoSans-Regular.ttf` on demand into a dynamically growing GPU glyph atlas (`load`, `shape`, `grow_atlas`, `mark_dirty_tile`, `glyph_table_init`, `imgui_ensure_font_atlas`).

---

## 3. Game-Level UI Screens (Compiled Odin)

Every screen in PZ:RE is an Odin module that emits `imgui` boxes directly each frame:

| Screen / Subsystem | Odin Module | Key Procedures |
| :--- | :--- | :--- |
| Main Menu / Options / Load | `pz_main.odin` | `frame` |
| New Game / Spawn / Char | `pz_new_world.odin` | Character & spawn setup |
| Sandbox Settings | `pz_sandbox.odin` | `sandbox_load`, `sandbox_options_load`, `sandbox_options_ours`, `sandbox_presets_read` |
| In-Game HUD | `pz_hud.odin` | `hud_lines` |
| Unified Tab Panel (Inv/Loot/Gear/Craft/Creative) | `pz_panel.odin` | `panel_tab_row`, `panel_loot_half`, `panel_doll`, `panel_grid`, `panel_list`, `panel_bag_buttons`, `panel_slot_row`, `panel_temperature` |
| Hotbar & Radial | `pz_hotbar.odin` | `hotbar_window`, `hotbar_radial_fill`, `hotbar_refresh`, `hotbar_attach_plan`, `hotbar_detach_plan` |
| Moodles | `pz_moodles_ui.odin` | `moodles_window` |
| Health / Body Diagram | `pz_health_ui.odin` | `health_rows`, `health_body_lines`, `health_part_lines`, `health_part_overlays`, `health_supplies` |
| Clothing / Garments | `pz_garment_ui.odin` | `garment_window`, `garment_parts`, `garment_fabric_items` |
| Temperature | `pz_thermo_ui.odin` | Thermometer UI (`pzre/ui/ui_thermometer.png`) |
| Skills & Perks | `pz_skills_screen.odin` | `skills_screen_window`, `screen_rows`, `skill_tip`, `boost_tip` |
| Literature / Print Media | `pz_literature_ui.odin` | `print_media_window`, `literature_rows`, `print_text_layout`, `print_text_quads` |
| Context Menus | `pz_world_menu.odin`, `pz_edge_menu.odin` | `world_menu_window`, `world_menu_grab`, `world_menu_everyday`, `world_menu_stove`, `world_menu_tap` |
| World Floating Text | `pz_halo_text.odin` | `halo_text`, `halo_text_raw` |
| World Map & Minimap | `pz_worldmap.odin`, `worldmap.odin` | Map & minimap rendering + telemetry |
| Creative Tools | `pz_creative.odin` | Creative tab & spawn/build tools |

---

## 4. Configuration vs. Hardcoded Behavior

### Hardcoded in `pz.exe`
- **All layout geometry, window dimensions, widget hierarchy, spacing, margins, and color palettes** are compiled directly into the Odin source.
- There is **no** external CSS, XML/JSON layout schema, theme file, or Lua UI engine inside native PZ:RE.

### External / Data-Driven Runtime Files
- **UI Texture Atlas**: `data/textures/ui/game_ui.png` + `data/textures/ui/game_ui.txt` (`pzrbak bake -domain:ui`, 18,500+ `tex NAME X Y W H` / `icon TYPE NAME` entries), plus `isocursor.png`, `playstyles.png`, `reticle/*.png`, `pzre/ui/*.png`, `pzre/icons/*.png`.
- **Font**: `pzre/font/noto_sans/static/NotoSans-Regular.ttf`.
- **Strings**: `pzre/texts/ui.json` + stock PZ translations.
- **Data Tables**: `data/items/hotbar.txt`, `pzre/items/body_slots.txt`, `pzre/skills/design.json`, `data/skills/skills.txt`, `data/sandbox/{options,presets,clothing,names,voices}.txt`, `data/print/layouts.txt`, `data/worldmap/style.txt`, `options.txt`, `editor_layout.txt`.

---

## 5. Full UI Replacement Strategy (Bridge Architecture)

Because PZ:RE's native UI is an immediate-mode Odin box tree flushed through `imgui_draw.odin` into the same Vulkan swapchain, **complete replacement** requires clean separation at **3 boundaries**:

1. **Suppression Boundary (Native Odin UI → Off during Gameplay)**:
   - Suppress native in-game HUD/panels (`pz_hud`, `pz_panel`, `pz_hotbar`, `pz_moodles_ui`, `pz_health_ui`, `pz_garment_ui`, `pz_thermo_ui`, `pz_skills_screen`, `pz_world_menu`, `pz_edge_menu`, `pz_literature_ui`) while keeping **Main Menu / Pause / Save / World Load** intact (or selectively replaceable) so the game always boots, configures saves/sandbox, and exits cleanly.
   - Ensure native `imgui` does **not** consume mouse/keyboard events for suppressed panels (`app_hit.odin` / `imgui_signal.odin`) — input goes cleanly to the replacement UI first, then to the game world if unhandled.
2. **Unified Replacement UI Renderer & Input Router (Bridge Native Layer)**:
   - Single authoritative Vulkan overlay pass rendered directly onto the swapchain after the 3D world & before present.
   - Unified retained/immediate UI tree supporting z-ordering, clipping (`setStencilRect`), textures/atlases, FreeType/TrueType fonts, drag-and-drop, tooltips, modal focus, and hit-testing.
3. **Lua & Java Modding Bindings**:
   - **Lua (`ISUIElement` / `UIManager` / `TextManager` / `SpriteRenderer`)**: All stock & modded `ISUIElement` subclasses (`ISPanel`, `ISInventoryPage`, `ISInventoryPane`, `ISContextMenu`, `ISHotbar`, `ISEquippedItem`, `ISWorldMap`, `ISCollapsableWindow`, etc.) render and receive input exclusively through our unified replacement UI layer.
   - **Java (`zombie.ui.UIManager`, `UIElement`, `TextManager`, `Core`)**: Java mods and hybrid plugins (`FadedJavaLoader`, `EchoesOfHumanity`, `CommonSenseReborn`, `Viewpoint`) query screen size, UI visibility, `addUI`/`RemoveElement`, mouse capture (`isMouseOverUI`), and draw calls against the exact same unified UI state.

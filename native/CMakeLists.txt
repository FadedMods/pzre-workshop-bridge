cmake_minimum_required(VERSION 3.21)
project(PzreWorkshopRuntime LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The PZ: RE runtime requires MSVC x64 on Windows.")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(PZRE_JDK "" CACHE PATH "JDK containing the Windows JNI headers")
if(NOT EXISTS "${PZRE_JDK}/include/jni.h" OR NOT EXISTS "${PZRE_JDK}/include/win32/jni_md.h")
    message(FATAL_ERROR "Set PZRE_JDK to an installed Windows JDK.")
endif()

set(lua_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua")
file(GLOB lua_sources CONFIGURE_DEPENDS "${lua_dir}/*.c")
list(FILTER lua_sources EXCLUDE REGEX "/(lua|luac)\\.c$")
# Lua's C++ error path unwinds C++ objects in native require callbacks.
set_source_files_properties(${lua_sources} PROPERTIES LANGUAGE CXX)
add_library(pzre_lua STATIC ${lua_sources})
target_include_directories(pzre_lua PUBLIC "${lua_dir}")
target_compile_options(pzre_lua PRIVATE /EHsc /MP4 /Zi)

add_library(PzreWorkshopRuntime SHARED engine.cpp lua_host.cpp lua_inventory.cpp lua_grid.cpp lua_tile_objects.cpp lua_vehicles.cpp lua_animals.cpp animal_render.cpp animal_animation.cpp lua_global_objects.cpp lua_skills.cpp lua_core.cpp lua_keyboard.cpp lua_mod_data.cpp lua_registries.cpp lua_wardrobe.cpp lua_ui_assets.cpp save_hooks.cpp stock_values.cpp java_host.cpp java_lua.cpp java_menu.cpp loot.cpp character_preview.cpp character_outfits.cpp world_feed.cpp ui_text.cpp fjl_runtime.cpp context_menu.cpp fork_click.cpp fork_world.cpp mega_map_tiles.cpp orphan_cutaway.cpp)
target_sources(PzreWorkshopRuntime PRIVATE fpe_simulation.cpp java_actors.cpp java_transactions.cpp actor_pose.cpp ragdoll_bridge.cpp
    native_survivors.cpp survivor_draw.cpp survivor_state.cpp survivor_traversal.cpp survivor_equipment.cpp animation_variables.cpp
    lua_array_list.cpp directx_mesh.cpp fish_school.cpp item_model_render.cpp java_item_factory.cpp
    java_game_time.cpp java_input.cpp lua_body_damage.cpp lua_vitals.cpp world_lifecycle.cpp ui_sound.cpp fork_perspective.cpp fpe_vulkan.cpp viewpoint_vulkan.cpp ui_vulkan.cpp java_ui_bridge.cpp
    fpe_actor_channel.cpp fpe_actor_gpu.cpp weapon_bridge.cpp weapon_accessories.cpp climate.cpp zombie_melee.cpp lua_zombies.cpp zombie_updates.cpp
    zombie_motion.cpp zombie_visuals.cpp survivor_locomotion.cpp player_motion.cpp model_preview.cpp lua_sandbox.cpp java_sandbox.cpp
    craft_recipes.cpp craft_recipe_rules.cpp craft_recipe_script.cpp craft_outcomes.cpp lua_craft_recipes.cpp java_craft_recipes.cpp
    lua_script_item.cpp lua_game_entities.cpp lua_item_visuals.cpp lua_map_objects.cpp fork_corpses.cpp lua_gamepad.cpp lua_traits.cpp
    lua_text_files.cpp java_population.cpp runtime_performance.cpp mod_profiler.cpp runtime_memory_query.cpp lua_api_profile.cpp lua_stock_fallback.cpp dev_debug.cpp older_gpu.cpp)
target_compile_features(PzreWorkshopRuntime PRIVATE cxx_std_17)
target_compile_definitions(PzreWorkshopRuntime PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(PzreWorkshopRuntime PRIVATE /W4 /WX /utf-8 /MP4 /Zi)
# A PDB beside the release DLL turns crash-log offsets into functions. The optimizations stay on,
# and the DLL records only the PDB's file name.
# (MSBuild mangles the linker's %_PDB% macro, so the name is spelled out.)
target_link_options(PzreWorkshopRuntime PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF /PDBALTPATH:PzreWorkshopRuntime.pdb)
target_include_directories(PzreWorkshopRuntime PRIVATE "${PZRE_JDK}/include" "${PZRE_JDK}/include/win32"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan")
target_link_libraries(PzreWorkshopRuntime PRIVATE pzre_lua comctl32 comdlg32 ole32 shell32 user32 gdi32 windowscodecs)

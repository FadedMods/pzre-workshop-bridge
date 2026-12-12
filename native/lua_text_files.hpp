#pragma once

#include <filesystem>

struct lua_State;

namespace pzre {
struct Config;
// userLuaRoot, when set, is Project Zomboid's own Zomboid\Lua folder: GameFile reads fall back to it until the
// bridge has written its own copy, so a player's window layout, key bindings and mod options carry over.
void exposeLuaTextFiles(lua_State* l, const std::filesystem::path& cacheRoot,
    const std::filesystem::path& userLuaRoot = {});
void exposeLuaModStorage(lua_State* l, const std::filesystem::path& cacheRoot, const Config& config);
// getModInfoByID for the selected mods, from the mod.info of the version folder each one loaded.
void exposeModInfo(lua_State* l, const Config& config);
}

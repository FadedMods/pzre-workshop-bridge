#pragma once

#include <filesystem>

struct lua_State;

namespace pzre {
struct Config;
void exposeLuaTextFiles(lua_State* l, const std::filesystem::path& cacheRoot);
void exposeLuaModStorage(lua_State* l, const std::filesystem::path& cacheRoot, const Config& config);
}

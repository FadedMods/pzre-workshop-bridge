#pragma once
#include "runtime.hpp"

struct lua_State;

namespace pzre {
void exposeWardrobe(lua_State* l, const fs::path& file);
void applyWardrobe(lua_State* l, const fs::path& file, std::optional<std::string>& overlay);
void pushWardrobeBodyLocation(lua_State* l, std::string_view clothing);
void pushWardrobeTexture(lua_State* l, uint16_t id);
std::optional<uint16_t> findWardrobeTexture(lua_State* l, std::string_view name);
}

#pragma once

#include <string_view>

struct lua_State;

namespace pzre {
void pushScriptItem(lua_State* l, std::string_view name);
std::string_view checkScriptItemName(lua_State* l, int index);
}

#pragma once

#include <utility>

struct lua_State;

namespace pzre {
void pushLuaActorState(lua_State* l, const char* name);
std::pair<int, int> checkLuaCardinal(lua_State* l, int argument);
}

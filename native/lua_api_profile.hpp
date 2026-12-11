#pragma once

struct lua_State;
struct lua_Debug;

namespace pzre {

// Diagnostic only: when PZRE_WORKSHOP_LUA_API_PROFILE=1, times Lua and bridge API calls and logs the top entries.
void installLuaApiProfile(lua_State* l) noexcept;

// The bridge's instruction budgets set their count hook here (nullptr clears it), so they keep the profiler's
// call and return hook when it is enabled. Without the profiler this is lua_sethook with LUA_MASKCOUNT.
void setInstructionHook(lua_State* l, void (*budget)(lua_State*, lua_Debug*), int count) noexcept;

}

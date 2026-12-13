#pragma once

struct lua_State;
struct lua_Debug;

namespace pzre {

// Diagnostic only: when PZRE_WORKSHOP_LUA_API_PROFILE=1, times Lua and bridge API calls and logs the top entries.
void installLuaApiProfile(lua_State* l) noexcept;
void finishLuaApiTrace() noexcept;

// The bridge's instruction budgets set their count hook here (nullptr clears it), so they keep the profiler's
// call and return hook when it is enabled. Without the profiler this is lua_sethook with LUA_MASKCOUNT.
void setInstructionHook(lua_State* l, void (*budget)(lua_State*, lua_Debug*), int count) noexcept;

// Diagnostic only: when PZRE_WORKSHOP_API_DUMP names a file, writes the Lua API the bridge exposes, once:
// "class\t<stock class>\t<method>\t<type>" for each registry metatable's method table, "dynamic\t<class>" where
// an __index function answers, "global\t<name>\t<type>" and "static\t<table>\t<field>\t<type>" for _G.
void dumpLuaApi(lua_State* l) noexcept;

}

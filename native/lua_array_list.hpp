#pragma once
#include <cstddef>
#include <cstdint>

struct lua_State;

namespace pzre {
void exposeArrayList(lua_State* l);
void pushArrayList(lua_State* l);
void pushItemVisualsList(lua_State* l);
bool isArrayList(lua_State* l, int index) noexcept;
size_t arrayListSize(lua_State* l, int index);
uint64_t arrayListContentRevision(lua_State* l, int index);
void appendArrayList(lua_State* l, int list, int value);
}

#pragma once

#include <string_view>

struct lua_State;

namespace pzre {
class ItemEdits;
void exposeBloodClothing(lua_State* l);
int pushBloodClothing(lua_State* l, const ItemEdits& items, std::string_view id);
int pushCanHaveHoles(lua_State* l, const ItemEdits& items, std::string_view id);
void pushScriptItem(lua_State* l, std::string_view name);
std::string_view checkScriptItemName(lua_State* l, int index);
std::string_view checkItemFactoryArgument(lua_State* l, int index);
}

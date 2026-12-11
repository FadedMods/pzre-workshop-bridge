#include "lua_script_item.hpp"
#include "lua.h"
#include "lauxlib.h"

namespace pzre {
void pushScriptItem(lua_State* l, std::string_view name)
{
    luaL_getsubtable(l, LUA_REGISTRYINDEX, "pzre.Items");
    lua_pushlstring(l, name.data(), name.size());
    lua_rawget(l, -2);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_newuserdatauv(l, 0, 1);
        luaL_setmetatable(l, "pzre.Item");
        lua_pushlstring(l, name.data(), name.size());
        lua_setiuservalue(l, -2, 1);
        lua_pushlstring(l, name.data(), name.size());
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    lua_remove(l, -2);
}

std::string_view checkScriptItemName(lua_State* l, int index)
{
    luaL_checkudata(l, index, "pzre.Item");
    lua_getiuservalue(l, index, 1);
    size_t size = 0;
    const char* name = luaL_checklstring(l, -1, &size);
    lua_pop(l, 1);
    return {name, size};
}
}

#include "lua_script_item.hpp"
#include "runtime.hpp"
#include "lua_array_list.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include "lua.h"
#include "lauxlib.h"

namespace pzre {
namespace {
#include "stock_item_parameters.inc"
}

bool ItemEdits::setModDefault(std::string_view id, std::string_view key, std::string_view value)
{
    const auto canonical = name(id);
    if (!canonical || key.empty() || key.find_first_of("\r\n\t=") != std::string_view::npos)
        return false;
    std::string lower(key);
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (std::binary_search(std::begin(stockItemParameters), std::end(stockItemParameters), lower))
        return false;
    // Use the normal item transaction so a rejected script rolls back its defaults.
    pendingScriptProperties[std::string(*canonical)]["@"+std::string(key)] = value;
    return true;
}

void ItemEdits::applyModDefaults(lua_State* l, std::string_view id) const
{
    const auto canonical = name(id);
    if (!canonical) return;
    for (const auto* table : {&scriptProperties, &pendingScriptProperties}) {
        const auto it = table->find(*canonical);
        if (it == table->end()) continue;
        for (const auto& [key, value] : it->second) {
            if (key.empty() || key[0] != '@') continue;
            lua_pushlstring(l, key.data()+1, key.size()-1);
            double number = 0;
            const auto parsed = std::from_chars(value.data(), value.data()+value.size(), number);
            if (parsed.ec == std::errc{} && parsed.ptr == value.data()+value.size() && std::isfinite(number))
                lua_pushnumber(l, number);
            else
                lua_pushlstring(l, value.data(), value.size());
            lua_rawset(l, -3);
        }
    }
}

void exposeBloodClothing(lua_State* l)
{
    lua_newtable(l);
    for (const auto value : stockBloodClothing) {
        lua_pushlstring(l, value.data(), value.size());
        lua_setfield(l, -2, value.data());
    }
    lua_setglobal(l, "BloodClothingType");
}

int pushBloodClothing(lua_State* l, const ItemEdits& items, std::string_view id)
{
    const auto text = items.scriptProperty(id, "bloodlocation");
    std::string_view rest(text);
    pushArrayList(l);
    while (!rest.empty()) {
        const auto separator = rest.find(';');
        auto name = rest.substr(0, separator);
        const auto start = name.find_first_not_of(" \t");
        if (start != std::string_view::npos) {
            name = name.substr(start, name.find_last_not_of(" \t")-start+1);
            if (std::find(std::begin(stockBloodClothing), std::end(stockBloodClothing), name) != std::end(stockBloodClothing)) {
                lua_pushlstring(l, name.data(), name.size());
                appendArrayList(l, -2, -1);
                lua_pop(l, 1);
            }
        }
        if (separator == std::string_view::npos) break;
        rest.remove_prefix(separator+1);
    }
    return 1;
}

int pushCanHaveHoles(lua_State* l, const ItemEdits& items, std::string_view id)
{
    const auto text = items.scriptProperty(id, "canhaveholes");
    if (text.empty()) lua_pushnil(l);
    else lua_pushboolean(l, text == "true");
    return 1;
}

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

std::string_view checkItemFactoryArgument(lua_State* l, int index)
{
    if (luaL_testudata(l, index, "pzre.Item"))
        return checkScriptItemName(l, index);
    size_t length = 0;
    const char* text = luaL_checklstring(l, index, &length);
    return {text, length};
}
}

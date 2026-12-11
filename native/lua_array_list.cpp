#include "lua_array_list.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <limits>

namespace pzre {
namespace {
constexpr char listClass[] = "pzre.ArrayList";
constexpr char visualsClass[] = "pzre.ItemVisuals";
constexpr char iteratorClass[] = "pzre.ArrayListIterator";
constexpr lua_Integer maxSize = std::numeric_limits<int>::max();

struct List { lua_Integer size; lua_Unsigned revision; lua_Unsigned contentRevision; };
struct Iterator { lua_Integer index; lua_Unsigned revision; };

void markStructuralChange(List& list) noexcept
{
    ++list.revision;
    ++list.contentRevision;
}

List& checked(lua_State* l, int index)
{
    if (auto* list = static_cast<List*>(luaL_testudata(l, index, visualsClass)))
        return *list;
    return *static_cast<List*>(luaL_checkudata(l, index, listClass));
}

lua_Integer checkedIndex(lua_State* l, const List& list, bool insert = false)
{
    const auto index = luaL_checkinteger(l, 2);
    luaL_argcheck(l, index >= 0 && (insert ? index <= list.size : index < list.size), 2, "list index out of bounds");
    return index + 1;
}

lua_Integer find(lua_State* l, lua_Integer size, int values, int value)
{
    value = lua_absindex(l, value);
    for (lua_Integer i = 1; i <= size; ++i) {
        lua_rawgeti(l, values, i);
        const bool same = lua_rawequal(l, value, -1) != 0;
        lua_pop(l, 1);
        if (same)
            return i;
    }
    return 0;
}

int size(lua_State* l)
{
    lua_pushinteger(l, checked(l, 1).size);
    return 1;
}

int empty(lua_State* l)
{
    lua_pushboolean(l, checked(l, 1).size == 0);
    return 1;
}

int get(lua_State* l)
{
    const auto index = checkedIndex(l, checked(l, 1));
    lua_getiuservalue(l, 1, 1);
    lua_rawgeti(l, -1, index);
    return 1;
}

int set(lua_State* l)
{
    auto& list = checked(l, 1);
    const auto index = checkedIndex(l, list);
    luaL_checkany(l, 3);
    lua_getiuservalue(l, 1, 1);
    lua_rawgeti(l, -1, index);
    lua_pushvalue(l, 3);
    lua_rawseti(l, -3, index);
    ++list.contentRevision;
    return 1;
}

int add(lua_State* l)
{
    if (lua_gettop(l) == 2) {
        appendArrayList(l, 1, 2);
        lua_pushboolean(l, true);
        return 1;
    }
    auto& list = checked(l, 1);
    const auto index = checkedIndex(l, list, true);
    luaL_checkany(l, 3);
    if (list.size == maxSize)
        return luaL_error(l, "ArrayList exceeds the Java size limit");
    lua_getiuservalue(l, 1, 1);
    for (auto i = list.size; i >= index; --i) {
        lua_rawgeti(l, -1, i);
        lua_rawseti(l, -2, i + 1);
    }
    lua_pushvalue(l, 3);
    lua_rawseti(l, -2, index);
    ++list.size;
    markStructuralChange(list);
    return 0;
}

int contains(lua_State* l)
{
    const auto length = checked(l, 1).size;
    luaL_checkany(l, 2);
    lua_getiuservalue(l, 1, 1);
    lua_pushboolean(l, find(l, length, lua_gettop(l), 2) != 0);
    return 1;
}

int indexOf(lua_State* l)
{
    const auto length = checked(l, 1).size;
    luaL_checkany(l, 2);
    lua_getiuservalue(l, 1, 1);
    lua_pushinteger(l, find(l, length, lua_gettop(l), 2) - 1);
    return 1;
}

int remove(lua_State* l)
{
    auto& list = checked(l, 1);
    luaL_checkany(l, 2);
    int integral = 0;
    lua_tointegerx(l, 2, &integral);
    const bool byIndex = lua_type(l, 2) == LUA_TNUMBER && integral;
    lua_getiuservalue(l, 1, 1);
    const int values = lua_gettop(l);
    const auto index = byIndex ? checkedIndex(l, list) : find(l, list.size, values, 2);
    if (index != 0) {
        lua_rawgeti(l, values, index);
        for (auto i = index; i < list.size; ++i) {
            lua_rawgeti(l, values, i + 1);
            lua_rawseti(l, values, i);
        }
        lua_pushnil(l);
        lua_rawseti(l, values, list.size--);
        markStructuralChange(list);
    }
    if (!byIndex)
        lua_pushboolean(l, index != 0);
    return 1;
}

int clear(lua_State* l)
{
    auto& list = checked(l, 1);
    lua_newtable(l);
    lua_setiuservalue(l, 1, 1);
    list.size = 0;
    markStructuralChange(list);
    return 0;
}

int toArray(lua_State* l)
{
    const auto length = checked(l, 1).size;
    lua_getiuservalue(l, 1, 1);
    lua_createtable(l, static_cast<int>(length), 0);
    for (lua_Integer i = 1; i <= length; ++i) {
        lua_rawgeti(l, -2, i);
        lua_rawseti(l, -2, i);
    }
    return 1;
}

lua_Integer collectionSize(lua_State* l, int source)
{
    if (isArrayList(l, source))
        return checked(l, source).size;
    lua_getfield(l, source, "size");
    if (lua_isnil(l, -1) && lua_istable(l, source)) {
        lua_pop(l, 1);
        const auto length = lua_rawlen(l, source);
        if (length > static_cast<size_t>(maxSize))
            luaL_error(l, "Collection exceeds the Java size limit");
        return static_cast<lua_Integer>(length);
    }
    luaL_argcheck(l, lua_isfunction(l, -1), source, "expected a collection with size() and get()");
    lua_pushvalue(l, source);
    lua_call(l, 1, 1);
    const auto length = luaL_checkinteger(l, -1);
    lua_pop(l, 1);
    luaL_argcheck(l, length >= 0 && length <= maxSize, source, "invalid collection size");
    return length;
}

void getCollectionValue(lua_State* l, int source, lua_Integer index)
{
    if (isArrayList(l, source)) {
        lua_getiuservalue(l, source, 1);
        lua_rawgeti(l, -1, index + 1);
        lua_remove(l, -2);
        return;
    }
    lua_getfield(l, source, "get");
    if (lua_isnil(l, -1) && lua_istable(l, source)) {
        lua_pop(l, 1);
        lua_rawgeti(l, source, index + 1);
        return;
    }
    luaL_argcheck(l, lua_isfunction(l, -1), source, "expected a collection with get()");
    lua_pushvalue(l, source);
    lua_pushinteger(l, index);
    lua_call(l, 2, 1);
}

void copyCollection(lua_State* l, int result, int source, lua_Integer length)
{
    if (length > maxSize - checked(l, result).size)
        luaL_error(l, "ArrayList exceeds the Java size limit");
    for (lua_Integer i = 0; i < length; ++i) {
        getCollectionValue(l, source, i);
        appendArrayList(l, result, -1);
        lua_pop(l, 1);
    }
}

int construct(lua_State* l)
{
    const int inputs = lua_gettop(l);
    if (inputs > 1)
        return luaL_error(l, "ArrayList.new expects a capacity or a collection");
    if (lua_type(l, 1) == LUA_TNUMBER) {
        const auto capacity = luaL_checkinteger(l, 1);
        luaL_argcheck(l, capacity >= 0 && capacity <= maxSize, 1, "invalid ArrayList capacity");
    }
    const bool copy = lua_istable(l, 1) || lua_isuserdata(l, 1);
    luaL_argcheck(l, inputs == 0 || copy || lua_type(l, 1) == LUA_TNUMBER, 1, "expected a capacity or a collection");
    pushArrayList(l);
    if (copy)
        copyCollection(l, 2, 1, collectionSize(l, 1));
    return 1;
}

int addAll(lua_State* l)
{
    luaL_argcheck(l, lua_istable(l, 2) || lua_isuserdata(l, 2), 2, "expected a collection");
    const auto length = collectionSize(l, 2);
    copyCollection(l, 1, 2, length);
    lua_pushboolean(l, length != 0);
    return 1;
}

int hasNext(lua_State* l)
{
    const auto& iterator = *static_cast<Iterator*>(luaL_checkudata(l, 1, iteratorClass));
    lua_getiuservalue(l, 1, 1);
    lua_pushboolean(l, iterator.index < checked(l, -1).size);
    return 1;
}

template <bool Indexed = false>
int next(lua_State* l)
{
    auto& iterator = *static_cast<Iterator*>(luaL_checkudata(l, 1, iteratorClass));
    lua_Number priorIndex = 0;
    if constexpr (Indexed)
        priorIndex = luaL_checknumber(l, 2);
    lua_getiuservalue(l, 1, 1);
    const auto& list = checked(l, -1);
    if constexpr (Indexed) {
        if (iterator.index >= list.size)
            return 0;
    }
    if (iterator.revision != list.revision)
        return luaL_error(l, "ArrayList changed during iteration");
    if (iterator.index >= list.size)
        return luaL_error(l, "ArrayList iterator is exhausted");
    lua_getiuservalue(l, -1, 1);
    lua_rawgeti(l, -1, ++iterator.index);
    if constexpr (Indexed) {
        lua_pushnumber(l, priorIndex + 1);
        lua_insert(l, -2);
    }
    return Indexed ? 2 : 1;
}

int iterator(lua_State* l)
{
    const auto revision = checked(l, 1).revision;
    *static_cast<Iterator*>(lua_newuserdatauv(l, sizeof(Iterator), 1)) = {0, revision};
    luaL_setmetatable(l, iteratorClass);
    lua_pushvalue(l, 1);
    lua_setiuservalue(l, -2, 1);
    return 1;
}

int iter(lua_State* l)
{
    lua_pushcfunction(l, next<true>);
    if (isArrayList(l, 1)) {
        iterator(l);
    } else {
        luaL_argcheck(l, luaL_testudata(l, 1, iteratorClass), 1, "expected an ArrayList or iterator");
        lua_pushvalue(l, 1);
    }
    lua_pushinteger(l, 0);
    return 3;
}

void metatable(lua_State* l, const char* key, const char* name, const luaL_Reg* methods)
{
    luaL_newmetatable(l, key);
    luaL_setfuncs(l, methods, 0);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);
}
}

void exposeArrayList(lua_State* l)
{
    const luaL_Reg methods[] = {{"size", size}, {"isEmpty", empty}, {"get", get}, {"set", set},
        {"add", add}, {"addAll", addAll}, {"remove", remove}, {"contains", contains}, {"indexOf", indexOf},
        {"clear", clear}, {"toArray", toArray}, {"iterator", iterator}, {nullptr, nullptr}};
    const luaL_Reg iteratorMethods[] = {{"hasNext", hasNext}, {"next", next<>}, {nullptr, nullptr}};
    metatable(l, listClass, "ArrayList", methods);
    metatable(l, visualsClass, "ItemVisuals", methods);
    metatable(l, iteratorClass, "Iterator", iteratorMethods);
    lua_newtable(l);
    lua_pushcfunction(l, construct);
    lua_setfield(l, -2, "new");
    lua_setglobal(l, "ArrayList");
    lua_pushcfunction(l, iter);
    lua_setglobal(l, "iter");
    lua_getglobal(l, "table");
    lua_pushcfunction(l, iter);
    lua_setfield(l, -2, "iter");
    lua_pop(l, 1);
}

void pushArrayList(lua_State* l)
{
    *static_cast<List*>(lua_newuserdatauv(l, sizeof(List), 1)) = {};
    luaL_setmetatable(l, listClass);
    lua_newtable(l);
    lua_setiuservalue(l, -2, 1);
}

void pushItemVisualsList(lua_State* l)
{
    pushArrayList(l);
    luaL_setmetatable(l, visualsClass);
}

bool isArrayList(lua_State* l, int index) noexcept
{
    return luaL_testudata(l, index, listClass) != nullptr || luaL_testudata(l, index, visualsClass) != nullptr;
}

size_t arrayListSize(lua_State* l, int index)
{
    return static_cast<size_t>(checked(l, index).size);
}

uint64_t arrayListContentRevision(lua_State* l, int index)
{
    return checked(l, index).contentRevision;
}

void appendArrayList(lua_State* l, int list, int value)
{
    list = lua_absindex(l, list);
    value = lua_absindex(l, value);
    auto& data = checked(l, list);
    if (data.size == maxSize)
        luaL_error(l, "ArrayList exceeds the Java size limit");
    lua_getiuservalue(l, list, 1);
    lua_pushvalue(l, value);
    lua_rawseti(l, -2, data.size + 1);
    lua_pop(l, 1);
    ++data.size;
    markStructuralChange(data);
}
}

// Stock API fallback; see lua_stock_fallback.hpp.
#include "lua_stock_fallback.hpp"
#include "lua_array_list.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"

#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <windows.h>

namespace pzre {
namespace {

struct Method {
    char kind = 'o';
    bool isStatic = false;
    std::string returns;
};

struct Api {
    std::vector<std::unordered_map<std::string, Method>> owners;
    std::unordered_map<std::string, std::vector<int>> classes;
    std::unordered_map<std::string, Method> globals;
    bool loaded = false;
    bool available = false;
};

// The classes one fallback answers for: a methods table shared by several bridge classes answers for each.
struct ClassSet {
    std::vector<std::string> names;
    bool statics = false;
};

Api& api()
{
    static Api value;
    return value;
}

std::deque<ClassSet>& classSets()
{
    static std::deque<ClassSet> value;
    return value;
}

std::unordered_map<const void*, ClassSet*>& covered()
{
    static std::unordered_map<const void*, ClassSet*> value;
    return value;
}

std::filesystem::path apiPath()
{
    std::wstring exe(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (size == 0 || size >= exe.size())
        return {};
    exe.resize(size);
    return std::filesystem::path(exe).parent_path() / L"workshop-bridge" / L"runtime" / L"stock-lua-api.tsv";
}

std::vector<std::string_view> fields(std::string_view line, char separator = '\t')
{
    std::vector<std::string_view> out;
    size_t start = 0;
    for (;;) {
        const size_t tab = line.find(separator, start);
        out.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
        if (tab == std::string_view::npos)
            return out;
        start = tab + 1;
    }
}

bool load() noexcept
{
    Api& table = api();
    if (table.loaded)
        return table.available;
    table.loaded = true;
    try {
        std::ifstream in(apiPath(), std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.size() < 3 || line[1] != '\t')
                continue;
            const auto f = fields(line);
            if (line[0] == 'C' && f.size() >= 3) {
                auto& ids = table.classes[std::string(f[1])];
                for (const auto id : fields(f[2], ','))
                    if (!id.empty())
                        ids.push_back(std::stoi(std::string(id)));
            } else if (line[0] == 'M' && f.size() >= 5 && !f[3].empty()) {
                const auto owner = static_cast<size_t>(std::stoul(std::string(f[1])));
                if (owner > 100000)
                    continue;
                if (table.owners.size() <= owner)
                    table.owners.resize(owner + 1);
                table.owners[owner][std::string(f[2])] = {f[3][0], f[4] == "1", f.size() > 5 ? std::string(f[5]) : ""};
            } else if (line[0] == 'G' && f.size() >= 3 && !f[2].empty()) {
                table.globals[std::string(f[1])] = {f[2][0], true, f.size() > 3 ? std::string(f[3]) : ""};
            }
        }
        table.available = !table.classes.empty();
    } catch (...) {
        table.available = false;
    }
    log(table.available ? "Stock API fallback ready" : "Stock API fallback unavailable", "stock-lua-api.tsv");
    return table.available;
}

const Method* find(const ClassSet& set, const std::string& name)
{
    const Api& table = api();
    for (const auto& className : set.names) {
        const auto found = table.classes.find(className);
        if (found == table.classes.end())
            continue;
        for (const int owner : found->second) {
            if (owner < 0 || static_cast<size_t>(owner) >= table.owners.size())
                continue;
            const auto method = table.owners[owner].find(name);
            if (method == table.owners[owner].end())
                continue;
            // Kahlua puts constructors and static methods on the class table, the rest on the objects.
            if (method->second.isStatic == set.statics)
                return &method->second;
        }
    }
    return nullptr;
}

const char* kindName(char kind)
{
    switch (kind) {
    case 'v': return "void";
    case 'b': return "boolean";
    case 'n': return "number";
    case 's': return "string";
    case 'l': return "list";
    case 't': return "table";
    case 'c': return "constructor";
    default: return "object";
    }
}

void note(const std::string& label, char kind)
{
    static std::unordered_set<std::string> seen;
    if (!seen.insert(label).second)
        return;
    const std::string detail = label + " -> " + kindName(kind);
    log("Stock API fallback", detail.c_str());
    noteLoad("api-fallback", label.c_str(), true, kindName(kind));
}

int fallbackIndex(lua_State* l);

// Covers the table at index with a fallback for these classes: its metatable's __index, which Lua consults
// only for names the table itself lacks.
ClassSet* attach(lua_State* l, int index, std::vector<std::string> names, bool statics)
{
    index = lua_absindex(l, index);
    auto& sets = classSets();
    sets.push_back({std::move(names), statics});
    ClassSet* set = &sets.back();
    lua_newtable(l);
    lua_pushlightuserdata(l, set);
    lua_pushcclosure(l, fallbackIndex, 1);
    lua_setfield(l, -2, "__index");
    lua_setmetatable(l, index);
    covered()[lua_topointer(l, index)] = set;
    return set;
}

int placeholderName(lua_State* l)
{
    const char* name = lua_tostring(l, lua_upvalueindex(1));
    lua_pushfstring(l, "pzre placeholder %s", name ? name : "?");
    return 1;
}

// A stand-in object for a stock class the bridge cannot construct: its methods are the fallback's.
void pushPlaceholder(lua_State* l, const std::string& className)
{
    lua_newtable(l);
    const std::string key = "pzre.stock-placeholder." + className;
    if (luaL_newmetatable(l, key.c_str())) {
        lua_pushlstring(l, className.data(), className.size());
        lua_setfield(l, -2, "__metatable");
        lua_newtable(l);
        attach(l, -1, {className}, false);
        lua_setfield(l, -2, "__index");
        lua_pushlstring(l, className.data(), className.size());
        lua_pushcclosure(l, placeholderName, 1);
        lua_setfield(l, -2, "__tostring");
    }
    lua_setmetatable(l, -2);
}

// One table per object and method, kept while the object lives: what a KahluaTable getter (getModData) gives.
int objectTable(lua_State* l)
{
    static char key;
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &key) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "k");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &key);
    }
    const int cache = lua_gettop(l);
    if (lua_type(l, 1) == LUA_TTABLE || lua_type(l, 1) == LUA_TUSERDATA)
        lua_pushvalue(l, 1);
    else
        lua_pushlightuserdata(l, &key);
    lua_pushvalue(l, -1);
    if (lua_rawget(l, cache) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -2);
        lua_pushvalue(l, -2);
        lua_rawset(l, cache);
    }
    lua_pushvalue(l, lua_upvalueindex(3));
    if (lua_rawget(l, -2) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, lua_upvalueindex(3));
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    return 1;
}

int stub(lua_State* l)
{
    switch (static_cast<char>(lua_tointeger(l, lua_upvalueindex(1)))) {
    case 'v':
        return 0;
    case 'b':
        lua_pushboolean(l, 0);
        return 1;
    case 'n':
        lua_pushinteger(l, 0);
        return 1;
    case 's':
        lua_pushliteral(l, "");
        return 1;
    case 'l':
        pushArrayList(l);
        return 1;
    case 't':
        return objectTable(l);
    case 'c': {
        size_t length = 0;
        const char* name = lua_tolstring(l, lua_upvalueindex(2), &length);
        pushPlaceholder(l, std::string(name ? name : "", length));
        return 1;
    }
    default:
        lua_pushnil(l);
        return 1;
    }
}

void pushStub(lua_State* l, const Method& method, const std::string& label)
{
    lua_pushinteger(l, method.kind);
    lua_pushlstring(l, method.returns.data(), method.returns.size());
    lua_pushlstring(l, label.data(), label.size());
    lua_pushcclosure(l, stub, 3);
    note(label, method.kind);
}

// __index of a covered methods table: a stock method of its classes gets a stand-in, kept in the table.
int fallbackIndex(lua_State* l)
{
    if (lua_type(l, 2) != LUA_TSTRING || !lua_istable(l, 1) || !load())
        return 0;
    const auto* set = static_cast<const ClassSet*>(lua_touserdata(l, lua_upvalueindex(1)));
    size_t length = 0;
    const char* text = lua_tolstring(l, 2, &length);
    const std::string name(text, length);
    if (!set || set->names.empty() || name.rfind("__", 0) == 0)
        return 0;
    const Method* method = find(*set, name);
    if (!method)
        return 0;
    pushStub(l, *method, set->names.front() + (set->statics ? "." : ":") + name);
    lua_pushvalue(l, 2);
    lua_pushvalue(l, -2);
    lua_rawset(l, 1);
    return 1;
}

// _G's __index: the earlier one (stock Lua UI classes) first, then stock globals and classes.
int globalIndex(lua_State* l)
{
    const int earlier = lua_upvalueindex(1);
    if (lua_isfunction(l, earlier)) {
        lua_pushvalue(l, earlier);
        lua_pushvalue(l, 1);
        lua_pushvalue(l, 2);
        lua_call(l, 2, 1);
        if (!lua_isnil(l, -1))
            return 1;
        lua_pop(l, 1);
    } else if (lua_istable(l, earlier)) {
        lua_pushvalue(l, 2);
        if (lua_gettable(l, earlier) != LUA_TNIL)
            return 1;
        lua_pop(l, 1);
    }
    if (lua_type(l, 2) != LUA_TSTRING || !lua_istable(l, 1) || !load())
        return 0;
    size_t length = 0;
    const char* text = lua_tolstring(l, 2, &length);
    const std::string name(text, length);
    const Api& table = api();
    if (const auto global = table.globals.find(name); global != table.globals.end()) {
        pushStub(l, global->second, name);
    } else if (table.classes.count(name)) {
        lua_newtable(l);
        attach(l, -1, {name}, true);
        note(name, 'o');
    } else {
        return 0;
    }
    lua_pushvalue(l, 2);
    lua_pushvalue(l, -2);
    lua_rawset(l, 1);
    return 1;
}

// __index of a class the bridge answers through a function (IsoPlayer, InventoryItem): that function first; a
// stock method it does not know gets a stand-in, kept in the third upvalue.
int wrappedIndex(lua_State* l)
{
    lua_pushvalue(l, lua_upvalueindex(1));
    lua_pushvalue(l, 1);
    lua_pushvalue(l, 2);
    lua_call(l, 2, 1);
    if (!lua_isnil(l, -1) || lua_type(l, 2) != LUA_TSTRING || !load())
        return 1;
    lua_pop(l, 1);
    const auto* set = static_cast<const ClassSet*>(lua_touserdata(l, lua_upvalueindex(2)));
    size_t length = 0;
    const char* text = lua_tolstring(l, 2, &length);
    const std::string name(text, length);
    if (!set || set->names.empty() || name.rfind("__", 0) == 0)
        return 0;
    lua_pushvalue(l, 2);
    if (lua_rawget(l, lua_upvalueindex(3)) != LUA_TNIL)
        return 1;
    lua_pop(l, 1);
    const Method* method = find(*set, name);
    if (!method)
        return 0;
    pushStub(l, *method, set->names.front() + ":" + name);
    lua_pushvalue(l, 2);
    lua_pushvalue(l, -2);
    lua_rawset(l, lua_upvalueindex(3));
    return 1;
}

// A registry metatable named after a stock class: the end of its __index chain gets the fallback.
void coverMetatable(lua_State* l, int metatable)
{
    lua_pushliteral(l, "__metatable");
    lua_rawget(l, metatable);
    if (lua_type(l, -1) != LUA_TSTRING) {
        lua_pop(l, 1);
        return;
    }
    const std::string className = lua_tostring(l, -1);
    lua_pop(l, 1);
    if (!api().classes.count(className))
        return;
    lua_pushliteral(l, "__index");
    lua_rawget(l, metatable);
    if (lua_isfunction(l, -1) && lua_tocfunction(l, -1) != wrappedIndex && lua_tocfunction(l, -1) != fallbackIndex &&
            !covered().count(lua_topointer(l, metatable))) {
        auto& sets = classSets();
        sets.push_back({{className}, false});
        lua_pushlightuserdata(l, &sets.back());
        lua_newtable(l);
        lua_pushcclosure(l, wrappedIndex, 3);
        lua_pushliteral(l, "__index");
        lua_insert(l, -2);
        lua_rawset(l, metatable);
        covered()[lua_topointer(l, metatable)] = &sets.back();
        return;
    }
    for (int depth = 0; depth < 16 && lua_istable(l, -1); ++depth) {
        const auto known = covered().find(lua_topointer(l, -1));
        if (known != covered().end()) {
            auto& names = known->second->names;
            if (!known->second->statics && std::find(names.begin(), names.end(), className) == names.end())
                names.push_back(className);
            break;
        }
        if (!lua_getmetatable(l, -1)) {
            attach(l, -1, {className}, false);
            break;
        }
        lua_pushliteral(l, "__index");
        lua_rawget(l, -2);
        lua_remove(l, -2);
        lua_remove(l, -2);
    }
    lua_pop(l, 1);
}

}

bool isStockFallbackStub(lua_State* l, int index) noexcept
{
    return lua_tocfunction(l, index) == stub;
}

void installStockFallback(lua_State* l) noexcept
{
    try {
        if (!load() || !lua_checkstack(l, 16))
            return;
        const int top = lua_gettop(l);
        const size_t before = covered().size();
        lua_pushnil(l);
        while (lua_next(l, LUA_REGISTRYINDEX)) {
            if (lua_istable(l, -1))
                coverMetatable(l, lua_gettop(l));
            lua_pop(l, 1);
        }
        lua_pushglobaltable(l);
        const int globals = lua_gettop(l);
        lua_pushnil(l);
        while (lua_next(l, globals)) {
            if (lua_type(l, -2) == LUA_TSTRING && lua_istable(l, -1) && !covered().count(lua_topointer(l, -1)) &&
                    api().classes.count(lua_tostring(l, -2))) {
                if (lua_getmetatable(l, -1))
                    lua_pop(l, 1);
                else
                    attach(l, -1, {lua_tostring(l, -2)}, true);
            }
            lua_pop(l, 1);
        }
        if (!covered().count(lua_topointer(l, globals))) {
            if (!lua_getmetatable(l, globals)) {
                lua_newtable(l);
                lua_pushvalue(l, -1);
                lua_setmetatable(l, globals);
            }
            lua_pushliteral(l, "__index");
            lua_rawget(l, -2);
            lua_pushcclosure(l, globalIndex, 1);
            lua_setfield(l, -2, "__index");
            covered()[lua_topointer(l, globals)] = nullptr;
        }
        const std::string count = std::to_string(covered().size() - before) + " tables";
        log("Stock API fallback installed", count.c_str());
        lua_settop(l, top);
    } catch (...) {
    }
}

}

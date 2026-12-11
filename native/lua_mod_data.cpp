#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace pzre {
namespace {
char registryKey;
char objectKey;
constexpr std::string_view signature = "PZRE-ModData";
constexpr char currentVersion = 2;
constexpr size_t maxDepth = 64;

enum class Tag : unsigned char { String, Number, Integer, False, True, Table };

void fetch(lua_State* l)
{
    lua_pushvalue(l, 1);
    lua_rawget(l, 2);
}

void createNamed(lua_State* l)
{
    lua_newtable(l);
    lua_pushvalue(l, 1);
    lua_pushvalue(l, -2);
    lua_rawset(l, 2);
}

int get(lua_State* l)
{
    luaL_checkstring(l, 1);
    lua_settop(l, 1);
    pushModData(l);
    fetch(l);
    return 1;
}

int exists(lua_State* l)
{
    get(l);
    lua_pushboolean(l, !lua_isnil(l, -1));
    return 1;
}

int randomUuid(lua_State* l)
{
    GUID guid{};
    wchar_t wide[39]{};
    if (FAILED(CoCreateGuid(&guid)) || StringFromGUID2(guid, wide, 39) != 39)
        return luaL_error(l, "cannot generate a UUID");
    char key[36];
    for (size_t i = 0; i < sizeof key; ++i) {
        const wchar_t c = wide[i + 1];
        key[i] = static_cast<char>(c >= L'A' && c <= L'F' ? c + L'a' - L'A' : c);
    }
    lua_pushlstring(l, key, sizeof key);
    return 1;
}

int create(lua_State* l)
{
    const bool generated = lua_gettop(l) == 0;
    if (generated)
        randomUuid(l);
    get(l);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        createNamed(l);
    } else {
        lua_pushnil(l);
    }
    if (generated)
        lua_pushvalue(l, 1);
    return 1;
}

int getOrCreate(lua_State* l)
{
    get(l);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        createNamed(l);
    }
    return 1;
}

int remove(lua_State* l)
{
    get(l);
    lua_pushvalue(l, 1);
    lua_pushnil(l);
    lua_rawset(l, 2);
    return 1;
}

int add(lua_State* l)
{
    luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TTABLE);
    pushModData(l);
    lua_pushvalue(l, 1);
    lua_pushvalue(l, 2);
    lua_rawset(l, -3);
    return 0;
}

int networkData(lua_State* l)
{
    luaL_checkstring(l, 1);
    if (networkRole() != NetworkRole::Standalone)
        return luaL_error(l, "ModData requires the multiplayer transport binding in this session");
    return 0;
}

struct Writer {
    std::string bytes{signature};
    std::array<const void*, maxDepth> parents{};

    Writer() { bytes.push_back(currentVersion); }

    void append(const char* data, size_t size)
    {
        if (size > modDataLimit - bytes.size())
            throw std::runtime_error("mod data exceeds its saved size limit");
        bytes.append(data, size);
    }

    template <typename T>
    void write(T value)
    {
        append(reinterpret_cast<const char*>(&value), sizeof value);
    }

    bool canSave(lua_State* l, int index, size_t depth) const
    {
        switch (lua_type(l, index)) {
            case LUA_TSTRING:
            case LUA_TBOOLEAN:
                return true;
            case LUA_TNUMBER:
                return std::isfinite(lua_tonumber(l, index));
            case LUA_TTABLE:
                return depth < maxDepth &&
                    std::find(parents.begin(), parents.begin() + depth, lua_topointer(l, index)) ==
                    parents.begin() + depth;
            default:
                return false;
        }
    }

    void value(lua_State* l, int index, size_t depth)
    {
        switch (lua_type(l, index)) {
            case LUA_TSTRING: {
                size_t length = 0;
                const char* data = lua_tolstring(l, index, &length);
                if (length > modDataLimit)
                    throw std::runtime_error("mod data string exceeds its saved size limit");
                write(Tag::String);
                write(static_cast<uint32_t>(length));
                append(data, length);
                break;
            }
            case LUA_TNUMBER:
                if (lua_isinteger(l, index)) {
                    write(Tag::Integer);
                    write(lua_tointeger(l, index));
                } else {
                    write(Tag::Number);
                    write(lua_tonumber(l, index));
                }
                break;
            case LUA_TBOOLEAN:
                write(lua_toboolean(l, index) ? Tag::True : Tag::False);
                break;
            case LUA_TTABLE:
                write(Tag::Table);
                table(l, index, depth);
                break;
        }
    }

    void table(lua_State* l, int index, size_t depth)
    {
        index = lua_absindex(l, index);
        luaL_checkstack(l, 4, "while writing mod data");
        parents[depth] = lua_topointer(l, index);
        const size_t start = bytes.size();
        uint32_t count = 0;
        write(count);
        lua_pushnil(l);
        while (lua_next(l, index)) {
            if (lua_type(l, -2) != LUA_TTABLE && canSave(l, -2, depth + 1) && canSave(l, -1, depth + 1)) {
                value(l, -2, depth + 1);
                value(l, -1, depth + 1);
                ++count;
            }
            lua_pop(l, 1);
        }
        std::memcpy(bytes.data() + start, &count, sizeof count);
    }
};

struct Reader {
    std::string_view bytes;

    std::string_view take(size_t count)
    {
        if (count > bytes.size())
            throw std::runtime_error("truncated mod data");
        const auto data = bytes.substr(0, count);
        bytes.remove_prefix(count);
        return data;
    }

    template <typename T>
    T read()
    {
        const auto data = take(sizeof(T));
        T value{};
        std::memcpy(&value, data.data(), sizeof value);
        return value;
    }

    void value(lua_State* l, size_t depth)
    {
        switch (read<Tag>()) {
            case Tag::String: {
                const auto value = take(read<uint32_t>());
                lua_pushlstring(l, value.data(), value.size());
                break;
            }
            case Tag::Number: {
                const auto value = read<lua_Number>();
                if (!std::isfinite(value))
                    throw std::runtime_error("nonfinite mod data number");
                lua_pushnumber(l, value);
                break;
            }
            case Tag::Integer:
                lua_pushinteger(l, read<lua_Integer>());
                break;
            case Tag::False:
                lua_pushboolean(l, false);
                break;
            case Tag::True:
                lua_pushboolean(l, true);
                break;
            case Tag::Table:
                table(l, depth);
                break;
            default:
                throw std::runtime_error("unknown mod data type");
        }
    }

    void table(lua_State* l, size_t depth)
    {
        if (depth >= maxDepth)
            throw std::runtime_error("mod data nesting exceeds its saved depth limit");
        const auto count = read<uint32_t>();
        if (count > bytes.size() / 2)
            throw std::runtime_error("invalid mod data count");
        luaL_checkstack(l, 5, "while reading mod data");
        lua_newtable(l);
        for (uint32_t n = 0; n < count; ++n) {
            value(l, depth + 1);
            value(l, depth + 1);
            const int key = lua_type(l, -2);
            if ((depth == 0 && (key != LUA_TSTRING || !lua_istable(l, -1))) ||
                (depth > 0 && key != LUA_TSTRING && key != LUA_TNUMBER && key != LUA_TBOOLEAN))
                throw std::runtime_error("invalid mod data key or table");
            lua_rawset(l, -3);
        }
    }
};

int decode(lua_State* l)
{
    try {
        Reader reader{*static_cast<std::string_view*>(lua_touserdata(l, 1))};
        if (reader.take(signature.size()) != signature)
            throw std::runtime_error("unsupported mod data version");
        const auto version = reader.read<char>();
        if (version != 1 && version != currentVersion)
            throw std::runtime_error("unsupported mod data version");
        reader.table(l, 0);
        if (version == 1)
            lua_newtable(l);
        else
            reader.table(l, 0);
        if (!reader.bytes.empty())
            throw std::runtime_error("unexpected data after the saved tables");
        return 2;
    }
    catch (const std::exception& error) {
        return luaL_error(l, "%s", error.what());
    }
}

int encode(lua_State* l)
{
    try {
        Writer writer;
        pushModData(l);
        writer.table(l, -1, 0);
        lua_rawgetp(l, LUA_REGISTRYINDEX, &objectKey);
        writer.table(l, -1, 0);
        *static_cast<std::string*>(lua_touserdata(l, 1)) = std::move(writer.bytes);
        return 0;
    }
    catch (const std::exception& error) {
        return luaL_error(l, "%s", error.what());
    }
}

int encodeNamedCheckpoint(lua_State* l)
{
    try {
        Writer writer;
        pushModData(l);
        writer.table(l, -1, 0);
        const auto previous = *static_cast<std::string_view*>(lua_touserdata(l, 2));
        if (previous.empty()) {
            lua_newtable(l);
        } else {
            Reader reader{previous};
            if (reader.take(signature.size()) != signature)
                throw std::runtime_error("unsupported saved ModData version");
            const auto version = reader.read<char>();
            if (version != 1 && version != currentVersion)
                throw std::runtime_error("unsupported saved ModData version");
            reader.table(l, 0);
            lua_pop(l, 1);
            if (version == currentVersion)
                reader.table(l, 0);
            else
                lua_newtable(l);
            if (!reader.bytes.empty())
                throw std::runtime_error("unexpected data after the saved ModData tables");
        }
        writer.table(l, -1, 0);
        *static_cast<std::string*>(lua_touserdata(l, 1)) = std::move(writer.bytes);
        return 0;
    } catch (const std::exception& error) {
        return luaL_error(l, "%s", error.what());
    }
}
}

void pushModData(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &registryKey);
}

bool modDataTableHasEntries(lua_State* l, int table)
{
    if (!lua_istable(l, table))
        return false;
    table = lua_absindex(l, table);
    lua_pushnil(l);
    if (!lua_next(l, table))
        return false;
    lua_pop(l, 2);
    return true;
}

void peekObjectModData(lua_State* l, std::string_view key)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &objectKey);
    lua_pushlstring(l, key.data(), key.size());
    lua_rawget(l, -2);
    lua_remove(l, -2);
}

void pushObjectModData(lua_State* l, std::string_view key)
{
    peekObjectModData(l, key);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_newtable(l);
        setObjectModData(l, key, -1);
    }
}

std::string itemUnwantedKey(std::string_view name)
{
    return std::string("itemUnwanted:").append(name);
}

bool playerItemUnwanted(lua_State* l, std::string_view name)
{
    peekObjectModData(l, localPlayerModData);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        return false;
    }
    const auto key = itemUnwantedKey(name);
    lua_pushlstring(l, key.data(), key.size());
    const bool unwanted = lua_rawget(l, -2) == LUA_TBOOLEAN && lua_toboolean(l, -1);
    lua_pop(l, 2);
    return unwanted;
}

void setPlayerItemUnwanted(lua_State* l, std::string_view name, bool unwanted)
{
    pushObjectModData(l, localPlayerModData);
    const auto key = itemUnwantedKey(name);
    lua_pushlstring(l, key.data(), key.size());
    lua_pushboolean(l, unwanted);
    lua_rawset(l, -3);
    lua_pop(l, 1);
}

void removeObjectModData(lua_State* l, std::string_view key)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &objectKey);
    lua_pushlstring(l, key.data(), key.size());
    lua_pushnil(l);
    lua_rawset(l, -3);
    lua_pop(l, 1);
}

void setObjectModData(lua_State* l, std::string_view key, int value)
{
    value = lua_absindex(l, value);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &objectKey);
    lua_pushlstring(l, key.data(), key.size());
    lua_pushvalue(l, value);
    lua_rawset(l, -3);
    lua_pop(l, 1);
}

void resetModData(lua_State* l, std::string_view saved)
{
    bool loaded = false;
    if (!saved.empty()) {
        lua_pushcfunction(l, decode);
        lua_pushlightuserdata(l, &saved);
        loaded = lua_pcall(l, 1, 2, 0) == LUA_OK;
        if (!loaded) {
            log("Cannot load Workshop ModData", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
    }
    if (!loaded) {
        lua_newtable(l);
        lua_newtable(l);
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &objectKey);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &registryKey);
}

std::string snapshotModData(lua_State* l)
{
    std::string saved;
    lua_pushcfunction(l, encode);
    lua_pushlightuserdata(l, &saved);
    if (lua_pcall(l, 1, 0, 0) != LUA_OK) {
        log("Cannot save Workshop ModData", lua_tostring(l, -1));
        lua_pop(l, 1);
    }
    return saved;
}

std::string snapshotModDataTable(lua_State* l, int table)
{
    if (!lua_istable(l, table))
        throw std::invalid_argument("A native ModData table is required");
    Writer writer;
    writer.table(l, table, 1);
    return std::move(writer.bytes);
}

void pushSavedModDataTable(lua_State* l, std::string_view bytes)
{
    if (bytes.size() > modDataLimit)
        throw std::length_error("The saved ModData table exceeds the size limit");
    Reader reader{bytes};
    if (reader.take(signature.size()) != signature || reader.read<char>() != currentVersion)
        throw std::runtime_error("Unsupported saved ModData table");
    reader.table(l, 1);
    if (!reader.bytes.empty())
        throw std::runtime_error("Unexpected data after the saved ModData table");
}

std::string checkpointNamedModData(lua_State* l, std::string_view previous)
{
    std::string encoded;
    lua_pushcfunction(l, encodeNamedCheckpoint);
    lua_pushlightuserdata(l, &encoded);
    lua_pushlightuserdata(l, &previous);
    if (lua_pcall(l, 2, 0, 0) != LUA_OK) {
        const char* message = lua_tostring(l, -1);
        const std::string failure = message ? message : "could not encode named ModData";
        lua_pop(l, 1);
        throw std::runtime_error(failure);
    }
    return encoded;
}

void exposeModData(lua_State* l, int (*names)(lua_State*))
{
    resetModData(l, {});
    const luaL_Reg methods[] = {
        {"get", get}, {"getOrCreate", getOrCreate}, {"exists", exists}, {"create", create}, {"remove", remove},
        {"add", add}, {"getTableNames", names}, {"transmit", networkData}, {"request", networkData}, {nullptr, nullptr}
    };
    luaL_newlib(l, methods);
    lua_setglobal(l, "ModData");
    lua_pushcfunction(l, randomUuid);
    lua_setglobal(l, "getRandomUUID");
}
}

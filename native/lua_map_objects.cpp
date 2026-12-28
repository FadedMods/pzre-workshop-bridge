#include "lua_map_objects.hpp"
#include "lua_grid.hpp"
#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include "lauxlib.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <windows.h>

namespace pzre {
namespace {
constexpr uintptr_t installTownChunkRva = 0x66b010;
constexpr int chunkWidth = 8;
inline int chunksPerAxis() noexcept { return worldChunkAxis(); }
constexpr int chunkDispatchLimit = 8;
constexpr std::string_view chunkHistory = "bridge-mapobjects-chunk-history";
constexpr const char* phaseNames[] = {"OnNewWithSprite", "OnLoadWithSprite"};

struct NativeChunk {
    int32_t x;
    int32_t y;

    bool valid() const noexcept { return x >= 0 && y >= 0 && x < chunksPerAxis() && y < chunksPerAxis(); }
    lua_Integer key() const noexcept { return y * chunksPerAxis() + x; }
};

std::mutex activatedLock;
std::deque<NativeChunk> activated;
uint64_t activatedRevision = 0;

void recordChunk(NativeChunk chunk, uint64_t revision)
{
    const std::lock_guard<std::mutex> lock(activatedLock);
    if (activatedRevision != revision) {
        activated.clear();
        activatedRevision = revision;
    }
    activated.push_back(chunk);
}

std::optional<NativeChunk> takeChunk(uint64_t revision)
{
    const std::lock_guard<std::mutex> lock(activatedLock);
    if (activatedRevision != revision || activated.empty())
        return {};
    const auto chunk = activated.front();
    activated.pop_front();
    return chunk;
}

std::string callbackLabel(lua_State* l, const char* phase)
{
    std::string label = std::string("MapObjects.") + phase;
    lua_Debug info{};
    lua_pushvalue(l, 2);
    if (lua_getinfo(l, ">S", &info) && info.srclen > 1 && info.source[0] == '@') {
        label += " (";
        label.append(info.source + 1, info.srclen - 1);
        label += ":" + std::to_string(info.linedefined) + ")";
    }
    return label;
}
}

void LuaMapObjects::expose(lua_State* l, LuaGrid& grid, Invoke call)
{
    if (!fiveAcLayout() && !eightELayout())
        return;
    // 8e26fe268 has no mapped town_install hook, so its streamed chunks never reach dispatch(). Mods still
    // register their sprite callbacks, and tiles the bridge places run them through tileAdded().
    if (eightELayout())
        log("MapObjects registers sprite callbacks; chunk-load dispatch needs the 8e26fe268 town_install hook");
    grid.mapObjects = this;
    invoke = call;
    lua_createtable(l, 0, 3);
    for (const Phase phase : {New, Load}) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, phase);
        lua_pushcclosure(l, registerCallback, 2);
        lua_setfield(l, -2, phaseNames[phase]);
    }
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, reset, 1);
    lua_setfield(l, -2, "Reset");
    lua_setglobal(l, "MapObjects");
}

void LuaMapObjects::add(lua_State* l, Phase phase, std::string sprite, int priority)
{
    auto& list = callbacks[phase][std::move(sprite)];
    auto target = list.begin();
    while (target != list.end() && target->priority > priority)
        ++target;

    Callback callback{static_cast<int16_t>(priority), LUA_NOREF, callbackLabel(l, phaseNames[phase])};
    lua_pushvalue(l, 2);
    callback.reference = luaL_ref(l, LUA_REGISTRYINDEX);
    if (target != list.end() && target->priority == priority) {
        luaL_unref(l, LUA_REGISTRYINDEX, target->reference);
        *target = std::move(callback);
    } else {
        list.insert(target, std::move(callback));
    }
}

int LuaMapObjects::registerCallback(lua_State* l)
{
    auto& registry = *static_cast<LuaMapObjects*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto phase = static_cast<Phase>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto priority = luaL_checkinteger(l, 3);
    luaL_checktype(l, 2, LUA_TFUNCTION);
    if (priority < std::numeric_limits<int>::min() || priority > std::numeric_limits<int>::max())
        return luaL_argerror(l, 3, "priority is outside the integer range");
    const auto addSprite = [&](int index) {
        size_t size = 0;
        const char* name = lua_type(l, index) == LUA_TSTRING ? lua_tolstring(l, index, &size) : nullptr;
        if (!name || !size)
            luaL_argerror(l, 1, "expected a nonempty sprite name");
        registry.add(l, phase, std::string(name, size), static_cast<int>(priority));
    };
    if (lua_istable(l, 1)) {
        lua_pushnil(l);
        if (!lua_next(l, 1))
            return luaL_argerror(l, 1, "expected a nonempty sprite-name table");
        do {
            addSprite(-1);
            lua_pop(l, 1);
        } while (lua_next(l, 1));
    } else {
        addSprite(1);
    }
    return 0;
}

int LuaMapObjects::reset(lua_State* l)
{
    auto& registry = *static_cast<LuaMapObjects*>(lua_touserdata(l, lua_upvalueindex(1)));
    for (auto& phase : registry.callbacks) {
        for (const auto& sprite : phase) {
            for (const auto& callback : sprite.second)
                luaL_unref(l, LUA_REGISTRYINDEX, callback.reference);
        }
        phase.clear();
    }
    return 0;
}

void LuaMapObjects::dispatch(lua_State* l, LuaGrid& grid)
{
    if (!invoke || !grid.image || !grid.context || networkRole() != NetworkRole::Standalone)
        return;
    const auto world = worldSaveState();
    pushObjectModData(l, chunkHistory);
    const int history = lua_absindex(l, -1);
    if (lua_getfield(l, history, "fromNewWorld") == LUA_TNIL) {
        lua_pop(l, 1);
        lua_pushboolean(l, !world.loaded);
        lua_setfield(l, history, "fromNewWorld");
        lua_pushboolean(l, !world.loaded);
    }
    // Existing saves have no record for chunks streamed before the bridge was present.
    const bool trackNew = lua_toboolean(l, -1) != 0;
    lua_pop(l, 1);

    for (int i = 0; i < chunkDispatchLimit; ++i) {
        const auto chunk = takeChunk(world.revision);
        if (!chunk)
            break;
        const auto geometry = townChunkGeometry(grid.image, chunk->x, chunk->y, grid.context);
        if (!geometry)
            continue;
        const bool first = lua_rawgeti(l, history, chunk->key()) == LUA_TNIL;
        lua_pop(l, 1);
        lua_pushboolean(l, true);
        lua_rawseti(l, history, chunk->key());
        const bool runNew = trackNew && first && !callbacks[New].empty();
        if (!runNew && callbacks[Load].empty())
            continue;
        for (int z = geometry->minLevel; z <= geometry->maxLevel; ++z) {
            for (int dy = 0; dy < chunkWidth; ++dy) {
                for (int dx = 0; dx < chunkWidth; ++dx) {
                    const int x = chunk->x * chunkWidth + dx;
                    const int y = chunk->y * chunkWidth + dy;
                    if (runNew)
                        dispatchSquare(l, grid, x, y, z, New);
                    dispatchSquare(l, grid, x, y, z, Load);
                }
            }
        }
    }
    lua_pop(l, 1);
}

void LuaMapObjects::tileAdded(lua_State* l, LuaGrid& grid, int x, int y, int z)
{
    dispatchSquare(l, grid, x, y, z, New);
    dispatchSquare(l, grid, x, y, z, Load);
}

void LuaMapObjects::dispatchSquare(lua_State* l, LuaGrid& grid, int x, int y, int z, Phase phase)
{
    const auto& registry = callbacks[phase];
    if (registry.empty())
        return;
    const auto& sprites = grid.tileSprites(x, y, z);
    const auto subscribed = [&](uint32_t sprite) { return registry.find(grid.spriteName(sprite)) != registry.end(); };
    if (std::none_of(sprites.begin(), sprites.end(), subscribed))
        return;

    grid.pushTileObjectSnapshot(l, x, y, z);
    const int objects = lua_absindex(l, -1);
    const auto count = static_cast<lua_Integer>(lua_rawlen(l, objects));
    for (lua_Integer i = 1; i <= count; ++i) {
        lua_rawgeti(l, objects, i);
        const int object = lua_absindex(l, -1);
        if (const auto sprite = grid.tileObjectSprite(l, object)) {
            const auto name = grid.spriteName(*sprite);
            for (size_t index = 0;; ++index) {
                const auto entry = registry.find(name);
                if (entry == registry.end() || index >= entry->second.size())
                    break;
                const auto callback = entry->second[index];
                lua_rawgeti(l, LUA_REGISTRYINDEX, callback.reference);
                lua_pushvalue(l, object);
                invoke(l, callback.label.c_str());
                if (grid.tileObjectSprite(l, object) != sprite)
                    break;
            }
        }
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
}
}

extern "C" __declspec(dllexport) void PzreMapObjectsInstallChunk(const void* completion, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Install = void (*)(const void*, void*);
    const auto install = reinterpret_cast<Install>(image + pzre::installTownChunkRva);
    pzre::NativeChunk chunk{-1, -1};
    const bool capture = pzre::fiveAcLayout() && context && pzre::networkRole() == pzre::NetworkRole::Standalone &&
        pzre::readable(completion, sizeof chunk);
    if (capture)
        std::memcpy(&chunk, completion, sizeof chunk);
    install(completion, context);
    if (chunk.valid()) {
        try {
            pzre::recordChunk(chunk, pzre::worldSaveState().revision);
        } catch (const std::exception& error) {
            pzre::log("Cannot queue MapObjects chunk activation", error.what());
        }
    }
}

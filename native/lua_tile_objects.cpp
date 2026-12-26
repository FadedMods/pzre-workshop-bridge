#include "lua_grid.hpp"
#include "lua_array_list.hpp"
#include "java_values.hpp"
#include "lua_game_entities.hpp"
#include "lua_inventory.hpp"
#include "lua_map_objects.hpp"
#include "lua_mod_data.hpp"
#include "lua_registries.hpp"
#include "lua_tile_objects.hpp"
#include "survivor_traversal.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>

namespace pzre {
std::string tileObjectDataKey(int x, int y, int z, uint32_t id, std::string_view sprite,
    uint32_t occurrence, bool metadata)
{
    std::string key = metadata ? "tile-object-meta:" : "tile-object:";
    key += std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + ":" +
        std::to_string(occurrence) + ":";
    if (sprite.empty())
        key += std::to_string(id);
    else
        key.append(sprite);
    return key;
}

namespace {
constexpr char listClass[] = "pzre.TileObjects";
constexpr char objectClass[] = "pzre.IsoObject";
constexpr char fluidContainerClass[] = "pzre.WorldFluidContainer";
constexpr char spriteClass[] = "pzre.IsoSprite";
constexpr char propertiesClass[] = "pzre.TileProperties";
constexpr int squareObjectList = 2;
constexpr int objectCache = 2;
constexpr int owningList = 1;
constexpr int detachedData = 2;
constexpr int detachedMetadata = 3;
constexpr int objectFluid = 4;
constexpr uint32_t noSprite = std::numeric_limits<uint32_t>::max();
constexpr uintptr_t townEditRva = 0x1b03b0;
constexpr uintptr_t fiveAcTownEditRva = 0x676f50;
char spriteManagerKey;

enum class ListMethod { Size, Empty, Get, Contains };
enum class ObjectMethod { Sprite, Properties, Square, Index, Container, ContainerCount, IndexedContainer, ModData, HasModData, X, Y, Z, Name, SetName,
    TextureName, TypeName, SetSquare, SetSprite, Remove, AddWorld, PublishSprite };
enum class SpriteMethod { Name, Properties, HasProperty, GetProperty, Id, SetProperty, SetName };
enum class FluidMethod { Container, ObjectAmount, ObjectCapacity, Tainted, Amount, Capacity, Empty, IsEmpty, Locked,
    SetLocked, Add, Contains };
enum class SquareMethod { Add, AddSpecial, AddNamed, AddFloor, Remove, Recalc, SpecialObjects };
enum class WindowLookup { Pane, Frame, Thumpable, IsWindow, Hoppable, IsDoor };
enum class WindowQuery { North, IsWindow, Open, Smashed, Barricaded, Climbable, Attached };
enum class TerrainQuery { Free, FreeOrMidair, Stairs, StairsNorth, StairsWest, Floor, Water, Sloped, Direction, HeightMin, HeightMax, ApparentZ, Solid, SolidTrans };
enum class EdgeQuery { Blocked, Structure, Reachable };

struct Slope {
    char direction = '\0';
    int minimum = 0;
    int maximum = 0;
};

struct Tile {
    int64_t generation;
    int x;
    int y;
    int z;
};

struct ObjectHandle {
    Tile tile;
    uint32_t sprite;
    uint32_t occurrence;
    bool placed;
};

struct TileList {
    Tile tile;
    bool special;
};

struct SpriteHandle {
    uint32_t id;
};

bool sameTile(const Tile& a, const Tile& b) noexcept
{
    return a.generation == b.generation && a.x == b.x && a.y == b.y && a.z == b.z;
}

int64_t objectIndex(const std::vector<uint32_t>& sprites, const ObjectHandle& object) noexcept
{
    if (!object.placed)
        return -1;
    uint32_t occurrence = 0;
    for (size_t index = 0; index < sprites.size(); ++index) {
        if (sprites[index] == object.sprite && occurrence++ == object.occurrence)
            return static_cast<int64_t>(index);
    }
    return -1;
}

uint32_t spriteOccurrence(const std::vector<uint32_t>& sprites, uint32_t sprite, size_t before) noexcept
{
    return static_cast<uint32_t>(std::count(sprites.begin(), sprites.begin() + before, sprite));
}

lua_Integer objectKey(uint32_t sprite, uint32_t occurrence) noexcept
{
    return static_cast<lua_Integer>((uint64_t{sprite} << 32) | occurrence);
}

std::string persistenceKey(const Tile& tile, uint32_t id, std::string_view sprite, uint32_t occurrence, bool metadata)
{
    return tileObjectDataKey(tile.x, tile.y, tile.z, id, sprite, occurrence, metadata);
}

bool hasSquare(const Tile& tile) noexcept
{
    return tile.x >= 0 && tile.x <= 65535 && tile.y >= 0 && tile.y <= 65535 && tile.z >= -32 && tile.z <= 31;
}

Tile objectTile(const LuaTileSquare& square) noexcept
{
    return {square.generation, square.x, square.y, square.z};
}

bool canEdit(const unsigned char* image, void* context, const Tile& tile) noexcept
{
    if ((!ef4Layout() && !fiveAcLayout()) || !image || !context || !hasSquare(tile) ||
        networkRole() == NetworkRole::Client || (fiveAcLayout() && networkRole() != NetworkRole::Standalone))
        return false;
    constexpr unsigned char entry[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53,
        0x48, 0x83, 0xec, 0x60, 0x4d, 0x89, 0xce, 0x4d, 0x89, 0xc7, 0x48, 0x89, 0xd7};
    const auto* target = image + (fiveAcLayout() ? fiveAcTownEditRva : townEditRva);
    static const bool matches = readable(target, sizeof entry) && std::memcmp(target, entry, sizeof entry) == 0;
    return matches && de755TownChunkLoaded(image, tile.x / 8, tile.y / 8, context);
}

void weakValues(lua_State* l)
{
    lua_newtable(l);
    lua_newtable(l);
    lua_pushliteral(l, "v");
    lua_setfield(l, -2, "__mode");
    lua_setmetatable(l, -2);
}

ObjectHandle* newObject(lua_State* l, const Tile& tile, uint32_t sprite, uint32_t occurrence, bool placed)
{
    auto* object = static_cast<ObjectHandle*>(lua_newuserdatauv(l, sizeof(ObjectHandle), 4));
    *object = {tile, sprite, occurrence, placed};
    luaL_setmetatable(l, objectClass);
    return object;
}

void pushObject(lua_State* l, const Tile& tile, const std::vector<uint32_t>& sprites, size_t index, int list = 1)
{
    list = lua_absindex(l, list);
    const auto sprite = sprites[index];
    const auto occurrence = spriteOccurrence(sprites, sprite, index);
    const auto key = objectKey(sprite, occurrence);
    lua_getiuservalue(l, list, objectCache);
    lua_rawgeti(l, -1, key);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        newObject(l, tile, sprite, occurrence, true);
        lua_pushvalue(l, list);
        lua_setiuservalue(l, -2, owningList);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, key);
    }
    lua_remove(l, -2);
}

void pushDetachedTable(lua_State* l, int object, int slot)
{
    object = lua_absindex(l, object);
    if (lua_getiuservalue(l, object, slot) == LUA_TTABLE)
        return;
    lua_pop(l, 1);
    lua_newtable(l);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, object, slot);
}

void relocateOccurrence(lua_State* l, int cache, const Tile& tile, uint32_t sprite, std::string_view name,
    uint32_t before, uint32_t after)
{
    for (const bool metadata : {false, true}) {
        const auto oldKey = persistenceKey(tile, sprite, name, before, metadata);
        peekObjectModData(l, oldKey);
        setObjectModData(l, persistenceKey(tile, sprite, name, after, metadata), -1);
        removeObjectModData(l, oldKey);
        lua_pop(l, 1);
    }
    lua_rawgeti(l, cache, objectKey(sprite, before));
    if (auto* handle = static_cast<ObjectHandle*>(luaL_testudata(l, -1, objectClass)))
        handle->occurrence = after;
    lua_rawseti(l, cache, objectKey(sprite, after));
    lua_pushnil(l);
    lua_rawseti(l, cache, objectKey(sprite, before));
}

void pushSprite(lua_State* l, const char* type, uint32_t id)
{
    luaL_getmetatable(l, type);
    lua_getfield(l, -1, "__bridge_sprites");
    lua_remove(l, -2);
    lua_rawgeti(l, -1, id);
    const auto* cached = static_cast<const SpriteHandle*>(lua_touserdata(l, -1));
    if (!cached) {
        lua_pop(l, 1);
        auto* sprite = static_cast<SpriteHandle*>(lua_newuserdatauv(l, sizeof(SpriteHandle), 0));
        *sprite = {id};
        luaL_setmetatable(l, type);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

std::string_view trim(std::string_view text) noexcept
{
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

using SpriteProperties = std::map<std::string, std::string, std::less<>>;
using TileDefinitions = std::map<std::string, SpriteProperties, std::less<>>;

TileDefinitions readStockTileProperties(const fs::path& media)
{
    TileDefinitions properties;
    if (media.empty())
        return properties;
    const auto directory = media / L"tile_definitions";
    // IsoWorld loads these definitions in this order. The patch can override earlier keys.
    constexpr const wchar_t* files[] = {
        L"newtiledefinitions.tiles.txt", L"tiledefinitions_erosion.tiles.txt", L"tiledefinitions_overlays.tiles.txt",
        L"tiledefinitions_b42chunkcaching.tiles.txt", L"tiledefinitions_noiseworks.patch.tiles.txt",
        L"jumbo_trees_big.tiles.txt", L"jumbo_trees.tiles.txt"
    };
    for (const auto* file : files) {
        std::ifstream input(directory / file);
        std::string line;
        std::string name;
        SpriteProperties* current = nullptr;
        while (std::getline(input, line)) {
            const auto content = trim(line);
            if (content.substr(0, 3) == "// ") {
                name = trim(content.substr(3));
            } else if (content == "tile" && !name.empty()) {
                current = &properties[name];
                name.clear();
            } else if (content == "}") {
                current = nullptr;
            } else if (current) {
                const auto equal = content.find('=');
                if (equal == std::string_view::npos)
                    continue;
                const auto key = trim(content.substr(0, equal));
                if (!key.empty() && key != "xy")
                    current->insert_or_assign(std::string(key), trim(content.substr(equal + 1)));
            }
        }
    }
    return properties;
}

TileDefinitions readTileProperties()
{
    auto properties = readStockTileProperties(stockMediaRoot());
    const auto path = configuredAssetPath("data/town/workshop_tiles.tsv");
    std::ifstream input(path, std::ios::binary);
    std::string line;
    if (!std::getline(input, line) || trim(line) != "pzre-workshop-tiles\t1")
        return properties;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto nameEnd = line.find('\t');
        if (nameEnd == 0 || nameEnd == std::string::npos)
            continue;
        const auto keyEnd = line.find('\t', nameEnd + 1);
        if (keyEnd == nameEnd + 1 || keyEnd == std::string::npos)
            continue;
        auto& sprite = properties[line.substr(0, nameEnd)];
        sprite.insert_or_assign(line.substr(nameEnd + 1, keyEnd - nameEnd - 1), line.substr(keyEnd + 1));
    }
    return properties;
}

const TileDefinitions& tileDefinitions()
{
    static const auto definitions = readTileProperties();
    return definitions;
}

const SpriteProperties* propertiesOf(std::string_view name)
{
    const auto& definitions = tileDefinitions();
    const auto tile = definitions.find(name);
    return tile == definitions.end() ? nullptr : &tile->second;
}

Slope slopeOf(const SpriteProperties* properties)
{
    if (!properties)
        return {};
    const auto direction = properties->find("SlopedSurfaceDirection");
    if (direction == properties->end() || direction->second.size() != 1 ||
        std::string_view("NESW").find(direction->second[0]) == std::string_view::npos)
        return {};
    const auto percent = [&](std::string_view key) {
        const auto property = properties->find(key);
        if (property == properties->end())
            return 0;
        int value = 0;
        const auto& text = property->second;
        const auto* end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end ? value : 0;
    };
    return {direction->second[0], percent("SlopedSurfaceHeightMin"), percent("SlopedSurfaceHeightMax")};
}

void pushDirection(lua_State* l, char direction)
{
    if (direction != '\0') {
        const char label[] = {direction, '\0'};
        lua_getglobal(l, "IsoDirections");
        if (lua_istable(l, -1)) {
            lua_getfield(l, -1, label);
            lua_remove(l, -2);
            return;
        }
        lua_pop(l, 1);
    }
    lua_pushnil(l);
}

float slopeHeight(const Slope& slope, float x, float y) noexcept
{
    float fraction = 0.f;
    switch (slope.direction) {
    case 'N': fraction = 1.f - y; break;
    case 'E': fraction = x; break;
    case 'S': fraction = y; break;
    case 'W': fraction = 1.f - x; break;
    }
    const auto minimum = slope.minimum / 100.f;
    return minimum + (slope.maximum / 100.f - minimum) * fraction;
}

jobjectArray JNICALL javaTileProperties(JNIEnv* env, jclass, jstring sprite) noexcept
{
    if (!sprite)
        return nullptr;
    try {
        const auto* properties = propertiesOf(luaString(env, sprite));
        if (!properties)
            return nullptr;
        const auto string = env->FindClass("java/lang/String");
        if (!string)
            return nullptr;
        const auto result = env->NewObjectArray(static_cast<jsize>(properties->size() * 2), string, nullptr);
        env->DeleteLocalRef(string);
        if (!result)
            return nullptr;
        jsize index = 0;
        for (const auto& [key, value] : *properties) {
            for (const auto* part : {&key, &value}) {
                const auto entry = javaString(env, *part);
                if (!entry)
                    return nullptr;
                env->SetObjectArrayElement(result, index++, entry);
                env->DeleteLocalRef(entry);
                if (env->ExceptionCheck())
                    return nullptr;
            }
        }
        return result;
    } catch (const std::exception& error) {
        log("Could not read tile metadata", error.what());
        return nullptr;
    }
}
}

void preloadTileProperties() noexcept
{
    try { (void)tileDefinitions(); }
    catch (const std::exception& error) { log("Could not preload tile metadata", error.what()); }
}

bool bindJavaTileProperties(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeTileProperties");
    if (!type)
        return false;
    const JNINativeMethod method{const_cast<char*>("read"), const_cast<char*>("(Ljava/lang/String;)[Ljava/lang/String;"),
        reinterpret_cast<void*>(javaTileProperties)};
    const bool registered = env->RegisterNatives(type, &method, 1) == JNI_OK;
    env->DeleteLocalRef(type);
    return registered;
}

void LuaGrid::exposeTileObjects(lua_State* l)
{
    const auto metatable = [l](const char* key, const char* name) {
        luaL_newmetatable(l, key);
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
    };
    const auto method = [l, this](const char* name, lua_CFunction function, auto operation) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, static_cast<lua_Integer>(operation));
        lua_pushcclosure(l, function, 2);
        lua_setfield(l, -2, name);
    };

    metatable(listClass, "PZArrayList");
    method("size", tileObjectList, ListMethod::Size);
    method("isEmpty", tileObjectList, ListMethod::Empty);
    method("get", tileObjectList, ListMethod::Get);
    method("contains", tileObjectList, ListMethod::Contains);
    lua_pop(l, 1);

    metatable(objectClass, "IsoObject");
    method("getSprite", tileObjectValue, ObjectMethod::Sprite);
    method("getProperties", tileObjectValue, ObjectMethod::Properties);
    method("getSquare", tileObjectValue, ObjectMethod::Square);
    method("getObjectIndex", tileObjectValue, ObjectMethod::Index);
    method("getContainer", tileObjectValue, ObjectMethod::Container);
    method("getContainerCount", tileObjectValue, ObjectMethod::ContainerCount);
    method("getContainerByIndex", tileObjectValue, ObjectMethod::IndexedContainer);
    // Stock ISInventoryPage asks every container object; the fork has no appliance plugs to pull.
    lua_pushcfunction(l, [](lua_State* current) { lua_pushboolean(current, 0); return 1; });
    lua_setfield(l, -2, "canUnplug");
    lua_pushcfunction(l, [](lua_State* current) { lua_pushboolean(current, 0); return 1; });
    lua_setfield(l, -2, "isUnplugged");
    method("getModData", tileObjectValue, ObjectMethod::ModData);
    method("hasModData", tileObjectValue, ObjectMethod::HasModData);
    method("getX", tileObjectValue, ObjectMethod::X);
    method("getY", tileObjectValue, ObjectMethod::Y);
    method("getZ", tileObjectValue, ObjectMethod::Z);
    if (fiveAcLayout()) {
        method("getFluidContainer", tileFluidValue, FluidMethod::Container);
        method("getFluidAmount", tileFluidValue, FluidMethod::ObjectAmount);
        method("getFluidCapacity", tileFluidValue, FluidMethod::ObjectCapacity);
        method("isTaintedWater", tileFluidValue, FluidMethod::Tainted);
    }
    // Read-only: the name lives in the bridge's object metadata, the rest in the sprite table.
    method("getName", tileObjectValue, ObjectMethod::Name);
    method("getObjectName", tileObjectValue, ObjectMethod::TypeName);
    method("getTextureName", tileObjectValue, ObjectMethod::TextureName);
    method("getSpriteName", tileObjectValue, ObjectMethod::TextureName);
    exposeNonFireObjectMethods(l);
    if (ef4Layout() || fiveAcLayout()) {
        method("setName", tileObjectValue, ObjectMethod::SetName);
        method("SetName", tileObjectValue, ObjectMethod::SetName);
        method("setSquare", tileObjectValue, ObjectMethod::SetSquare);
        method("setSprite", tileObjectValue, ObjectMethod::SetSprite);
        method("setSpriteFromName", tileObjectValue, ObjectMethod::SetSprite);
        method("removeFromSquare", tileObjectValue, ObjectMethod::Remove);
        method("removeFromWorld", tileObjectValue, ObjectMethod::Remove);
        method("addToWorld", tileObjectValue, ObjectMethod::AddWorld);
        method("transmitCompleteItemToServer", tileObjectValue, ObjectMethod::AddWorld);
        method("transmitCompleteItemToClients", tileObjectValue, ObjectMethod::AddWorld);
        method("transmitUpdatedSpriteToClients", tileObjectValue, ObjectMethod::PublishSprite);
    }
    if (ef4Layout()) {
        method("getNorth", windowValue, WindowQuery::North);
        method("isNorth", windowValue, WindowQuery::North);
        method("isWindow", windowValue, WindowQuery::IsWindow);
        method("IsOpen", windowValue, WindowQuery::Open);
        method("isSmashed", windowValue, WindowQuery::Smashed);
        method("isBarricaded", windowValue, WindowQuery::Barricaded);
        method("canClimbThrough", windowValue, WindowQuery::Climbable);
        method("getWindow", windowValue, WindowQuery::Attached);
    }
    lua_pop(l, 1);

    if (fiveAcLayout()) {
        metatable(fluidContainerClass, "FluidContainer");
        method("getAmount", tileFluidValue, FluidMethod::Amount);
        method("getCapacity", tileFluidValue, FluidMethod::Capacity);
        method("isEmpty", tileFluidValue, FluidMethod::IsEmpty);
        method("isInputLocked", tileFluidValue, FluidMethod::Locked);
        method("setInputLocked", tileFluidValue, FluidMethod::SetLocked);
        method("Empty", tileFluidValue, FluidMethod::Empty);
        method("addFluid", tileFluidValue, FluidMethod::Add);
        method("contains", tileFluidValue, FluidMethod::Contains);
        lua_pop(l, 1);
        exposeWorldFluidValues(l);
    }

    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
        luaL_getmetatable(l, luaTileSquareClass);
        method("isBlockedTo", squareEdge, EdgeQuery::Blocked);
        method("canReachTo", squareEdge, EdgeQuery::Reachable);
        method("HasStairs", squareTerrain, TerrainQuery::Stairs);
        method("HasStairsNorth", squareTerrain, TerrainQuery::StairsNorth);
        method("HasStairsWest", squareTerrain, TerrainQuery::StairsWest);
        lua_pop(l, 1);
    }
    // Only the terrain reads use the common town layout. Keep the older
    // native tile mutation entry points out of the 8e/d4 family.
    if (ef4Layout() || fiveAcLayout() || eightELayout()) {
        luaL_getmetatable(l, luaTileSquareClass);
        method("isFree", squareTerrain, TerrainQuery::Free);
        method("isFreeOrMidair", squareTerrain, TerrainQuery::FreeOrMidair);
        method("isSolid", squareTerrain, TerrainQuery::Solid);
        method("isSolidTrans", squareTerrain, TerrainQuery::SolidTrans);
        method("getFloor", squareTerrain, TerrainQuery::Floor);
        if (fiveAcLayout() || eightELayout())
            method("isWaterSquare", squareTerrain, TerrainQuery::Water);
        method("hasSlopedSurface", squareTerrain, TerrainQuery::Sloped);
        method("getSlopedSurfaceDirection", squareTerrain, TerrainQuery::Direction);
        method("getSlopedSurfaceHeightMin", squareTerrain, TerrainQuery::HeightMin);
        method("getSlopedSurfaceHeightMax", squareTerrain, TerrainQuery::HeightMax);
        method("getApparentZ", squareTerrain, TerrainQuery::ApparentZ);
        lua_pop(l, 1);
    }
    if (!ef4Layout() && !fiveAcLayout())
        return;
    luaL_getmetatable(l, luaTileSquareClass);
    method("AddTileObject", mutateTileSquare, SquareMethod::Add);
    method("AddSpecialObject", mutateTileSquare, SquareMethod::AddSpecial);
    method("addTileObject", mutateTileSquare, SquareMethod::AddNamed);
    method("addFloor", mutateTileSquare, SquareMethod::AddFloor);
    method("RemoveTileObject", mutateTileSquare, SquareMethod::Remove);
    method("transmitRemoveItemFromSquare", mutateTileSquare, SquareMethod::Remove);
    method("RecalcAllWithNeighbours", mutateTileSquare, SquareMethod::Recalc);
    method("getSpecialObjects", mutateTileSquare, SquareMethod::SpecialObjects);
    if (ef4Layout()) {
        method("getWindowTo", windowBetween, WindowLookup::Pane);
        method("getWindowFrameTo", windowBetween, WindowLookup::Frame);
        method("getWindowThumpableTo", windowBetween, WindowLookup::Thumpable);
        method("isWindowTo", windowBetween, WindowLookup::IsWindow);
        method("isHoppableTo", windowBetween, WindowLookup::Hoppable);
        method("isDoorTo", windowBetween, WindowLookup::IsDoor);
        method("isSomethingTo", squareEdge, EdgeQuery::Structure);
    }
    lua_pop(l, 1);

    lua_newtable(l);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, tileObjectNew, 1);
    lua_setfield(l, -2, "new");
    lua_setglobal(l, "IsoObject");
}

void LuaGrid::exposeTileSprites(lua_State* l)
{
    const auto metatable = [l](const char* key, const char* name) {
        luaL_newmetatable(l, key);
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        weakValues(l);
        lua_setfield(l, -2, "__bridge_sprites");
    };
    const auto method = [l, this](const char* name, lua_CFunction function, auto operation) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, static_cast<lua_Integer>(operation));
        lua_pushcclosure(l, function, 2);
        lua_setfield(l, -2, name);
    };

    metatable(spriteClass, "IsoSprite");
    method("getName", spriteValue, SpriteMethod::Name);
    method("setName", spriteValue, SpriteMethod::SetName);
    method("getID", spriteValue, SpriteMethod::Id);
    method("getProperties", spriteValue, SpriteMethod::Properties);
    method("hasProperty", spriteValue, SpriteMethod::HasProperty);
    method("getProperty", spriteValue, SpriteMethod::GetProperty);
    lua_pop(l, 1);

    metatable(propertiesClass, "PropertyContainer");
    method("has", spriteValue, SpriteMethod::HasProperty);
    method("Is", spriteValue, SpriteMethod::HasProperty);
    method("get", spriteValue, SpriteMethod::GetProperty);
    method("Val", spriteValue, SpriteMethod::GetProperty);
    method("set", spriteValue, SpriteMethod::SetProperty);
    method("Set", spriteValue, SpriteMethod::SetProperty);
    lua_pushcfunction(l, [](lua_State*) { return 0; });
    lua_setfield(l, -2, "CreateKeySet");
    if (ef4Layout()) {
        method("getSlopedSurfaceDirection", spriteSlope, TerrainQuery::Direction);
        method("getSlopedSurfaceHeightMin", spriteSlope, TerrainQuery::HeightMin);
        method("getSlopedSurfaceHeightMax", spriteSlope, TerrainQuery::HeightMax);
    }
    lua_pop(l, 1);

    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, spriteByName, 1);
    lua_setglobal(l, "getSprite");
    if (eightELayout()) {
        // Build the requested value list lazily from the same merged stock and
        // Workshop tile definitions used for IsoSprite property queries.
        lua_pushcfunction(l, [](lua_State* state) {
            const auto* key = luaL_checkstring(state, 1);
            std::set<std::string_view> values;
            for (const auto& tile : tileDefinitions()) {
                const auto it = tile.second.find(key);
                if (it != tile.second.end()) values.insert(it->second);
            }
            if (values.empty()) return 0;
            pushArrayList(state);
            for (const auto value : values) {
                lua_pushlstring(state, value.data(), value.size());
                appendArrayList(state, -2, -1);
                lua_pop(state, 1);
            }
            return 1;
        });
        lua_setglobal(l, "__tilePropertyValues");
    }

    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return;

    lua_newtable(l);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, spriteByName, 1);
    lua_setfield(l, -2, "getSprite");
    lua_pushlightuserdata(l,this);
    lua_pushcclosure(l,addSprite,1);
    lua_setfield(l,-2,"AddSprite");
    // Keep the map live and materialize the full table only when requested.
    lua_newtable(l);
    lua_pushlightuserdata(l,this);
    lua_pushcclosure(l,spriteByName,1);
    lua_setfield(l,-2,"get");
    lua_pushlightuserdata(l,this);
    lua_pushcclosure(l,[](lua_State* state) {
        auto& world=*static_cast<LuaGrid*>(lua_touserdata(state,lua_upvalueindex(1)));
        lua_pushboolean(state,world.spriteArgument(state,2).has_value());
        return 1;
    },1);
    lua_setfield(l,-2,"containsKey");
    lua_pushvalue(l,-1);
    lua_pushcclosure(l,[](lua_State* state) {lua_pushvalue(state,lua_upvalueindex(1));return 1;},1);
    lua_setfield(l,-3,"getNamedMap");
    lua_pushlightuserdata(l,this);
    lua_pushcclosure(l,[](lua_State* state) {
        auto& world=*static_cast<LuaGrid*>(lua_touserdata(state,lua_upvalueindex(2)));
        if (!lua_rawequal(state,1,lua_upvalueindex(1))) {
            lua_newtable(state);
            if (lua_istable(state,1)) {
                lua_pushnil(state);
                while (lua_next(state,1)) {
                    lua_pushvalue(state,-2);
                    lua_pushvalue(state,-2);
                    lua_rawset(state,-5);
                    lua_pop(state,1);
                }
            }
            return 1;
        }
        // Reuse the validated reverse index and the per-ID userdata cache.
        // Return a fresh table so edits cannot change the world's registry.
        world.spriteId("");
        lua_createtable(state,0,static_cast<int>(world.spriteIds.size()));
        for (const auto* entries : {&world.spriteIds,&world.syntheticSpriteIds}) {
            for (const auto& [name,id] : *entries) {
                pushSprite(state,spriteClass,id);
                lua_setfield(state,-2,name.c_str());
            }
        }
        return 1;
    },2);
    lua_setglobal(l,"transformIntoKahluaTable");
    lua_pushvalue(l, -1);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &spriteManagerKey);
    lua_createtable(l, 0, 1);
    lua_insert(l, -2);
    lua_setfield(l, -2, "instance");
    lua_setglobal(l, "IsoSpriteManager");
    lua_pushcfunction(l, spriteManager);
    lua_setglobal(l, "getSpriteManager");
}

const std::vector<uint32_t>& LuaGrid::tileSprites(int x, int y, int z) const
{
    auto& tile = tileStacks[tileKey(x, y, z)];
    if (!tile.spritesLoaded) {
        readDe755TileSprites(tileImage(), x, y, z, context, tile.sprites);
        tile.spritesLoaded = true;
    }
    return tile.sprites;
}

void LuaGrid::pushTileObjects(lua_State* l, int x, int y, int z, int squareIndex) const
{
    squareIndex = lua_absindex(l, squareIndex);
    if (lua_getiuservalue(l, squareIndex, squareObjectList) == LUA_TUSERDATA)
        return;
    lua_pop(l, 1);
    auto* list = static_cast<TileList*>(lua_newuserdatauv(l, sizeof(TileList), 2));
    *list = {{generation, x, y, z}, false};
    luaL_setmetatable(l, listClass);
    lua_pushvalue(l, squareIndex);
    lua_setiuservalue(l, -2, 1);
    weakValues(l);
    lua_setiuservalue(l, -2, objectCache);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, squareIndex, squareObjectList);
}

void LuaGrid::pushTileObjectSnapshot(lua_State* l, int x, int y, int z) const
{
    const auto& sprites = tileSprites(x, y, z);
    pushKnownSquare(l, x, y, z);
    const int square = lua_absindex(l, -1);
    pushTileObjects(l, x, y, z, square);
    const int list = lua_absindex(l, -1);
    lua_createtable(l, static_cast<int>(sprites.size()), 0);
    const int snapshot = lua_absindex(l, -1);
    const Tile tile{generation, x, y, z};
    for (size_t index = 0; index < sprites.size(); ++index) {
        pushObject(l, tile, sprites, index, list);
        lua_rawseti(l, snapshot, static_cast<lua_Integer>(index + 1));
    }
    lua_remove(l, list);
    lua_remove(l, square);
}

std::optional<uint32_t> LuaGrid::tileObjectSprite(lua_State* l, int index) const
{
    const auto* object = static_cast<const ObjectHandle*>(luaL_testudata(l, index, objectClass));
    if (!object || !object->placed || object->tile.generation != generation ||
        objectIndex(tileSprites(object->tile.x, object->tile.y, object->tile.z), *object) < 0)
        return std::nullopt;
    return object->sprite;
}

std::optional<LuaGrid::WindowObject> LuaGrid::windowSprite(uint32_t sprite, int x, int y, int z)
{
    const bool north = tileProperty(sprite, "windowN").has_value();
    if (north || tileProperty(sprite, "windowW")) {
        const auto kind = tileProperty(sprite, "IsThumpable") ? WindowObjectKind::Thumpable : WindowObjectKind::Pane;
        return WindowObject{{x, y, z, north}, kind};
    }
    const bool northFrame = tileProperty(sprite, "WindowN") || tileProperty(sprite, "windowFN");
    if (northFrame || tileProperty(sprite, "WindowW") || tileProperty(sprite, "windowFW"))
        return WindowObject{{x, y, z, northFrame}, WindowObjectKind::Frame};
    return std::nullopt;
}

std::optional<LuaGrid::WindowObject> LuaGrid::windowObject(lua_State* l, int index)
{
    const auto* object = static_cast<const ObjectHandle*>(luaL_testudata(l, index, objectClass));
    if (!object || !image || object->tile.generation != generation || !object->placed)
        return std::nullopt;
    const auto& tile = object->tile;
    auto result = windowSprite(object->sprite, tile.x, tile.y, tile.z);
    if (result && objectIndex(tileSprites(tile.x, tile.y, tile.z), *object) >= 0)
        return result;
    return std::nullopt;
}

bool LuaGrid::isWindowObjectType(lua_State* l, int index, std::string_view type)
{
    if (eightELayout() && (type=="IsoDoor" || type=="IsoThumpable")) {
        const auto sprite=tileObjectSprite(l,index);
        if (!sprite) return false;
        if (type=="IsoDoor") return tileProperty(*sprite,"doorN") || tileProperty(*sprite,"doorW");
        return tileProperty(*sprite,"IsThumpable").has_value();
    }
    if ((!ef4Layout() && !eightELayout()) || (type != "IsoWindow" && type != "IsoWindowFrame" && type != "IsoThumpable"))
        return false;
    const auto object = windowObject(l, index);
    if (!object)
        return false;
    return (type == "IsoWindow" && object->kind == WindowObjectKind::Pane) ||
        (type == "IsoWindowFrame" && object->kind == WindowObjectKind::Frame) ||
        (type == "IsoThumpable" && object->kind == WindowObjectKind::Thumpable);
}

void LuaGrid::queuePlayerWindow(lua_State* l, int index, uint64_t world, bool frame)
{
    const auto window = windowObject(l, index);
    if (!window) {
        luaL_argerror(l, index, "expected a window or frame in the current world");
        return;
    }
    const auto& edge = window->edge;
    queueEf4PlayerWindow(world, edge.x, edge.y, edge.z, edge.north, frame);
}

void LuaGrid::pushWindowObject(lua_State* l, int squareIndex, int x, int y, int z, bool north, WindowObjectKind kind)
{
    const auto& sprites = tileSprites(x, y, z);
    for (size_t i = 0; i < sprites.size(); ++i) {
        const auto window = windowSprite(sprites[i], x, y, z);
        if (!window || window->kind != kind || window->edge.north != north)
            continue;
        if (kind == WindowObjectKind::Pane && ef4Layout() && !readEf4WindowState(context, x, y, z, north).present)
            break;
        pushTileObjects(l, x, y, z, squareIndex);
        pushObject(l, Tile{generation, x, y, z}, sprites, i, -1);
        lua_remove(l, -2);
        return;
    }
    lua_pushnil(l);
}

int LuaGrid::windowBetween(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& from = *static_cast<const LuaTileSquare*>(luaL_checkudata(l, 1, luaTileSquareClass));
    const auto* to = static_cast<const LuaTileSquare*>(luaL_testudata(l, 2, luaTileSquareClass));
    const auto query = static_cast<WindowLookup>(lua_tointeger(l, lua_upvalueindex(2)));
    const bool flag = query == WindowLookup::IsWindow || query == WindowLookup::Hoppable || query == WindowLookup::IsDoor;
    if (!world.image || !to || from.generation != world.generation || to->generation != world.generation ||
        from.z != to->z || std::abs(from.x - to->x) + std::abs(from.y - to->y) != 1) {
        if (flag) lua_pushboolean(l, false);
        else lua_pushnil(l);
        return 1;
    }
    if (query == WindowLookup::Hoppable) {
        lua_pushboolean(l, ef4HoppableBetween(world.context, from.x, from.y, from.z, to->x - from.x, to->y - from.y));
        return 1;
    }
    const int ownerIndex = from.x > to->x || from.y > to->y ? 1 : 2;
    const auto& owner = ownerIndex == 1 ? from : *to;
    const bool north = from.x == to->x;
    if (query == WindowLookup::IsDoor) {
        lua_pushboolean(l, ef4HasDoor(world.context, owner.x, owner.y, owner.z, north));
        return 1;
    }
    if (query == WindowLookup::IsWindow) {
        const auto& sprites = world.tileSprites(owner.x, owner.y, owner.z);
        const bool found = std::any_of(sprites.begin(), sprites.end(), [&](uint32_t sprite) {
            const auto window = world.windowSprite(sprite, owner.x, owner.y, owner.z);
            return window && window->edge.north == north;
        });
        lua_pushboolean(l, found);
        return 1;
    }
    const auto kind = query == WindowLookup::Pane ? WindowObjectKind::Pane :
        query == WindowLookup::Frame ? WindowObjectKind::Frame : WindowObjectKind::Thumpable;
    world.pushWindowObject(l, ownerIndex, owner.x, owner.y, owner.z, north, kind);
    return 1;
}

int LuaGrid::windowValue(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto query = static_cast<WindowQuery>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto window = world.windowObject(l, 1);
    if (!window) {
        if (query == WindowQuery::Attached) lua_pushnil(l);
        else lua_pushboolean(l, false);
        return 1;
    }

    const auto& edge = window->edge;
    if (query == WindowQuery::North) {
        lua_pushboolean(l, edge.north);
    } else if (query == WindowQuery::IsWindow) {
        lua_pushboolean(l, window->kind != WindowObjectKind::Frame);
    } else if (query == WindowQuery::Attached) {
        world.pushKnownSquare(l, edge.x, edge.y, edge.z);
        const auto square = lua_gettop(l);
        world.pushWindowObject(l, square, edge.x, edge.y, edge.z, edge.north, WindowObjectKind::Pane);
    } else if (query == WindowQuery::Climbable) {
        bool possible = false;
        if (const auto* zombie = world.zombieArgument(l, 2)) {
            possible = canEf4ZombieClimbWindow(world.image, world.context, *zombie, edge);
        } else if (!lua_isnoneornil(l, 2)) {
            world.localPlayer(l);
            if (lua_rawequal(l, 2, -1)) {
                possible = ef4LocalPlayerCanClimbWindow(world.image, world.context, edge.x, edge.y, edge.z,
                    edge.north, window->kind == WindowObjectKind::Frame);
            }
            lua_pop(l, 1);
        }
        lua_pushboolean(l, possible);
    } else {
        const auto state = readEf4WindowState(world.context, edge.x, edge.y, edge.z, edge.north);
        const bool result = query == WindowQuery::Open ? state.open :
            query == WindowQuery::Smashed ? state.smashed : state.barricaded;
        lua_pushboolean(l, result);
    }
    return 1;
}

int LuaGrid::squareEdge(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& from = *static_cast<const LuaTileSquare*>(luaL_checkudata(l, 1, luaTileSquareClass));
    const auto* to = static_cast<const LuaTileSquare*>(luaL_testudata(l, 2, luaTileSquareClass));
    const auto operation = static_cast<EdgeQuery>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto* image = world.tileImage();
    if (!image || !world.context || !to || from.generation != world.generation ||
        to->generation != world.generation || from.z != to->z ||
        std::abs(from.x - to->x) > 1 || std::abs(from.y - to->y) > 1) {
        lua_pushboolean(l, false);
        return 1;
    }
    if (from.x == to->x && from.y == to->y) {
        lua_pushboolean(l, operation == EdgeQuery::Reachable);
        return 1;
    }

    if (operation == EdgeQuery::Blocked) {
        lua_pushboolean(l, townBlockedBetween(image, world.context, from.x, from.y, to->x, to->y, from.z));
        return 1;
    }

    // Reachability (canReachTo) checks wall/door edges between tiles, not whether the
    // destination tile can be walked into (solid furniture containers like bookshelves,
    // counters, fridges and crates must be reachable from adjacent tiles).
    const auto structure = [&](int x, int y, bool north) {
        const auto tile = townTileSurface(image, x, y, from.z, world.context);
        if ((tile && (north ? tile->northBoundary : tile->westBoundary)) ||
            ef4HasDoor(world.context, x, y, from.z, north))
            return true;
        const char* const flags[] = {north ? "collideN" : "collideW", north ? "WallN" : "WallW", "WallNW",
            north ? "DoorWallN" : "DoorWallW", north ? "doorN" : "doorW"};
        const auto& sprites = world.tileSprites(x, y, from.z);
        return std::any_of(sprites.begin(), sprites.end(), [&](uint32_t sprite) {
            const auto window = world.windowSprite(sprite, x, y, from.z);
            return (window && window->edge.north == north) ||
                std::any_of(std::begin(flags), std::end(flags), [&](auto flag) { return world.tileProperty(sprite, flag); });
        });
    };
    const auto x = std::max(from.x, to->x);
    const auto y = std::max(from.y, to->y);
    const bool hasWest = from.x != to->x && (structure(x, from.y, false) ||
        (from.y != to->y && structure(x, to->y, false)));
    const bool hasNorth = from.y != to->y && (structure(from.x, y, true) ||
        (from.x != to->x && structure(to->x, y, true)));
    const bool walled = hasWest || hasNorth;
    lua_pushboolean(l, operation == EdgeQuery::Reachable ? !walled : walled);
    return 1;
}

int LuaGrid::squareTerrain(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto tile = objectTile(*static_cast<const LuaTileSquare*>(luaL_checkudata(l, 1, luaTileSquareClass)));
    const auto* image = world.tileImage();
    if (!image || !world.context || tile.generation != world.generation)
        return luaL_error(l, "This square belongs to an inactive world");
    const auto query = static_cast<TerrainQuery>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto surface = townTileSurface(image, tile.x, tile.y, tile.z, world.context);
    if (query == TerrainQuery::Solid || query == TerrainQuery::SolidTrans) {
        const bool solid = query == TerrainQuery::Solid;
        lua_pushboolean(l, (solid && surface && surface->solid) ||
            world.tileHasSpriteProperty(tile.x, tile.y, tile.z, solid ? "solid" : "solidtrans"));
        return 1;
    }
    if (query == TerrainQuery::Water) {
        lua_pushboolean(l, surface && surface->water);
        return 1;
    }
    if (query == TerrainQuery::Stairs || query == TerrainQuery::StairsNorth || query == TerrainQuery::StairsWest) {
        const auto kind = surface ? surface->stair : 0;
        lua_pushboolean(l, kind != 0 && (query == TerrainQuery::Stairs ||
            (query == TerrainQuery::StairsNorth ? kind <= 3 : kind >= 4)));
        return 1;
    }
    const auto& sprites = world.tileSprites(tile.x, tile.y, tile.z);
    if (query == TerrainQuery::Free || query == TerrainQuery::FreeOrMidair) {
        const bool occupancyRequested = lua_toboolean(l, 2) != 0;
        const bool occupied = occupancyRequested && world.hasTileOccupants(tile.x, tile.y, tile.z);
        const bool blocked = (surface && surface->solid) || std::any_of(sprites.begin(), sprites.end(), [&](uint32_t sprite) {
            const auto* properties = propertiesOf(world.spriteName(sprite));
            return properties && (properties->count("solid") || properties->count("solidtrans") ||
                properties->count("tree"));
        });
        const bool supported = (surface && surface->floor) || (query == TerrainQuery::FreeOrMidair &&
            (surface || de755TownChunkLoaded(world.image, tile.x / 8, tile.y / 8, world.context)));
        lua_pushboolean(l, !occupied && ((surface && surface->stair != 0) || (supported && !blocked)));
        return 1;
    }
    if (query == TerrainQuery::Floor) {
        const auto floor = std::find_if(sprites.begin(), sprites.end(),
            [&](uint32_t sprite) { return world.tileProperty(sprite, "solidfloor"); });
        if (floor == sprites.end()) {
            lua_pushnil(l);
        } else {
            world.pushTileObjects(l, tile.x, tile.y, tile.z);
            pushObject(l, tile, sprites, static_cast<size_t>(floor - sprites.begin()), -1);
            lua_remove(l, -2);
        }
        return 1;
    }

    Slope slope;
    for (const auto sprite : sprites) {
        slope = slopeOf(propertiesOf(world.spriteName(sprite)));
        if (slope.direction != '\0')
            break;
    }
    switch (query) {
    case TerrainQuery::Sloped: lua_pushboolean(l, slope.direction != '\0'); break;
    case TerrainQuery::Direction: pushDirection(l, slope.direction); break;
    case TerrainQuery::HeightMin: lua_pushnumber(l, slope.minimum / 100.f); break;
    case TerrainQuery::HeightMax: lua_pushnumber(l, slope.maximum / 100.f); break;
    case TerrainQuery::ApparentZ: {
        const double x = luaL_checknumber(l, 2);
        const double y = luaL_checknumber(l, 3);
        luaL_argcheck(l, std::isfinite(x), 2, "finite local coordinate required");
        luaL_argcheck(l, std::isfinite(y), 3, "finite local coordinate required");
        const float localX = static_cast<float>(std::clamp(x, 0., 1.));
        const float localY = static_cast<float>(std::clamp(y, 0., 1.));
        float height = static_cast<float>(tile.z);
        if (surface && surface->stair != 0)
            height = townTileApparentZ(world.image, tile.x, tile.y, tile.z, localX, localY, world.context);
        else if (slope.direction != '\0')
            height += slopeHeight(slope, localX, localY);
        else if (world.tileHasSpriteProperty(tile.x, tile.y, tile.z, "FloorHeightOneThird"))
            height += 1.f / 3.f;
        else if (world.tileHasSpriteProperty(tile.x, tile.y, tile.z, "FloorHeightTwoThirds"))
            height += 2.f / 3.f;
        lua_pushnumber(l, height);
        break;
    }
    default: return 0;
    }
    return 1;
}

std::string_view LuaGrid::spriteName(uint32_t id)
{
    const auto synthetic = syntheticSpriteNames.find(id);
    if (synthetic != syntheticSpriteNames.end())
        return synthetic->second;
    const auto cached = spriteNames.find(id);
    if (cached != spriteNames.end())
        return cached->second;
    const auto* game = image ? image : reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    // Copy names in one native read. A first town survey can otherwise query
    // the same two heap regions for hundreds of different uncached sprites.
    if (eightELayout() && spriteNames.empty()) {
        const ReadableScope memory;
        const auto count = townSpriteNameCount(game);
        spriteNames.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto name = de755SpriteName(game, i);
            if (!name.empty()) spriteNames.try_emplace(i, name);
        }
        if (const auto found = spriteNames.find(id); found != spriteNames.end())
            return found->second;
    }
    const auto name = de755SpriteName(game, id);
    if (name.empty())
        return {};
    return spriteNames.emplace(id, name).first->second;
}

int LuaGrid::tileObjectList(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& list = *static_cast<const TileList*>(luaL_checkudata(l, 1, listClass));
    const auto& tile = list.tile;
    if (!world.tileImage() || tile.generation != world.generation)
        return luaL_error(l, "The object list belongs to a world that is no longer active");

    const auto& sprites = world.tileSprites(tile.x, tile.y, tile.z);
    const auto isSpecial = [&](size_t index) {
        const auto id = sprites[index];
        if (world.tileProperty(id, "doorN") || world.tileProperty(id, "doorW") ||
            world.tileProperty(id, "windowN") || world.tileProperty(id, "windowW"))
            return true;
        peekObjectModData(l, persistenceKey(tile, id, world.spriteName(id), spriteOccurrence(sprites, id, index), true));
        bool special = false;
        if (lua_istable(l, -1)) {
            lua_getfield(l, -1, "special");
            special = lua_toboolean(l, -1) != 0;
            lua_pop(l, 1);
        }
        lua_pop(l, 1);
        return special;
    };
    const auto operation = static_cast<ListMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    if (operation == ListMethod::Contains) {
        const auto* object = static_cast<const ObjectHandle*>(luaL_testudata(l, 2, objectClass));
        const auto index = object && sameTile(object->tile, tile) ? objectIndex(sprites, *object) : -1;
        const bool found = object ? index >= 0 && (!list.special || isSpecial(static_cast<size_t>(index))) :
            !list.special && world.inventory->worldObjectIndex(l, 2, tile.x, tile.y, tile.z) >= 0;
        lua_pushboolean(l, found);
        return 1;
    }

    if (list.special) {
        const auto index = operation == ListMethod::Get ? luaL_checkinteger(l, 2) : -1;
        int64_t count = 0;
        for (size_t i = 0; i < sprites.size(); ++i) {
            if (!isSpecial(i))
                continue;
            if (count++ == index) {
                pushObject(l, tile, sprites, i);
                return 1;
            }
        }
        if (operation == ListMethod::Get)
            return luaL_argerror(l, 2, "list index out of bounds");
        if (operation == ListMethod::Size)
            lua_pushinteger(l, count);
        else
            lua_pushboolean(l, count == 0);
        return 1;
    }

    const auto staticCount = static_cast<int64_t>(sprites.size());
    switch (operation) {
        case ListMethod::Size:
            lua_pushinteger(l, staticCount + world.inventory->worldObjectCount(tile.x, tile.y, tile.z));
            break;
        case ListMethod::Empty:
            lua_pushboolean(l, staticCount == 0 && world.inventory->worldObjectCount(tile.x, tile.y, tile.z) == 0);
            break;
        case ListMethod::Get: {
            const auto index = luaL_checkinteger(l, 2);
            if (index < 0)
                return luaL_argerror(l, 2, "list index out of bounds");
            if (index < staticCount)
                pushObject(l, tile, sprites, static_cast<size_t>(index));
            else if (!world.inventory->pushWorldObjectAt(l, tile.x, tile.y, tile.z, index - staticCount))
                return luaL_argerror(l, 2, "list index out of bounds");
            break;
        }
        case ListMethod::Contains: break;
    }
    return 1;
}

void LuaGrid::invalidateTile(int x, int y, int z) noexcept
{
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const Tile adjacent{generation, x + dx, y + dy, z};
            if (hasSquare(adjacent))
                tileStacks.erase(tileKey(adjacent.x, adjacent.y, adjacent.z));
        }
    }
}

bool LuaGrid::editTileObject(lua_State* l, int objectIndexInLua, int listIndex, uint32_t sprite, bool special)
{
    objectIndexInLua = lua_absindex(l, objectIndexInLua);
    listIndex = lua_absindex(l, listIndex);
    auto& object = *static_cast<ObjectHandle*>(luaL_checkudata(l, objectIndexInLua, objectClass));
    const auto& tile = static_cast<const TileList*>(luaL_checkudata(l, listIndex, listClass))->tile;
    if (object.tile.generation != generation || tile.generation != generation ||
        (object.placed && !sameTile(object.tile, tile)))
        return false;

    const auto& before = tileSprites(tile.x, tile.y, tile.z);
    const int64_t index = object.placed ? objectIndex(before, object) : static_cast<int64_t>(before.size());
    if (index < 0)
        return false;
    const auto old = object.placed ? object.sprite : noSprite;
    if (old == sprite) {
        if (special && object.placed && canEdit(image, context, tile)) {
            pushObjectModData(l, persistenceKey(tile, old, spriteName(old), object.occurrence, true));
            lua_pushboolean(l, true);
            lua_setfield(l, -2, "special");
            lua_pop(l, 1);
        }
        return object.placed;
    }
    if (!canEdit(image, context, tile) || (object.placed && object.occurrence != 0))
        return false;
    if (sprite != noSprite && (spriteName(sprite).empty() || tileProperty(sprite, "container")))
        return false;
    if (old != noSprite && (tileProperty(old, "container") ||
        de755TownContainerSlot(image, tile.x, tile.y, tile.z, old, object.occurrence, context)))
        return false;

    const auto oldName = old == noSprite ? std::string_view{} : spriteName(old);
    const auto newName = sprite == noSprite ? std::string_view{} : spriteName(sprite);
    const uint32_t oldCount = old == noSprite ? 0 : spriteOccurrence(before, old, before.size());
    const uint32_t newCount = sprite == noSprite ? 0 : spriteOccurrence(before, sprite, before.size());
    const uint32_t occurrence = sprite == noSprite ? 0 : spriteOccurrence(before, sprite, static_cast<size_t>(index));
    const auto oldDataKey = persistenceKey(tile, old, oldName, object.occurrence, false);
    const auto oldMetadataKey = persistenceKey(tile, old, oldName, object.occurrence, true);
    const auto newDataKey = persistenceKey(tile, sprite, newName, occurrence, false);
    const auto newMetadataKey = persistenceKey(tile, sprite, newName, occurrence, true);
    if (object.placed) {
        peekObjectModData(l, oldDataKey);
        peekObjectModData(l, oldMetadataKey);
    } else {
        lua_getiuservalue(l, objectIndexInLua, detachedData);
        pushDetachedTable(l, objectIndexInLua, detachedMetadata);
        lua_pushboolean(l, special);
        lua_setfield(l, -2, "special");
    }
    const int data = lua_absindex(l, -2);
    const int metadata = lua_absindex(l, -1);
    lua_getiuservalue(l, listIndex, objectCache);
    const int cache = lua_absindex(l, -1);

    using TownEdit = void (*)(int64_t, int64_t, int64_t, int64_t, int64_t, void*);
    const auto edit = reinterpret_cast<TownEdit>(image + (fiveAcLayout() ? fiveAcTownEditRva : townEditRva));
    edit(tile.x, tile.y, tile.z, old == noSprite ? -1 : static_cast<int64_t>(old),
        sprite == noSprite ? -1 : static_cast<int64_t>(sprite), context);
    invalidateTile(tile.x, tile.y, tile.z);

    if (object.placed) {
        removeObjectModData(l, oldDataKey);
        removeObjectModData(l, oldMetadataKey);
        lua_pushnil(l);
        lua_rawseti(l, cache, objectKey(old, object.occurrence));
        for (uint32_t from = 1; from < oldCount; ++from)
            relocateOccurrence(l, cache, tile, old, oldName, from, from - 1);
    }
    if (sprite == noSprite) {
        object.tile = {generation, -1, -1, 0};
        object.placed = false;
        object.occurrence = 0;
        lua_pushnil(l);
        lua_setiuservalue(l, objectIndexInLua, owningList);
        lua_pushvalue(l, data);
        lua_setiuservalue(l, objectIndexInLua, detachedData);
        lua_pushvalue(l, metadata);
        lua_setiuservalue(l, objectIndexInLua, detachedMetadata);
    } else {
        for (uint32_t to = newCount; to > occurrence; --to)
            relocateOccurrence(l, cache, tile, sprite, newName, to - 1, to);
        setObjectModData(l, newDataKey, data);
        setObjectModData(l, newMetadataKey, metadata);
        object = {tile, sprite, occurrence, true};
        lua_pushvalue(l, listIndex);
        lua_setiuservalue(l, objectIndexInLua, owningList);
        lua_pushvalue(l, objectIndexInLua);
        lua_rawseti(l, cache, objectKey(sprite, occurrence));
        for (const int slot : {detachedData, detachedMetadata}) {
            lua_pushnil(l);
            lua_setiuservalue(l, objectIndexInLua, slot);
        }
    }
    lua_pop(l, 3);
    return true;
}

int LuaGrid::tileObjectNew(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    int squareArg = 1;
    auto* square = static_cast<const LuaTileSquare*>(luaL_testudata(l, squareArg, luaTileSquareClass));
    if (!square) {
        squareArg = 2;
        square = static_cast<const LuaTileSquare*>(luaL_testudata(l, squareArg, luaTileSquareClass));
    }
    Tile tile{world.generation, -1, -1, 0};
    uint32_t id = noSprite;
    int name = 0;
    if (square) {
        tile = objectTile(*square);
        if (!hasSquare(tile) || tile.generation != world.generation)
            return luaL_argerror(l, squareArg, "the square belongs to a different world");
        if (!lua_isnoneornil(l, squareArg + 1)) {
            const auto sprite = world.spriteArgument(l, squareArg + 1);
            if (!sprite) {
                lua_pushnil(l);
                return 1;
            }
            id = *sprite;
        }
        if (squareArg == 1 && lua_type(l, 3) == LUA_TSTRING)
            name = 3;
    }
    newObject(l, tile, id, 0, false);
    if (name) {
        pushDetachedTable(l, -1, detachedMetadata);
        lua_pushvalue(l, name);
        lua_setfield(l, -2, "name");
        lua_pop(l, 1);
    }
    return 1;
}

int LuaGrid::mutateTileSquare(lua_State* l)
{
    const int arguments = lua_gettop(l);
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& square = *static_cast<const LuaTileSquare*>(luaL_checkudata(l, 1, luaTileSquareClass));
    const auto tile = objectTile(square);
    if (!world.image || tile.generation != world.generation)
        return luaL_error(l, "The grid square belongs to a world that is no longer active");
    const auto operation = static_cast<SquareMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    if (operation == SquareMethod::Recalc) {
        world.invalidateTile(tile.x, tile.y, tile.z);
        return 0;
    }
    world.pushTileObjects(l, tile.x, tile.y, tile.z);
    const int list = lua_absindex(l, -1);
    if (operation == SquareMethod::SpecialObjects) {
        auto* value = static_cast<TileList*>(lua_newuserdatauv(l, sizeof(TileList), 2));
        *value = {tile, true};
        luaL_setmetatable(l, listClass);
        lua_pushvalue(l, 1);
        lua_setiuservalue(l, -2, 1);
        lua_getiuservalue(l, list, objectCache);
        lua_setiuservalue(l, -2, objectCache);
        return 1;
    }
    const auto& sprites = world.tileSprites(tile.x, tile.y, tile.z);
    if (operation == SquareMethod::AddNamed || operation == SquareMethod::AddFloor) {
        const auto id = world.spriteArgument(l, 2);
        if (!id || (operation == SquareMethod::AddFloor && !world.tileProperty(*id, "solidfloor"))) {
            lua_pushnil(l);
            return 1;
        }
        const auto existing = operation == SquareMethod::AddFloor ?
            std::find_if(sprites.begin(), sprites.end(), [&](uint32_t sprite) { return world.tileProperty(sprite, "solidfloor"); }) :
            sprites.end();
        if (existing == sprites.end())
            newObject(l, tile, *id, 0, false);
        else
            pushObject(l, tile, sprites, static_cast<size_t>(existing - sprites.begin()), list);
        if (!world.editTileObject(l, -1, list, *id))
            lua_pushnil(l);
        else if (operation == SquareMethod::AddNamed && world.mapObjects)
            world.mapObjects->tileAdded(l, world, tile.x, tile.y, tile.z);
        return 1;
    }
    auto* object = static_cast<ObjectHandle*>(luaL_testudata(l, 2, objectClass));
    if (operation == SquareMethod::Remove) {
        const auto index = object && sameTile(object->tile, tile) ? objectIndex(sprites, *object) : -1;
        lua_pushinteger(l, index >= 0 && world.editTileObject(l, 2, list, noSprite) ? index : -1);
        return 1;
    }
    if (!object)
        return luaL_argerror(l, 2, "expected a tile IsoObject");
    const auto index = arguments < 3 || lua_isnil(l, 3) ? -1 : luaL_checkinteger(l, 3);
    if (index != -1 && index != static_cast<lua_Integer>(sprites.size()))
        return luaL_argerror(l, 3, "the fork appends tile objects to the square");
    if (object->sprite == noSprite || !world.editTileObject(l, 2, list, object->sprite, operation == SquareMethod::AddSpecial))
        return luaL_error(l, "The fork cannot place this tile object at the requested square");
    return 0;
}

int LuaGrid::tileObjectValue(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    auto& object = *static_cast<ObjectHandle*>(luaL_checkudata(l, 1, objectClass));
    const auto& tile = object.tile;
    if (tile.generation != world.generation || (object.placed && !world.tileImage()))
        return luaL_error(l, "The tile object belongs to a world that is no longer active");

    const auto operation = static_cast<ObjectMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (operation) {
        case ObjectMethod::Sprite:
        case ObjectMethod::Properties:
            if (!world.spriteName(object.sprite).empty())
                pushSprite(l, operation == ObjectMethod::Sprite ? spriteClass : propertiesClass, object.sprite);
            else
                lua_pushnil(l);
            break;
        case ObjectMethod::Index:
            lua_pushinteger(l, object.placed ? objectIndex(world.tileSprites(tile.x, tile.y, tile.z), object) : -1);
            break;
        case ObjectMethod::Square:
            if (hasSquare(tile) && (!object.placed || objectIndex(world.tileSprites(tile.x, tile.y, tile.z), object) >= 0))
                world.pushKnownSquare(l, tile.x, tile.y, tile.z);
            else
                lua_pushnil(l);
            break;
        case ObjectMethod::Container:
        case ObjectMethod::ContainerCount:
        case ObjectMethod::IndexedContainer: {
            const auto slot = object.placed && objectIndex(world.tileSprites(tile.x, tile.y, tile.z), object) >= 0
                ? de755TownContainerSlot(world.tileImage(), tile.x, tile.y, tile.z, object.sprite, object.occurrence, world.context)
                : std::nullopt;
            if (operation == ObjectMethod::ContainerCount) {
                lua_pushinteger(l, slot ? nativeTownContainerCount(world.tileImage(), tile.x, tile.y, tile.z, *slot, object.sprite) : 0);
                break;
            }
            const auto index = operation == ObjectMethod::IndexedContainer ? luaL_checkinteger(l, 2) : 0;
            if (slot && (index == 0 || ((bridgeLayout() || eightELayout()) && index == 1))) {
                const auto display = world.tileProperty(object.sprite, "container").value_or(std::string_view{});
                world.inventory->pushTownContainer(l, tile.x, tile.y, tile.z, *slot, object.sprite, index == 1, 1, display);
            } else {
                lua_pushnil(l);
            }
            break;
        }
        case ObjectMethod::ModData: {
            if (object.placed)
                pushObjectModData(l, persistenceKey(tile, object.sprite, world.spriteName(object.sprite), object.occurrence, false));
            else
                pushDetachedTable(l, 1, detachedData);
            break;
        }
        case ObjectMethod::HasModData: {
            if (object.placed)
                peekObjectModData(l, persistenceKey(tile, object.sprite, world.spriteName(object.sprite), object.occurrence, false));
            else
                lua_getiuservalue(l, 1, detachedData);
            const bool present = modDataTableHasEntries(l, -1);
            lua_pop(l, 1);
            lua_pushboolean(l, present);
            break;
        }
        case ObjectMethod::X: lua_pushinteger(l, tile.x); break;
        case ObjectMethod::Y: lua_pushinteger(l, tile.y); break;
        case ObjectMethod::Z: lua_pushinteger(l, tile.z); break;
        case ObjectMethod::Name:
            if (object.placed)
                peekObjectModData(l, persistenceKey(tile, object.sprite, world.spriteName(object.sprite), object.occurrence, true));
            else
                lua_getiuservalue(l, 1, detachedMetadata);
            if (lua_istable(l, -1)) {
                lua_getfield(l, -1, "name");
                lua_remove(l, -2);
            }
            break;
        case ObjectMethod::SetName: {
            const bool clear = lua_isnoneornil(l, 2);
            if (!clear)
                luaL_checktype(l, 2, LUA_TSTRING);
            if (object.placed)
                pushObjectModData(l, persistenceKey(tile, object.sprite, world.spriteName(object.sprite), object.occurrence, true));
            else
                pushDetachedTable(l, 1, detachedMetadata);
            if (clear)
                lua_pushnil(l);
            else
                lua_pushvalue(l, 2);
            lua_setfield(l, -2, "name");
            return 0;
        }
        case ObjectMethod::TextureName: {
            const auto sprite = world.spriteName(object.sprite);
            if (!sprite.empty())
                lua_pushlstring(l, sprite.data(), sprite.size());
            else
                lua_pushnil(l);
            break;
        }
        case ObjectMethod::TypeName:
            lua_pushliteral(l, "IsoObject");
            break;
        case ObjectMethod::SetSquare: {
            Tile target{world.generation, -1, -1, 0};
            if (!lua_isnoneornil(l, 2)) {
                target = objectTile(*static_cast<const LuaTileSquare*>(luaL_checkudata(l, 2, luaTileSquareClass)));
                if (!hasSquare(target) || target.generation != world.generation)
                    return luaL_argerror(l, 2, "the square belongs to a different world");
            }
            if (object.placed && !sameTile(tile, target))
                return luaL_error(l, "A placed tile object must be removed before changing its square");
            object.tile = target;
            return 0;
        }
        case ObjectMethod::SetSprite: {
            const auto sprite = world.spriteArgument(l, 2);
            if (!sprite)
                return luaL_argerror(l, 2, "unknown tile sprite");
            if (!object.placed)
                object.sprite = *sprite;
            else {
                lua_getiuservalue(l, 1, owningList);
                if (!world.editTileObject(l, 1, -1, *sprite))
                    return luaL_error(l, "The fork cannot replace this tile object's sprite");
            }
            return 0;
        }
        case ObjectMethod::Remove:
            if (object.placed) {
                lua_getiuservalue(l, 1, owningList);
                if (!world.editTileObject(l, 1, -1, noSprite))
                    return luaL_error(l, "The fork cannot remove this tile object");
            }
            return 0;
        case ObjectMethod::AddWorld:
            if (!object.placed && hasSquare(tile) && object.sprite != noSprite) {
                world.pushKnownSquare(l, tile.x, tile.y, tile.z);
                world.pushTileObjects(l, tile.x, tile.y, tile.z, -1);
                if (!world.editTileObject(l, 1, -1, object.sprite))
                    return luaL_error(l, "The fork cannot place this tile object");
            }
            return 0;
        case ObjectMethod::PublishSprite:
            if (ef4Layout() && object.placed && networkRole() == NetworkRole::Server && canEdit(world.image, world.context, tile) &&
                objectIndex(world.tileSprites(tile.x, tile.y, tile.z), object) >= 0) {
                using Transmit = void (*)(int32_t, int32_t, int32_t, uint32_t, uint32_t, void*);
                const auto publish = reinterpret_cast<Transmit>(world.image + 0x306d70);
                publish(tile.x, tile.y, tile.z, object.sprite, object.sprite, world.context);
            }
            return 0;
    }
    return 1;
}

int LuaGrid::tileFluidValue(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto method = static_cast<FluidMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    const int arguments = lua_gettop(l);
    const auto* image = world.tileImage();
    int owner = 1;
    if (method >= FluidMethod::Amount) {
        luaL_checkudata(l, 1, fluidContainerClass);
        lua_getiuservalue(l, 1, 1);
        owner = lua_absindex(l, -1);
    }
    const auto& object = *static_cast<const ObjectHandle*>(luaL_checkudata(l, owner, objectClass));
    const auto& tile = object.tile;
    if (tile.generation != world.generation || (object.placed && !image))
        return luaL_error(l, "This fluid object belongs to an inactive world");

    WorldFluidObject native{tile.x, tile.y, static_cast<int8_t>(tile.z), {}, object.sprite};
    std::optional<NativeWorldFluid> fluid;
    if (object.placed && hasSquare(tile) && networkRole() == NetworkRole::Standalone) {
        const auto& sprites = world.tileSprites(tile.x, tile.y, tile.z);
        const auto index = objectIndex(sprites, object);
        // The native save uses one vessel per square. Use the first eligible object in its sprite stack.
        if (index >= 0 && std::none_of(sprites.begin(), sprites.begin() + index, [&](uint32_t id) {
                auto earlier = native;
                earlier.sprite = id;
                return hasNativeWorldFluid(image, earlier);
            }))
            fluid = nativeWorldFluid(image, native, world.context);
    }
    if (!fluid) {
        if (method == FluidMethod::Container)
            lua_pushnil(l);
        else if (method == FluidMethod::Tainted)
            lua_pushboolean(l, false);
        else if (method == FluidMethod::ObjectAmount || method == FluidMethod::ObjectCapacity)
            lua_pushnumber(l, 0);
        else
            return luaL_error(l, "This tile has no active native fluid container");
        return 1;
    }
    switch (method) {
        case FluidMethod::Container:
            if (lua_getiuservalue(l, owner, objectFluid) == LUA_TUSERDATA)
                return 1;
            lua_pop(l, 1);
            lua_newuserdatauv(l, 0, 1);
            luaL_setmetatable(l, fluidContainerClass);
            lua_pushvalue(l, owner);
            lua_setiuservalue(l, -2, 1);
            lua_pushvalue(l, -1);
            lua_setiuservalue(l, owner, objectFluid);
            return 1;
        case FluidMethod::ObjectAmount:
        case FluidMethod::Amount:
            lua_pushnumber(l, fluid->amount());
            return 1;
        case FluidMethod::ObjectCapacity:
        case FluidMethod::Capacity:
            lua_pushnumber(l, fluid->capacity());
            return 1;
        case FluidMethod::Tainted:
            lua_pushboolean(l, fluid->contains(nativeFluidId(image, "TaintedWater")));
            return 1;
        case FluidMethod::IsEmpty:
            lua_pushboolean(l, fluid->amount() <= 0.f);
            return 1;
        case FluidMethod::Contains:
            lua_pushboolean(l, fluid->contains(nativeFluidId(image, luaL_checkstring(l, 2))));
            return 1;
        default: break;
    }

    const auto metadata = persistenceKey(tile, object.sprite, world.spriteName(object.sprite), object.occurrence, true);
    bool locked = fluid->inputLocked();
    peekObjectModData(l, metadata);
    if (lua_istable(l, -1)) {
        if (lua_getfield(l, -1, "fluidInputLocked") == LUA_TBOOLEAN)
            locked = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
    if (method == FluidMethod::Locked) {
        lua_pushboolean(l, locked);
        return 1;
    }
    if (method == FluidMethod::SetLocked) {
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        const bool value = lua_toboolean(l, 2) != 0;
        if (value != locked) {
            pushObjectModData(l, metadata);
            if (value == fluid->inputLocked())
                lua_pushnil(l);
            else
                lua_pushboolean(l, value);
            lua_setfield(l, -2, "fluidInputLocked");
        }
        return 0;
    }

    const float before = fluid->amount();
    bool notify = true;
    if (method == FluidMethod::Empty) {
        notify = arguments < 2 || lua_toboolean(l, 2) != 0;
        if (!emptyNativeWorldFluid(image, native, *fluid, world.context))
            return luaL_error(l, "Native fluid could not be emptied");
    } else {
        const auto type = nativeFluidId(image, luaL_checkstring(l, 2));
        const auto amount = static_cast<float>(luaL_checknumber(l, 3));
        if (!addNativeWorldFluid(image, native, *fluid, type, amount, locked, world.context))
            return 0;
    }
    if (notify && before != fluid->amount()) {
        lua_getglobal(l, "triggerEvent");
        if (lua_isfunction(l, -1)) {
            lua_pushliteral(l, "OnWaterAmountChange");
            lua_pushvalue(l, owner);
            lua_pushnumber(l, before);
            lua_call(l, 3, 0);
        } else {
            lua_pop(l, 1);
        }
    }
    return 0;
}

std::optional<std::string_view> LuaGrid::tileProperty(uint32_t sprite, std::string_view key)
{
    const auto edits = spritePropertyEdits.find(sprite);
    if (edits != spritePropertyEdits.end()) {
        const auto property = edits->second.find(key);
        if (property != edits->second.end())
            return property->second;
    }
    const auto* properties = propertiesOf(spriteName(sprite));
    if (!properties)
        return std::nullopt;
    const auto property = properties->find(key);
    if (property == properties->end())
        return std::nullopt;
    return property->second;
}

bool LuaGrid::tileHasSpriteProperty(int x, int y, int z, std::string_view key)
{
    const auto& sprites = tileSprites(x, y, z);
    return std::any_of(sprites.begin(), sprites.end(), [&](uint32_t sprite) { return tileProperty(sprite, key); });
}

bool spriteHasTileProperty(const unsigned char* image, uint32_t sprite, std::string_view key)
{
    const auto name = de755SpriteName(image, sprite);
    if (name.empty())
        return false;
    const auto* properties = propertiesOf(name);
    return properties && properties->find(key) != properties->end();
}

int LuaGrid::spriteSlope(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& sprite = *static_cast<const SpriteHandle*>(luaL_checkudata(l, 1, propertiesClass));
    const auto slope = slopeOf(propertiesOf(world.spriteName(sprite.id)));
    const auto query = static_cast<TerrainQuery>(lua_tointeger(l, lua_upvalueindex(2)));
    if (query == TerrainQuery::Direction)
        pushDirection(l, slope.direction);
    else
        lua_pushinteger(l, query == TerrainQuery::HeightMin ? slope.minimum : slope.maximum);
    return 1;
}

unsigned char LuaGrid::walkFlags(int x, int y, int z)
{
    auto& cached = tileStacks[tileKey(x, y, z)];
    if (cached.walkFlags)
        return *cached.walkFlags;
    if (!solidFloor(x, y, z)) {
        cached.walkFlags = Blocked;
        return Blocked;
    }
    unsigned char flags = 0;
    for (const auto sprite : tileSprites(x, y, z)) {
        const auto [entry, inserted] = spriteWalkFlags.try_emplace(sprite, uint8_t{});
        if (inserted) {
            if (tileProperty(sprite, "solid") || tileProperty(sprite, "solidtrans"))
                entry->second |= Blocked;
            if (tileProperty(sprite, "collideN"))
                entry->second |= NorthWall;
            if (tileProperty(sprite, "collideW"))
                entry->second |= WestWall;
        }
        flags |= entry->second;
    }
    cached.walkFlags = flags;
    return flags;
}

std::optional<uint32_t> LuaGrid::spriteId(std::string_view name)
{
    const auto synthetic = syntheticSpriteIds.find(std::string(name));
    if (synthetic != syntheticSpriteIds.end())
        return synthetic->second;
    const auto* game = image ? image : reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto count = townSpriteNameCount(game);
    if (count != spriteIdCount) {
        const ReadableScope memory;
        spriteIds.clear();
        spriteNames.clear();
        spriteIds.reserve(count);
        spriteNames.reserve(count);
        for (uint32_t id = 0; id < count; ++id) {
            const auto sprite = de755SpriteName(game, id);
            if (!sprite.empty()) spriteNames.try_emplace(id, sprite);
            if (!sprite.empty() && sprite.rfind("__pzre_reserved_tile_", 0) != 0)
                spriteIds.try_emplace(std::string(sprite), id);
        }
        spriteIdCount = count;
    }
    const auto id = spriteIds.find(std::string(name));
    return id == spriteIds.end() ? std::nullopt : std::optional<uint32_t>(id->second);
}

std::optional<uint32_t> LuaGrid::spriteArgument(lua_State* l, int argument)
{
    if (const auto* sprite = static_cast<const SpriteHandle*>(luaL_testudata(l, argument, spriteClass)))
        return !spriteName(sprite->id).empty() ? std::optional<uint32_t>(sprite->id) : std::nullopt;
    if (lua_type(l, argument) != LUA_TSTRING)
        return std::nullopt;
    size_t length = 0;
    const auto* text = lua_tolstring(l, argument, &length);
    return spriteId(std::string_view(text, length));
}

int LuaGrid::addSprite(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const int nameIndex = lua_istable(l, 1) ? 2 : 1;
    size_t length = 0;
    const char* text = luaL_checklstring(l, nameIndex, &length);
    const std::string name(text, length);
    const auto existing = world.spriteId(name);
    auto id = existing ? *existing : world.nextSyntheticSprite;
    if (!existing && lua_isinteger(l,nameIndex+1)) {
        const auto requested=lua_tointeger(l,nameIndex+1);
        if (requested<0 || static_cast<uint64_t>(requested)<world.spriteIdCount || requested>UINT32_MAX ||
            world.syntheticSpriteNames.count(static_cast<uint32_t>(requested))) {
            lua_pushnil(l);
            return 1;
        }
        id=static_cast<uint32_t>(requested);
    } else if (!existing) {
        while (world.syntheticSpriteNames.count(world.nextSyntheticSprite)) ++world.nextSyntheticSprite;
        id=world.nextSyntheticSprite++;
    }
    if (!existing) {
        world.syntheticSpriteIds.emplace(name, id);
        world.syntheticSpriteNames.emplace(id, name);
    }
    pushSprite(l, spriteClass, id);
    return 1;
}

int LuaGrid::spriteByName(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const int argument=lua_istable(l,1) ? 2 : 1;
    auto id=world.spriteArgument(l,argument);
    if (lua_isinteger(l,argument)) {
        const auto value=lua_tointeger(l,argument);
        if (value>=0 && value<=UINT32_MAX && !world.spriteName(static_cast<uint32_t>(value)).empty())
            id=static_cast<uint32_t>(value);
    }
    if (id)
        pushSprite(l, spriteClass, *id);
    else
        lua_pushnil(l);
    return 1;
}

int LuaGrid::spriteManager(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &spriteManagerKey);
    return 1;
}

int LuaGrid::spriteValue(lua_State* l)
{
    auto& world = *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto* sprite = static_cast<const SpriteHandle*>(luaL_testudata(l, 1, spriteClass));
    if (!sprite)
        sprite = static_cast<const SpriteHandle*>(luaL_checkudata(l, 1, propertiesClass));
    const auto operation = static_cast<SpriteMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    if (operation == SpriteMethod::Name) {
        const auto name = world.spriteName(sprite->id);
        lua_pushlstring(l, name.data(), name.size());
    } else if (operation == SpriteMethod::SetName) {
        size_t length = 0;
        const char* text = luaL_checklstring(l, 2, &length);
        std::string name(text, length);
        if (eightELayout()) {
            auto current=world.syntheticSpriteNames.find(sprite->id);
            if (current==world.syntheticSpriteNames.end() || current->second==name || world.spriteId(name)) return 0;
            world.syntheticSpriteIds.erase(current->second);
        }
        world.syntheticSpriteNames.insert_or_assign(sprite->id, name);
        world.syntheticSpriteIds.insert_or_assign(std::move(name), sprite->id);
        return 0;
    } else if (operation == SpriteMethod::SetProperty) {
        std::string key = lua_type(l, 2) == LUA_TSTRING ? std::string(lua_tostring(l, 2)) : std::string(checkIsoFlag(l, 2));
        std::string value = "true";
        if (lua_type(l, 3) == LUA_TSTRING)
            value = lua_tostring(l, 3);
        else if (lua_isboolean(l, 3))
            value = lua_toboolean(l, 3) ? "true" : "false";
        else if (lua_type(l, 3) == LUA_TNUMBER)
            value = std::to_string(lua_tonumber(l, 3));
        world.spritePropertyEdits[sprite->id].insert_or_assign(std::move(key), std::move(value));
        return 0;
    } else if (operation == SpriteMethod::Properties) {
        pushSprite(l, propertiesClass, sprite->id);
    } else if (operation == SpriteMethod::Id) {
        lua_pushinteger(l, sprite->id);
    } else {
        const auto key = lua_type(l, 2) == LUA_TSTRING ? std::string_view(lua_tostring(l, 2)) : checkIsoFlag(l, 2);
        const auto value = world.tileProperty(sprite->id, key);
        if (operation == SpriteMethod::HasProperty)
            lua_pushboolean(l, value.has_value());
        else if (value)
            lua_pushlstring(l, value->data(), value->size());
        else
            lua_pushnil(l);
    }
    return 1;
}
}

#include "lua_grid.hpp"
#include "runtime.hpp"
#include "fish_school.hpp"
#include "lua_animals.hpp"
#include "lua_array_list.hpp"
#include "lua_inventory.hpp"
#include "lua_mod_data.hpp"
#include "lua_registries.hpp"
#include "lua_tile_objects.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pzre {
namespace {
// The native terrain collision lookup used to find the support under the local player.
constexpr uintptr_t tileFloor = 0x6f1550;
constexpr int chunkWidth = 8;
inline int chunksPerAxis() noexcept { return worldChunkAxis(); }
inline int mapEdge() noexcept { return worldTileLimit(); }
constexpr const char* squareClass = luaTileSquareClass;
constexpr const char* corpseClass = "pzre.IsoDeadBody";
char cellKey;
char cellDragKey;
char worldKey;

enum LocationKind { Room, RoomDef, Building, BuildingDef, RoomList, Chunk };
constexpr const char* locationClasses[] = {
    "pzre.IsoRoom", "pzre.RoomDef", "pzre.IsoBuilding", "pzre.BuildingDef", "pzre.RoomList", "pzre.IsoChunk"
};

using Square = LuaTileSquare;

struct LocationHandle {
    int64_t generation;
    int32_t id;
};

struct CorpseHandle {
    int64_t generation;
    uint32_t id;
};

enum class CorpseProperty { Id, Square, Container, Female, Animal, X, Y, Z, Sprite };

LuaGrid& api(lua_State* l)
{
    return *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
}

bool townGridReadsAvailable() noexcept
{
    return townFrameLayout() || f95Layout() || eightELayout();
}

const Square& checkedSquare(lua_State* l, const unsigned char* image, int64_t generation)
{
    const auto& square = *static_cast<const Square*>(luaL_checkudata(l, 1, squareClass));
    if (generation != square.generation || (!image && (nativeLayout() || townGridReadsAvailable())))
        luaL_error(l, "The grid square belongs to a world that is no longer active");
    return square;
}

LocationKind locationKind(lua_State* l)
{
    return static_cast<LocationKind>(lua_tointeger(l, lua_upvalueindex(2)));
}

int32_t checkedLocation(lua_State* l, LocationKind kind, const unsigned char* image, int64_t generation)
{
    const auto& handle = *static_cast<const LocationHandle*>(luaL_checkudata(l, 1, locationClasses[kind]));
    if (!image || handle.generation != generation)
        luaL_error(l, "%s belongs to a world that is no longer active", locationClasses[kind] + 5);
    return handle.id;
}

void pushLocation(lua_State* l, LocationKind kind, int32_t id, int64_t generation)
{
    if (id < 0) {
        lua_pushnil(l);
        return;
    }
    luaL_getmetatable(l, locationClasses[kind]);
    lua_getfield(l, -1, "__bridge_locations");
    lua_remove(l, -2);
    lua_rawgeti(l, -1, id);
    const auto* cached = static_cast<const LocationHandle*>(lua_touserdata(l, -1));
    if (!cached || cached->generation != generation) {
        lua_pop(l, 1);
        auto* handle = static_cast<LocationHandle*>(lua_newuserdatauv(l, sizeof(LocationHandle), 0));
        *handle = {generation, id};
        luaL_setmetatable(l, locationClasses[kind]);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

bool isBuildingRoom(const TownRoom& room) noexcept
{
    constexpr char outside[] = "emptyoutside";
    return room.name.size() != sizeof outside - 1 ||
        _strnicmp(room.name.data(), outside, sizeof outside - 1) != 0;
}
}

int emptyObjectList(lua_State* l)
{
    pushArrayList(l);
    return 1;
}

int metaGrid(lua_State* l)
{
    lua_newtable(l);
    if (luaL_newmetatable(l, "pzre.MetaGrid")) {
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushcfunction(l, [](lua_State*) { return 0; });
        lua_setfield(l, -2, "getBuildingsIntersecting");
    }
    lua_setmetatable(l, -2);
    return 1;
}

int randomizedWorldBase(lua_State* l)
{
    lua_newtable(l);
    if (luaL_newmetatable(l, "pzre.RandomizedWorldBase")) {
        lua_pushcfunction(l, [](lua_State* state) {
            if (lua_type(state, 2) != LUA_TSTRING)
                return 0;
            const char* key = lua_tostring(state, 2);
            if (!key || std::strncmp(key, "get", 3) != 0)
                return 0;
            lua_pushvalue(state, 2);
            lua_pushcclosure(state, [](lua_State* current) {
                const char* name = lua_tostring(current, lua_upvalueindex(1));
                lua_getfield(current, 1, "lists");
                if (!lua_istable(current, -1)) {
                    lua_pop(current, 1);
                    lua_newtable(current);
                    lua_pushvalue(current, -1);
                    lua_setfield(current, 1, "lists");
                }
                lua_getfield(current, -1, name);
                if (lua_isnil(current, -1)) {
                    lua_pop(current, 1);
                    pushArrayList(current);
                    lua_pushvalue(current, -1);
                    lua_setfield(current, -3, name);
                }
                return 1;
            }, 1);
            return 1;
        });
        lua_setfield(l, -2, "__index");
    }
    lua_setmetatable(l, -2);
    return 1;
}

void LuaGrid::expose(lua_State* l, LuaInventory& liveInventory, LuaAnimals& animals, int (*pushLocalPlayer)(lua_State*))
{
    inventory = &liveInventory;
    localPlayer = pushLocalPlayer;
    auto method = [&](const char* name, lua_CFunction function, int coordinateAxis = 0) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, coordinateAxis);
        lua_pushcclosure(l, function, 2);
        lua_setfield(l, -2, name);
    };
    lua_newtable(l);
    method("getGridSquare", square);
    if (fiveAcLayout())
        method("addTileObject", addCellTileObject);
    // No room or window index is mapped for these builds yet, so mods that sweep them find none.
    if (bridgeLayout() || eightELayout()) {
        method("getWindowList", emptyObjectList);
        method("getRoomList", emptyObjectList);
        method("getObjectListForLua", emptyObjectList);
        lua_pushcfunction(l, [](lua_State*) { return 0; });
        lua_setfield(l, -2, "removeLamppost");
    }
    if (eightELayout()) {
        method("getFreeTile", freeTile);
        // A reaction carrier for scripted hits, never an actor in the cell list.
        lua_pushcfunction(l, [](lua_State* state) {
            lua_newtable(state);
            lua_pushcfunction(state, [](lua_State* row) {
                lua_settop(row, 3);
                lua_rawset(row, 1);
                return 0;
            });
            lua_setfield(state, -2, "setVariable");
            return 1;
        });
        lua_setfield(l, -2, "getFakeZombieForHit");
        // No snow cover is read from the fork yet: the cell reports none.
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 0); return 1; });
        lua_setfield(l, -2, "getSnowTarget");
    }
    method("getDrag", cellDrag);
    method("setDrag", cellDrag, 1);
    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout())
        method("getSpriteManager", spriteManager);
    if (townFrameLayout() || f95Layout() || eightELayout())
        method("getZombieList", zombieList);
    if (townGridReadsAvailable()) {
        method("getChunk", chunk, 1);
        method("getChunkForGridSquare", chunk, 2);
    }
    if (townFrameLayout() || f95Layout() || eightELayout())
        method("getVehicles", vehicleList);
    if (townWorldLayout() || LuaAnimals::supported())
        animals.expose(l, -1);
    else
        // Builds without the bridge's animal layer simulate no animals, and stock IsoCell.getAnimals()
        // answers an empty ArrayList for a cell that has none. Mods that scan for animals then find none.
        method("getAnimals", emptyObjectList);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &cellKey);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, cell, 1);
    lua_setglobal(l, "getCell");

    if (eightELayout()) {
        lua_newtable(l);
        method("lineClear", [](lua_State* state) {
            const auto& world = api(state);
            int p[6]{};
            for (int i = 0; i < 6; ++i) {
                const auto value = luaL_checknumber(state, 2 + i);
                const bool level = i % 3 == 2;
                if (!(value >= (level ? -32 : 0) && value < (level ? 32 : mapEdge()))) {
                    lua_pushliteral(state, "Blocked");
                    return 1;
                }
                p[i] = static_cast<int>(std::floor(value));
            }
            // Step through resident tiles. Honor closed doors and solid edges
            // using the same native collision query as isBlockedTo.
            int x = p[0], y = p[1], z = p[2];
            const int dx = std::abs(p[3]-x), dy = std::abs(p[4]-y);
            const int sx = x < p[3] ? 1 : -1, sy = y < p[4] ? 1 : -1;
            auto* image = world.tileImage();
            bool clear = image && world.context && p[5] == z && dx <= 256 && dy <= 256 &&
                townGridSquareExists(image, x, y, z, world.context);
            int error = dx-dy;
            while (clear && (x != p[3] || y != p[4])) {
                int nextX = x, nextY = y;
                const int twice = 2 * error;
                if (twice > -dy) { error -= dy; nextX += sx; }
                if (twice < dx) { error += dx; nextY += sy; }
                clear = townGridSquareExists(image, nextX, nextY, z, world.context) &&
                    !townBlockedBetween(image, world.context, x, y, nextX, nextY, z);
                x = nextX;
                y = nextY;
            }
            lua_pushstring(state, clear ? "Clear" : "Blocked");
            return 1;
        });
        lua_setglobal(l, "LosUtil");
    }

    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
        lua_newtable(l);
        method("getCell", cell);
        method("getWorld", worldName);
        method("setDrawWorld", setDrawWorld);
        if (fiveAcLayout()) {
            lua_pushlightuserdata(l, this);
            lua_pushcclosure(l, worldSeed, 1);
            lua_setfield(l, -2, "getWorldSeed");
        }
        if (bridgeLayout() || eightELayout()) {
            method("getRandomizedWorldBase", randomizedWorldBase);
            if (eightELayout()) {
                lua_getglobal(l, "getClimateManager");
                lua_setfield(l, -2, "getClimateManager");
                luaL_newmetatable(l, "pzre.MetaGrid");
                lua_pushvalue(l, -1);
                lua_setfield(l, -2, "__index");
                method("getRoomsIntersecting", metaIntersections, RoomDef);
                method("getBuildingsIntersecting", metaIntersections, BuildingDef);
                lua_pop(l, 1);
            }
            method("getMetaGrid", metaGrid);
        }
        lua_rawsetp(l, LUA_REGISTRYINDEX, &worldKey);
        lua_pushcfunction(l, world);
        lua_setglobal(l, "getWorld");
    }

    luaL_newmetatable(l, squareClass);
    lua_pushliteral(l, "IsoGridSquare");
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    method("getX", coordinate, 0);
    method("getY", coordinate, 1);
    method("getZ", coordinate, 2);
    method("getAdjacentSquare", adjacent);
    method("isSolidFloor", floor);
    method("TreatAsSolidFloor", floor);
    if (fiveAcLayout() || eightELayout())
        method("isOutside", exterior);
    if (bridgeLayout() || eightELayout()) {
        method("getLightLevel", [](lua_State* state) { lua_pushnumber(state, 1.0); return 1; });
        method("getLightInfo", [](lua_State* state) {
            lua_newtable(state);
            lua_pushcfunction(state, [](lua_State* current) { lua_pushnumber(current, 1.0); return 1; });
            lua_setfield(state, -2, "getR");
            lua_pushcfunction(state, [](lua_State* current) { lua_pushnumber(current, 1.0); return 1; });
            lua_setfield(state, -2, "getG");
            lua_pushcfunction(state, [](lua_State* current) { lua_pushnumber(current, 1.0); return 1; });
            lua_setfield(state, -2, "getB");
            return 1;
        });
        method("haveBlood", [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        method("haveBloodFloor", [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        method("getRoomID", [](lua_State* state) { lua_pushinteger(state, -1); return 1; });
        method("HasStairsBelow", [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        method("hasFarmingPlant", [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        method("isWallTo", [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        method("flagForHotSave", [](lua_State*) { return 0; });
    }
    method("Is", hasFlag);
    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout())
        method("has", hasFlag);
    method("getModData", modData);
    if (townGridReadsAvailable()) {
        method("getRoom", squareLocation, Room);
        if (eightELayout())
            method("getRoomDef", squareLocation, RoomDef);
        method("getBuilding", squareLocation, Building);
        method("getBuildingDef", squareLocation, BuildingDef);
        method("getChunk", chunk);
        method("getObjects", squareObjects);
    }
    if (townFrameLayout() || f95Layout() || eightELayout())
        method("getWorldObjects", worldObjects);
    if (f95Layout() || eightELayout()) {
        method("getTotalWeightOfItemsOnFloor", squareFloorWeight);
        method("AddWorldInventoryItem", squareAddWorldItem);
        method("removeWorldObject", squareRemoveWorldItem);
        method("transmitRemoveItemFromSquare", squareRemoveWorldItem, 1);
    }
    if (ef4Layout() || bridgeLayout() || eightELayout())
        method("getCell", cell);
    if (ef4Layout() || bridgeLayout() || eightELayout())
        method("getMovingObjects", movingObjects);
    // 8e26fe268 has no mapped corpse reader, so its squares list no corpses; stock ISInventoryPage still asks.
    if (bridgeLayout() || f95Layout() || eightELayout())
        method("getStaticMovingObjects", staticMovingObjects);
    if (bridgeLayout() || eightELayout()) {
        method("getVehicleContainer", vehicleContainer);
    }
    lua_newtable(l);
    lua_newtable(l);
    lua_pushliteral(l, "v");
    lua_setfield(l, -2, "__mode");
    lua_setmetatable(l, -2);
    lua_setfield(l, -2, "__bridge_squares");
    lua_pop(l, 1);

    if (townGridReadsAvailable()) {
        exposeTileSprites(l);
        exposeTileObjects(l);
    }
    if (townFrameLayout() || f95Layout() || eightELayout())
        exposeZombies(l);
    if (townFrameLayout() || f95Layout() || eightELayout())
        exposeVehicles(l);
    if (deb8Layout() || f95Layout())
        exposeCorpses(l);

    if (townGridReadsAvailable()) {
        const auto locationClass = [l](LocationKind kind, const char* displayName) {
            luaL_newmetatable(l, locationClasses[kind]);
            lua_pushstring(l, displayName);
            lua_setfield(l, -2, "__metatable");
            lua_pushvalue(l, -1);
            lua_setfield(l, -2, "__index");
            lua_newtable(l);
            lua_newtable(l);
            lua_pushliteral(l, "v");
            lua_setfield(l, -2, "__mode");
            lua_setmetatable(l, -2);
            lua_setfield(l, -2, "__bridge_locations");
        };

        locationClass(Room, "IsoRoom");
        method("getName", roomName, Room);
        method("getBuilding", roomBuilding, Room);
        method("getRoomDef", locationDefinition, Room);
        lua_pop(l, 1);

        locationClass(RoomDef, "RoomDef");
        method("getName", roomName, RoomDef);
        method("getBuilding", roomBuilding, RoomDef);
        if (eightELayout()) {
            method("getX", roomBounds, 0);
            method("getY", roomBounds, 1);
            method("getW", roomBounds, 2);
            method("getH", roomBounds, 3);
            method("getZ", roomBounds, 4);
            method("getRects", roomBounds, 5);
            method("getID", roomBounds, 6);
            method("getX2", roomBounds, 7);
            method("getY2", roomBounds, 8);
        }
        lua_pop(l, 1);

        locationClass(Building, "IsoBuilding");
        method("getDef", locationDefinition, Building);
        lua_pop(l, 1);

        locationClass(BuildingDef, "BuildingDef");
        method("getX", buildingBounds, 0);
        method("getY", buildingBounds, 1);
        method("getW", buildingBounds, 2);
        method("getH", buildingBounds, 3);
        method("getX2", buildingBounds, 4);
        method("getY2", buildingBounds, 5);
        method("getRooms", buildingRooms);
        lua_pop(l, 1);

        locationClass(RoomList, "ArrayList");
        method("size", roomListSize);
        method("isEmpty", roomListSize, 1);
        method("get", roomListGet);
        lua_pop(l, 1);

        locationClass(Chunk, "IsoChunk");
        method("getGridSquare", chunkSquare);
        method("__index", chunkField);
        lua_pop(l, 1);
    }
}

int LuaGrid::hasFlag(lua_State* l)
{
    const bool useSpriteProperties = ef4Layout() || bridgeLayout() || f95Layout() || eightELayout();
    const auto key = lua_type(l, 2) == LUA_TSTRING && useSpriteProperties ? std::string_view(lua_tostring(l, 2)) :
        checkIsoFlag(l, 2);
    if (key == "solidfloor")
        return floor(l);
    if (key == "exterior" && (fiveAcLayout() || eightELayout()))
        return exterior(l);
    if (!useSpriteProperties)
        return luaL_error(l, "This tile flag has no native terrain binding");
    auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    lua_pushboolean(l, world.tileHasSpriteProperty(square.x, square.y, square.z, key));
    return 1;
}

int LuaGrid::modData(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    const char* key = lua_pushfstring(l, "square:%d,%d,%d", square.x, square.y, square.z);
    pushObjectModData(l, key);
    return 1;
}

void LuaGrid::beginFrame(const unsigned char* gameImage, void* gameContext, int64_t playerGeneration,
    const PlayerState* player) noexcept
{
    image = deb8Layout() ? nullptr : gameImage;
    zombieImage = gameImage;
    context = gameContext;
    if (generation != playerGeneration) {
        roomIndex.rooms.clear();
        scriptVehicles.clear();
    }
    placedThisFrame = 0;
    generation = playerGeneration;
    buildings.entries.fill({});
    scannedBuilding = -1;
    buildingBatch.clear();
    lastRoom.reset();
    scannedRooms.clear();
    scannedBounds.reset();
    playerPosition = player;
    zombiesLoaded = false;
    zombieTilesIndexed = false;
    refreshPlayerTile();
    vehiclesLoaded = false;
    vehiclePartCache.clear();
    vehiclePartsLoaded = false;
    corpsesLoaded = false;
    tileStacks.clear();
}

void LuaGrid::refreshPlayerTile() noexcept
{
    const auto* player = playerPosition;
    playerTile.reset();
    if (player && player->x >= 0.f && player->x < mapEdge() && player->y >= 0.f && player->y < mapEdge() &&
        player->z >= -32.f && player->z < 32.f)
        playerTile = tileKey(static_cast<int>(player->x), static_cast<int>(player->y),
            static_cast<int>(std::floor(player->z)));
}

void LuaGrid::loadZombies()
{
    const auto mutation = nativeZombieMutation();
    if (!zombiesLoaded || mutation != zombieMutation) {
        readDe755Zombies(zombieImage, context, zombies);
        zombiesLoaded = true;
        zombieMutation = mutation;
    }
}

const std::vector<ZombieState>& LuaGrid::zombieSnapshot()
{
    loadZombies();
    return zombies;
}

bool LuaGrid::solidFloor(int x, int y, int z) const noexcept
{
    const auto* game = tileImage();
    if (!game || !context || x < 0 || y < 0 || x >= mapEdge() || y >= mapEdge() || z < -32 || z >= 32)
        return false;
    if (townGridReadsAvailable())
        return de755TileFloor(game, x, y, z, context).value_or(false);
    if (!nativeLayout())
        return false;
    using GetFloor = bool (*)(int64_t, int64_t, int64_t, unsigned char*, unsigned char*, void*);
    const auto query = reinterpret_cast<GetFloor>(game + tileFloor);
    unsigned char material = 0;
    unsigned char slope = 0;
    return query(x, y, z, &material, &slope, context);
}

std::optional<std::array<int, 3>> LuaGrid::inventoryFloor(lua_State* l, int index) const noexcept
{
    const auto* square = static_cast<const Square*>(luaL_testudata(l, index, squareClass));
    if (!square || square->generation != generation || !solidFloor(square->x, square->y, square->z))
        return std::nullopt;
    return std::array<int, 3>{square->x, square->y, square->z};
}

void LuaGrid::pushKnownSquare(lua_State* l, double x, double y, double z) const
{
    if (!(x >= 0 && y >= 0 && x < mapEdge() && y < mapEdge() && z >= -32 && z < 32)) {
        lua_pushnil(l);
        return;
    }
    const Square position{static_cast<int>(x), static_cast<int>(y), static_cast<int>(std::floor(z)), generation};
    const auto key = static_cast<lua_Integer>(tileKey(position.x, position.y, position.z));
    luaL_getmetatable(l, squareClass);
    lua_getfield(l, -1, "__bridge_squares");
    lua_remove(l, -2);
    lua_rawgeti(l, -1, key);
    const auto* cached = static_cast<const Square*>(lua_touserdata(l, -1));
    if (!cached || cached->generation != generation) {
        lua_pop(l, 1);
        auto* value = static_cast<Square*>(lua_newuserdatauv(l, sizeof(Square), townGridReadsAvailable() ? 2 : 0));
        *value = position;
        luaL_setmetatable(l, squareClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, key);
    }
    lua_remove(l, -2);
}

void LuaGrid::pushSquare(lua_State* l, double x, double y, double z) const
{
    if (!(x >= 0 && y >= 0 && x < mapEdge() && y < mapEdge() && z >= -32 && z < 32)) {
        lua_pushnil(l);
        return;
    }
    const Square position{static_cast<int>(x), static_cast<int>(y), static_cast<int>(std::floor(z)), generation};
    const bool loaded = townGridReadsAvailable()
        ? townGridSquareExists(tileImage(), position.x, position.y, position.z, context)
        : solidFloor(position.x, position.y, position.z);
    if (!loaded) {
        lua_pushnil(l);
        return;
    }
    pushKnownSquare(l, x, y, z);
}

int LuaGrid::cell(lua_State* l)
{
    api(l).pushCell(l);
    return 1;
}

int LuaGrid::addCellTileObject(lua_State* l)
{
    if (lua_isnoneornil(l, 2)) {
        lua_pushnil(l);
        return 1;
    }
    luaL_checkudata(l, 2, squareClass);
    lua_getfield(l, 2, "addTileObject");
    lua_pushvalue(l, 2);
    lua_pushvalue(l, 3);
    lua_call(l, 2, 1);
    return 1;
}

int LuaGrid::cellDrag(lua_State* l)
{
    const auto& grid = api(l);
    const bool write = lua_tointeger(l, lua_upvalueindex(2)) != 0;
    const int playerArgument = write ? 3 : 2;
    const auto player = luaL_optinteger(l, playerArgument, 0);
    luaL_argcheck(l, player >= 0 && player < 4, playerArgument, "player index out of range");
    if (write)
        lua_settop(l, 3);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &cellDragKey);
    bool currentWorld = false;
    if (lua_istable(l, -1)) {
        lua_rawgeti(l, -1, 0);
        currentWorld = lua_tointeger(l, -1) == grid.generation;
        lua_pop(l, 1);
    }
    if (!currentWorld) {
        lua_pop(l, 1);
        lua_createtable(l, 4, 1);
        lua_pushinteger(l, grid.generation);
        lua_rawseti(l, -2, 0);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &cellDragKey);
    }
    if (write) {
        lua_pushvalue(l, 2);
        lua_rawseti(l, -2, player + 1);
        return 0;
    }
    lua_rawgeti(l, -1, player + 1);
    return 1;
}

int LuaGrid::world(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &worldKey);
    return 1;
}

int LuaGrid::worldName(lua_State* l)
{
    const auto name = nativeSaveWorldName();
    lua_pushlstring(l, name.data(), name.size());
    return 1;
}

int LuaGrid::setDrawWorld(lua_State*)
{
    return 0;
}

int LuaGrid::worldSeed(lua_State* l)
{
    auto& grid = api(l);
    // The pinned fork's basement initializer reads this 64-bit field.
    constexpr uintptr_t fiveAcWorldSeed = 0xf2cba8;
    lua_Integer seed = 0;
    static_assert(sizeof(seed) == sizeof(int64_t));
    if (!grid.image || !grid.context || !readable(grid.image + fiveAcWorldSeed, sizeof(seed))) {
        lua_pushnil(l);
        return 1;
    }
    std::memcpy(&seed, grid.image + fiveAcWorldSeed, sizeof(seed));
    lua_pushinteger(l, seed);
    return 1;
}

void LuaGrid::pushCell(lua_State* l) const
{
    if (zombieImage || (!nativeLayout() && !townGridReadsAvailable()))
        lua_rawgetp(l, LUA_REGISTRYINDEX, &cellKey);
    else
        lua_pushnil(l);
}

int LuaGrid::square(lua_State* l)
{
    const double x = luaL_checknumber(l, 2);
    const double y = luaL_checknumber(l, 3);
    const double z = luaL_checknumber(l, 4);
    if (!nativeLayout() && !townGridReadsAvailable())
        api(l).pushKnownSquare(l, x, y, z);
    else
        api(l).pushSquare(l, x, y, z);
    return 1;
}

int LuaGrid::coordinate(lua_State* l)
{
    const auto& world = api(l);
    const auto& position = checkedSquare(l, world.tileImage(), world.generation);
    const int coordinates[] = {position.x, position.y, position.z};
    lua_pushinteger(l, coordinates[lua_tointeger(l, lua_upvalueindex(2))]);
    return 1;
}

int LuaGrid::adjacent(lua_State* l)
{
    const auto& world = api(l);
    const auto& position = checkedSquare(l, world.tileImage(), world.generation);
    luaL_checktype(l, 2, LUA_TTABLE);
    lua_pushliteral(l, "x");
    lua_rawget(l, 2);
    const auto dx = luaL_checkinteger(l, -1);
    lua_pushliteral(l, "y");
    lua_rawget(l, 2);
    const auto dy = luaL_checkinteger(l, -1);
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1 || (dx == 0 && dy == 0))
        return luaL_argerror(l, 2, "expected an IsoDirections value");
    world.pushSquare(l, position.x + static_cast<int>(dx), position.y + static_cast<int>(dy), position.z);
    return 1;
}

int LuaGrid::chunk(lua_State* l)
{
    const auto& world = api(l);
    lua_Integer wx = 0, wy = 0;
    const auto query = lua_tointeger(l, lua_upvalueindex(2));
    if (query) {
        wx = luaL_checkinteger(l, 2);
        wy = luaL_checkinteger(l, 3);
        if (query == 2) {
            const auto z = luaL_checkinteger(l, 4);
            if (wx < 0 || wy < 0 || z < -32 || z >= 32) {
                lua_pushnil(l);
                return 1;
            }
            wx /= chunkWidth;
            wy /= chunkWidth;
        }
    } else {
        const auto& position = checkedSquare(l, world.tileImage(), world.generation);
        wx = position.x / chunkWidth;
        wy = position.y / chunkWidth;
    }
    if (wx >= 0 && wy >= 0 && wx < chunksPerAxis() && wy < chunksPerAxis() &&
        de755TownChunkLoaded(world.tileImage(), static_cast<int>(wx), static_cast<int>(wy), world.context)) {
        pushLocation(l, Chunk, static_cast<int32_t>(wy * chunksPerAxis() + wx), world.generation);
    } else {
        lua_pushnil(l);
    }
    return 1;
}

int LuaGrid::chunkField(lua_State* l)
{
    const auto& world = api(l);
    const auto id = checkedLocation(l, Chunk, world.tileImage(), world.generation);
    const std::string_view field(luaL_checkstring(l, 2));
    if (field == "wx") {
        lua_pushinteger(l, id % chunksPerAxis());
    } else if (field == "wy") {
        lua_pushinteger(l, id / chunksPerAxis());
    } else {
        luaL_getmetatable(l, locationClasses[Chunk]);
        lua_pushvalue(l, 2);
        lua_rawget(l, -2);
    }
    return 1;
}

int LuaGrid::chunkSquare(lua_State* l)
{
    const auto& world = api(l);
    const auto id = checkedLocation(l, Chunk, world.tileImage(), world.generation);
    const auto x = luaL_checkinteger(l, 2);
    const auto y = luaL_checkinteger(l, 3);
    const auto z = luaL_checkinteger(l, 4);
    if (x < 0 || y < 0 || x >= chunkWidth || y >= chunkWidth || z < -32 || z >= 32) {
        lua_pushnil(l);
        return 1;
    }
    world.pushSquare(l, static_cast<double>(id % chunksPerAxis() * chunkWidth + x),
        static_cast<double>(id / chunksPerAxis() * chunkWidth + y), static_cast<double>(z));
    return 1;
}

int LuaGrid::floor(lua_State* l)
{
    const auto& world = api(l);
    const auto& position = checkedSquare(l, world.tileImage(), world.generation);
    lua_pushboolean(l, world.solidFloor(position.x, position.y, position.z));
    return 1;
}

int LuaGrid::exterior(lua_State* l)
{
    const auto& world = api(l);
    const auto* image = world.tileImage();
    const auto& square = checkedSquare(l, image, world.generation);
    const auto surface = townTileSurface(image, square.x, square.y, square.z, world.context);
    lua_pushboolean(l, surface && surface->exterior);
    return 1;
}

int LuaGrid::squareLocation(lua_State* l)
{
    auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    const auto kind = locationKind(l);
    if (kind == Building || kind == BuildingDef) {
        const auto id = world.buildings.lookup(world.tileImage(), square.x, square.y, square.z, world.context);
        pushLocation(l, kind, id, world.generation);
    } else {
        const auto id = de755TileRoom(world.tileImage(), square.x, square.y, square.z, world.context);
        pushLocation(l, kind, id.value_or(-1), world.generation);
    }
    return 1;
}

int LuaGrid::worldObjects(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    return world.inventory->pushWorldObjects(l, square.x, square.y, square.z);
}

int LuaGrid::squareFloorWeight(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    lua_pushnumber(l, world.inventory->floorWeight(square.x, square.y, square.z));
    return 1;
}

int LuaGrid::squareAddWorldItem(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    if (!world.solidFloor(square.x, square.y, square.z)) {
        lua_pushnil(l);
        return 1;
    }
    return world.inventory->addWorldInventoryItem(l, square.x, square.y, square.z);
}

int LuaGrid::squareRemoveWorldItem(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    return world.inventory->removeWorldInventoryItem(l, square.x, square.y, square.z,
        lua_tointeger(l, lua_upvalueindex(2)) != 0);
}

int LuaGrid::squareObjects(lua_State* l)
{
    const auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    world.pushTileObjects(l, square.x, square.y, square.z);
    return 1;
}

int LuaGrid::vehicleContainer(lua_State* l)
{
    auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    world.pushVehicleOnSquare(l, square.x, square.y, square.z);
    return 1;
}

int LuaGrid::movingObjects(lua_State* l)
{
    auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    world.pushMovingObjects(l, square.x, square.y, square.z);
    return 1;
}

void LuaGrid::exposeNonFireObjectMethods(lua_State* l)
{
    // The stock loot window asks every container's parent object these IsoObject questions
    // (ISLootWindowContainerControls:arrange and the ClearView handler bar). The fork has no
    // barbecues, fireplaces or other fire objects. A class that already answers one keeps its own.
    const auto absent = [l](const char* name) {
        const bool missing = lua_getfield(l, -1, name) == LUA_TNIL;
        lua_pop(l, 1);
        return missing;
    };
    for (const char* name : {"isPropaneBBQ", "hasPropaneTank", "hasFuel", "isFireInteractionObject", "isLit"}) {
        if (!absent(name))
            continue;
        lua_pushcfunction(l, [](lua_State* current) {
            lua_pushboolean(current, false);
            return 1;
        });
        lua_setfield(l, -2, name);
    }
    // IsoObject.getName() is null unless something named the object; the campfire handlers compare it.
    if (absent("getName")) {
        lua_pushcfunction(l, [](lua_State* current) {
            lua_pushnil(current);
            return 1;
        });
        lua_setfield(l, -2, "getName");
    }
}

void LuaGrid::exposeCorpses(lua_State* l)
{
    luaL_newmetatable(l, corpseClass);
    lua_pushliteral(l, "IsoDeadBody");
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    exposeNonFireObjectMethods(l);
    lua_newtable(l);
    lua_newtable(l);
    lua_pushliteral(l, "v");
    lua_setfield(l, -2, "__mode");
    lua_setmetatable(l, -2);
    lua_setfield(l, -2, "__bridge_corpses");
    constexpr std::pair<const char*, CorpseProperty> methods[] = {
        {"getID", CorpseProperty::Id}, {"getSquare", CorpseProperty::Square},
        {"getCurrentSquare", CorpseProperty::Square}, {"getContainer", CorpseProperty::Container},
        {"isFemale", CorpseProperty::Female}, {"isAnimal", CorpseProperty::Animal},
        {"getX", CorpseProperty::X}, {"getY", CorpseProperty::Y}, {"getZ", CorpseProperty::Z},
        {"getSprite", CorpseProperty::Sprite}
    };
    for (const auto& [name, property] : methods) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, static_cast<int>(property));
        lua_pushcclosure(l, corpseValue, 2);
        lua_setfield(l, -2, name);
    }
    lua_pop(l, 1);
}

void LuaGrid::loadCorpses()
{
    if (!corpsesLoaded) {
        readNativeCorpses(tileImage(), corpses);
        corpsesLoaded = true;
    }
}

void LuaGrid::pushCorpse(lua_State* l, uint32_t id) const
{
    luaL_getmetatable(l, corpseClass);
    lua_getfield(l, -1, "__bridge_corpses");
    lua_remove(l, -2);
    lua_rawgeti(l, -1, id);
    const auto* cached = static_cast<const CorpseHandle*>(lua_touserdata(l, -1));
    if (!cached || cached->generation != generation) {
        lua_pop(l, 1);
        auto* handle = static_cast<CorpseHandle*>(lua_newuserdatauv(l, sizeof(CorpseHandle), 0));
        *handle = {generation, id};
        luaL_setmetatable(l, corpseClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

int LuaGrid::staticMovingObjects(lua_State* l)
{
    auto& world = api(l);
    const auto& square = checkedSquare(l, world.tileImage(), world.generation);
    world.loadCorpses();
    pushArrayList(l);
    for (const auto& corpse : world.corpses) {
        if (static_cast<int>(corpse.x) == square.x && static_cast<int>(corpse.y) == square.y && corpse.level == square.z) {
            world.pushCorpse(l, corpse.id);
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
    }
    return 1;
}

int LuaGrid::corpseValue(lua_State* l)
{
    auto& world = api(l);
    const auto& handle = *static_cast<const CorpseHandle*>(luaL_checkudata(l, 1, corpseClass));
    if (!world.tileImage() || handle.generation != world.generation)
        return luaL_error(l, "The corpse belongs to a world that is no longer active");
    world.loadCorpses();
    const auto corpse = std::find_if(world.corpses.begin(), world.corpses.end(),
        [&](const NativeCorpse& body) { return body.id == handle.id; });
    if (corpse == world.corpses.end()) {
        lua_pushnil(l);
        return 1;
    }
    switch (static_cast<CorpseProperty>(lua_tointeger(l, lua_upvalueindex(2)))) {
    case CorpseProperty::Id:
        lua_pushinteger(l, corpse->id);
        break;
    case CorpseProperty::Square:
        world.pushSquare(l, corpse->x, corpse->y, corpse->level);
        break;
    case CorpseProperty::Container: {
        const auto* image = world.tileImage();
        auto id = nativeCorpseContainer(image, corpse->id);
        if (!id)
            id = openNativeCorpseInventory(image, world.context, *corpse);
        world.inventory->pushCorpseInventory(l, id, corpse->female, 1);
        break;
    }
    case CorpseProperty::Female:
        lua_pushboolean(l, corpse->female);
        break;
    case CorpseProperty::Animal:
        // These BodySet rows are the human remains used by the native loot UI.
        lua_pushboolean(l, false);
        break;
    case CorpseProperty::X:
        lua_pushnumber(l, corpse->x);
        break;
    case CorpseProperty::Y:
        lua_pushnumber(l, corpse->y);
        break;
    case CorpseProperty::Z:
        lua_pushnumber(l, corpse->z);
        break;
    case CorpseProperty::Sprite:
        lua_pushnil(l);
        break;
    }
    return 1;
}

int LuaGrid::locationDefinition(lua_State* l)
{
    const auto& world = api(l);
    const auto kind = locationKind(l);
    const auto id = checkedLocation(l, kind, world.tileImage(), world.generation);
    pushLocation(l, kind == Room ? RoomDef : BuildingDef, id, world.generation);
    return 1;
}

std::string LuaGrid::roomNameAt(int x, int y, int z) const
{
    if (!townGridReadsAvailable() || !tileImage())
        return {};
    const auto id = de755TileRoom(tileImage(), x, y, z, context);
    const auto room = id ? de755Room(tileImage(), *id) : std::nullopt;
    return room ? std::string(room->name) : std::string{};
}

int LuaGrid::metaIntersections(lua_State* l)
{
    auto& world = api(l);
    if (!world.tileImage() || !isArrayList(l, 6))
        return 0;
    int box[4]{};
    for (int i = 0; i < 4; ++i) {
        const auto n = luaL_checknumber(l, 2 + i);
        if (!std::isfinite(n) || n < INT32_MIN || n > INT32_MAX)
            return 0;
        box[i] = static_cast<int>(std::floor(n));
    }
    const auto kind = locationKind(l);
    std::vector<int32_t> ids;
    {
        const ReadableScope memory;
        world.roomIndex.build(world.tileImage());
        ids = world.roomIndex.intersect(world.tileImage(), box[0], box[1], box[2], box[3], kind == BuildingDef);
        // Town-wide searches iterate the same neighboring heaps many times.
        // Validate committed ranges once in this read-only call, before any Lua
        // allocation. Keep small, bounded result sets for the following getters.
        if (kind == BuildingDef && ids.size() >= 8 && ids.size() <= 1024 && world.buildingBatch.empty()) {
            for (const auto id : ids) {
                world.scanBuilding(id);
                world.buildingBatch.emplace(id, BuildingCopy{world.scannedBounds, std::move(world.scannedRooms)});
                world.scannedBuilding = -1;
            }
        }
    }
    for (const auto id : ids) {
        pushLocation(l, kind, id, world.generation);
        appendArrayList(l, 6, -1);
        lua_pop(l, 1);
    }
    return 0;
}

int LuaGrid::roomBounds(lua_State* l)
{
    auto& world = api(l);
    const auto id = checkedLocation(l, RoomDef, world.tileImage(), world.generation);
    const auto room = world.roomDefinition(id);
    if (!room || !room->rectCount) {
        lua_pushnil(l);
        return 1;
    }
    const auto property = lua_tointeger(l, lua_upvalueindex(2));
    if (property == 4 || property == 6) {
        lua_pushinteger(l, property == 4 ? room->z : id);
        return 1;
    }
    if (property == 5)
        pushArrayList(l);
    int64_t x = INT64_MAX, y = INT64_MAX, right = INT64_MIN, bottom = INT64_MIN;
    for (size_t i = 0; i < room->rectCount; ++i) {
        const auto& rect = room->rects[i];
        if (property == 5) {
            lua_createtable(l, 0, 4);
            const int values[]{rect.x, rect.y, rect.w, rect.h};
            constexpr const char* names[]{"getX", "getY", "getW", "getH"};
            for (int k = 0; k < 4; ++k) {
                lua_pushinteger(l, values[k]);
                lua_pushcclosure(l, [](lua_State* state) {
                    lua_pushvalue(state, lua_upvalueindex(1));
                    return 1;
                }, 1);
                lua_setfield(l, -2, names[k]);
            }
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        } else {
            x = std::min<int64_t>(x, rect.x);
            y = std::min<int64_t>(y, rect.y);
            right = std::max(right, static_cast<int64_t>(rect.x) + rect.w);
            bottom = std::max(bottom, static_cast<int64_t>(rect.y) + rect.h);
        }
    }
    if (property != 5) {
        const int64_t bounds[]{x, y, right - x, bottom - y};
        lua_pushinteger(l, property == 7 ? right : property == 8 ? bottom : bounds[property]);
    }
    return 1;
}

int LuaGrid::freeTile(lua_State* l)
{
    auto& world = api(l);
    const auto kind = luaL_testudata(l, 2, locationClasses[Room]) ? Room : RoomDef;
    const auto* handle = static_cast<const LocationHandle*>(luaL_checkudata(l, 2, locationClasses[kind]));
    const auto room = handle->generation == world.generation ?
        de755Room(world.tileImage(), handle->id) : std::nullopt;
    if (room && world.context) {
        for (size_t i = 0; i < room->rectCount; ++i) {
            const auto& r = room->rects[i];
            if (r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 || r.w > mapEdge() - r.x || r.h > mapEdge() - r.y)
                continue;
            for (int y = r.y; y < r.y + r.h; ++y) {
                for (int x = r.x; x < r.x + r.w; ++x) {
                    if (de755TileRoom(world.tileImage(), x, y, room->z, world.context) == handle->id &&
                        !(world.walkFlags(x, y, room->z) & Blocked) && !world.hasTileOccupants(x, y, room->z)) {
                        world.pushSquare(l, x, y, room->z);
                        return 1;
                    }
                }
            }
        }
    }
    lua_pushnil(l);
    return 1;
}

int LuaGrid::roomName(lua_State* l)
{
    auto& world = api(l);
    const auto id = checkedLocation(l, locationKind(l), world.tileImage(), world.generation);
    const auto room = world.roomDefinition(id);
    if (room && !room->name.empty())
        lua_pushlstring(l, room->name.data(), room->name.size());
    else
        lua_pushliteral(l, "");
    return 1;
}

int LuaGrid::roomBuilding(lua_State* l)
{
    const auto& world = api(l);
    const auto kind = locationKind(l);
    const auto id = checkedLocation(l, kind, world.tileImage(), world.generation);
    const auto room = de755Room(world.tileImage(), id);
    pushLocation(l, kind == Room ? Building : BuildingDef, room ? room->building : -1, world.generation);
    return 1;
}

// Town scans read four building coordinates and then iterate getRooms(). Filter
// once in native order instead of walking the prefix again for every list:get.
void LuaGrid::scanBuilding(int32_t id)
{
    if (id == scannedBuilding)
        return;
    if (auto found = buildingBatch.find(id); found != buildingBatch.end()) {
        scannedBounds = found->second.bounds;
        scannedRooms = std::move(found->second.rooms);
        buildingBatch.erase(found);
        scannedBuilding = id;
        selectedRoom = 0;
        return;
    }
    const ReadableScope memory;
    const auto* source = tileImage();
    scannedBounds = de755BuildingBounds(source, id);
    scannedRooms.clear();
    selectedRoom = 0;
    const auto rooms = de755BuildingRooms(source, id);
    for (size_t i = 0; i < rooms.size; ++i) {
        const int32_t key = rooms.data[i];
        const auto room = de755Room(source, key);
        if (!room || !isBuildingRoom(*room))
            continue;
        RoomCopy copy{key, room->building, room->z, std::string(room->name), {}};
        if (room->rectCount)
            copy.rects.assign(room->rects, room->rects + room->rectCount);
        scannedRooms.push_back(std::move(copy));
    }
    scannedBuilding = id;
}

std::optional<TownRoom> LuaGrid::roomDefinition(int32_t id)
{
    if (selectedRoom < scannedRooms.size() && scannedRooms[selectedRoom].id == id) {
        const auto& room = scannedRooms[selectedRoom];
        return TownRoom{room.building, room.name, room.z, room.rects.data(), room.rects.size()};
    }
    // Rooms returned directly by getRoomsIntersecting have no building cursor.
    // Copy one room for the usual name, level and four bounds reads.
    if (!lastRoom || lastRoom->id != id) {
        const auto def = de755Room(tileImage(), id);
        if (!def) return std::nullopt;
        RoomCopy copy{id, def->building, def->z, std::string(def->name), {}};
        if (def->rectCount)
            copy.rects.assign(def->rects, def->rects + def->rectCount);
        lastRoom = std::move(copy);
    }
    const auto& room = *lastRoom;
    return TownRoom{room.building, room.name, room.z, room.rects.data(), room.rects.size()};
}

int LuaGrid::buildingBounds(lua_State* l)
{
    auto& world = api(l);
    const auto id = checkedLocation(l, BuildingDef, world.tileImage(), world.generation);
    world.scanBuilding(id);
    const auto& bounds = world.scannedBounds;
    if (!bounds) {
        lua_pushnil(l);
        return 1;
    }
    const int64_t values[] = {bounds->x, bounds->y, bounds->w, bounds->h,
        static_cast<int64_t>(bounds->x) + bounds->w, static_cast<int64_t>(bounds->y) + bounds->h};
    lua_pushinteger(l, values[lua_tointeger(l, lua_upvalueindex(2))]);
    return 1;
}

int LuaGrid::buildingRooms(lua_State* l)
{
    const auto& world = api(l);
    const auto id = checkedLocation(l, BuildingDef, world.tileImage(), world.generation);
    pushLocation(l, RoomList, id, world.generation);
    return 1;
}

int LuaGrid::roomListSize(lua_State* l)
{
    auto& world = api(l);
    const auto id = checkedLocation(l, RoomList, world.tileImage(), world.generation);
    world.scanBuilding(id);
    const auto count = world.scannedRooms.size();
    if (lua_tointeger(l, lua_upvalueindex(2)) == 0)
        lua_pushinteger(l, count);
    else
        lua_pushboolean(l, count == 0);
    return 1;
}

int LuaGrid::roomListGet(lua_State* l)
{
    auto& world = api(l);
    const auto id = checkedLocation(l, RoomList, world.tileImage(), world.generation);
    const auto index = luaL_checkinteger(l, 2);
    world.scanBuilding(id);
    if (index >= 0 && static_cast<size_t>(index) < world.scannedRooms.size()) {
        world.selectedRoom = static_cast<size_t>(index);
        pushLocation(l, RoomDef, world.scannedRooms[world.selectedRoom].id, world.generation);
        return 1;
    }
    lua_pushnil(l);
    return 1;
}
}

#include "lua_grid.hpp"
#include "lua_inventory.hpp"
#include "lua_mod_data.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>

namespace pzre {
namespace {
constexpr char listClass[] = "pzre.VehicleList";
constexpr char iteratorClass[] = "pzre.VehicleIterator";
constexpr char vehicleClass[] = "pzre.BaseVehicle";
constexpr char partClass[] = "pzre.VehiclePart";
char vehicleListKey;

enum class ListMethod { Size, Empty, Get, Contains, ToArray, Iterator };
enum class IteratorMethod { HasNext, Next };
enum class Property { Id, X, Y, Z, Square, ScriptName, Skin, Towing, TowedBy, EngineRunning, Speed, ModData, Seat, Driver, Occupant,
    IsDriver, SeatCount, Intersects, PartCount, PartByIndex, PartById, AccessPart, Sprite, Removed };
enum class PartProperty { Id, Index, Vehicle, Inventory, SeatNumber, IsSeat, ModData };

struct VehicleHandle {
    int64_t generation;
    uint32_t id;
};

struct VehicleIterator {
    int64_t generation;
    lua_Integer next;
};

struct VehiclePartHandle {
    int64_t generation;
    uint32_t vehicle;
    int64_t index;
};

LuaGrid& grid(lua_State* l)
{
    return *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
}

const VehicleState* findVehicle(const std::vector<VehicleState>& vehicles, uint32_t id) noexcept
{
    if (eightELayout()) {
        const auto it = std::lower_bound(vehicles.begin(), vehicles.end(), id,
            [](const VehicleState& vehicle, uint32_t wanted) { return vehicle.id < wanted; });
        return it != vehicles.end() && it->id == id ? &*it : nullptr;
    }
    const auto found = std::find_if(vehicles.begin(), vehicles.end(),
        [id](const VehicleState& vehicle) { return vehicle.id == id; });
    return found == vehicles.end() ? nullptr : &*found;
}
}

void LuaGrid::exposeVehicles(lua_State* l)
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

    metatable(listClass, "HashSet");
    method("size", vehicleListQuery, ListMethod::Size);
    method("isEmpty", vehicleListQuery, ListMethod::Empty);
    method("get", vehicleListQuery, ListMethod::Get);
    method("contains", vehicleListQuery, ListMethod::Contains);
    method("iterator", vehicleListQuery, ListMethod::Iterator);
    method("toArray", vehicleListQuery, ListMethod::ToArray);
    lua_pop(l, 1);

    metatable(iteratorClass, "Iterator");
    method("hasNext", vehicleIteratorQuery, IteratorMethod::HasNext);
    method("next", vehicleIteratorQuery, IteratorMethod::Next);
    lua_pop(l, 1);

    metatable(vehicleClass, "BaseVehicle");
    method("getId", vehicleValue, Property::Id);
    method("getSqlId", vehicleValue, Property::Id);
    method("getX", vehicleValue, Property::X);
    method("getY", vehicleValue, Property::Y);
    method("getZ", vehicleValue, Property::Z);
    method("getSquare", vehicleValue, Property::Square);
    method("getScriptName", vehicleValue, Property::ScriptName);
    method("getSkinIndex", vehicleValue, Property::Skin);
    method("getVehicleTowing", vehicleValue, Property::Towing);
    method("getVehicleTowedBy", vehicleValue, Property::TowedBy);
    method("isEngineRunning", vehicleValue, Property::EngineRunning);
    method("getModData", vehicleValue, Property::ModData);
    if (ef4Layout() || deb8Layout() || eightELayout()) {
        method("getSeat", vehicleValue, Property::Seat);
        method("getDriver", vehicleValue, Property::Driver);
        method("getCharacter", vehicleValue, Property::Occupant);
    }
    if (bridgeLayout() || f95Layout() || eightELayout()) {
        method("getPartCount", vehicleValue, Property::PartCount);
        method("getPartByIndex", vehicleValue, Property::PartByIndex);
        method("getPartById", vehicleValue, Property::PartById);
        method("isRemovedFromWorld", vehicleValue, Property::Removed);
        lua_pushcfunction(l, [](lua_State* state) {
            lua_newtable(state);
            lua_pushvalue(state, 1);
            lua_pushcclosure(state, [](lua_State* current) {
                lua_pushvalue(current, lua_upvalueindex(1));
                lua_getfield(current, -1, "getScriptName");
                lua_insert(current, -2);
                lua_call(current, 1, 1);
                return 1;
            }, 1);
            lua_setfield(state, -2, "getFullName");
            return 1;
        });
        lua_setfield(l, -2, "getScript");
    }
    // A trunk's loot window passes its vehicle to every stock IsoObject handler.
    exposeNonFireObjectMethods(l);
    method("getSprite", vehicleValue, Property::Sprite);
    // Stock returns the door or hood part whose area the character stands in. The bridge has no
    // vehicle area or door binding yet, so no part is usable from outside (the trunk buttons stay hidden).
    lua_pushcfunction(l, [](lua_State* current) {
        lua_pushnil(current);
        return 1;
    });
    lua_setfield(l, -2, "getUseablePart");
    if (deb8Layout())
        method("isIntersectingSquare", vehicleValue, Property::Intersects);
    if (eightELayout()) {
        method("isIntersectingSquare", vehicleValue, Property::Intersects);
        method("getCurrentSpeedKmHour", vehicleValue, Property::Speed);
        method("isDriver", vehicleValue, Property::IsDriver);
        method("getMaxPassengers", vehicleValue, Property::SeatCount);
    }
    if (deb8Layout() || f95Layout() || eightELayout())
        method("canAccessContainer", vehicleValue, Property::AccessPart);
    lua_pop(l, 1);

    if (bridgeLayout() || f95Layout() || eightELayout()) {
        metatable(partClass, "VehiclePart");
        method("getId", vehiclePartValue, PartProperty::Id);
        method("getIndex", vehiclePartValue, PartProperty::Index);
        method("getVehicle", vehiclePartValue, PartProperty::Vehicle);
        method("getItemContainer", vehiclePartValue, PartProperty::Inventory);
        method("getContainerSeatNumber", vehiclePartValue, PartProperty::SeatNumber);
        method("isSeat", vehiclePartValue, PartProperty::IsSeat);
        method("getModData", vehiclePartValue, PartProperty::ModData);
        lua_pop(l, 1);
    }
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, vehicleById, 1);
    lua_setglobal(l, "getVehicleById");
}

void LuaGrid::loadVehicles()
{
    if (!vehiclesLoaded) {
        readNativeVehicles(tileImage(), vehicles);
        if (eightELayout())
            std::sort(vehicles.begin(), vehicles.end(), [](const VehicleState& a, const VehicleState& b) { return a.id < b.id; });
        vehiclesLoaded = true;
    }
}

int LuaGrid::vehicleList(lua_State* l)
{
    grid(l).pushVehicleList(l);
    return 1;
}

void LuaGrid::pushVehicleList(lua_State* l) const
{
    if (!tileImage()) {
        lua_pushnil(l);
        return;
    }
    lua_rawgetp(l, LUA_REGISTRYINDEX, &vehicleListKey);
    const auto* existing = static_cast<const int64_t*>(luaL_testudata(l, -1, listClass));
    if (!existing || *existing != generation) {
        lua_pop(l, 1);
        auto* owner = static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 1));
        *owner = generation;
        luaL_setmetatable(l, listClass);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "v");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_setiuservalue(l, -2, 1);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &vehicleListKey);
    }
}

void LuaGrid::pushVehicle(lua_State* l, uint32_t id) const
{
    pushVehicleList(l);
    lua_getiuservalue(l, -1, 1);
    lua_remove(l, -2);
    lua_rawgeti(l, -1, id);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        auto* handle = static_cast<VehicleHandle*>(lua_newuserdatauv(l, sizeof(VehicleHandle), deb8Layout() || eightELayout() ? 1 : 0));
        *handle = {generation, id};
        luaL_setmetatable(l, vehicleClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

void LuaGrid::pushVehiclePart(lua_State* l, int vehicle, uint32_t id, int64_t part) const
{
    vehicle = lua_absindex(l, vehicle);
    if (lua_getiuservalue(l, vehicle, 1) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "v");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, vehicle, 1);
    }
    lua_rawgeti(l, -1, part);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        auto* handle = static_cast<VehiclePartHandle*>(lua_newuserdatauv(l, sizeof(VehiclePartHandle), 1));
        *handle = {generation, id, part};
        luaL_setmetatable(l, partClass);
        lua_pushvalue(l, vehicle);
        lua_setiuservalue(l, -2, 1);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, part);
    }
    lua_remove(l, -2);
}

void LuaGrid::pushVehicleOnSquare(lua_State* l, int x, int y, int z)
{
    loadVehicles();
    const auto vehicle = std::find_if(vehicles.begin(), vehicles.end(),
        [&](const VehicleState& candidate) { return vehicleIntersectsTile(candidate, x, y, z); });
    if (vehicle != vehicles.end())
        pushVehicle(l, vehicle->id);
    else
        lua_pushnil(l);
}

const std::vector<std::optional<NativeVehiclePart>>& LuaGrid::cachedVehicleParts(const VehicleState& vehicle)
{
    const auto* game = tileImage();
    const auto readParts = [game](const VehicleState& source, std::vector<std::optional<NativeVehiclePart>>& parts) {
        const auto count = nativeVehiclePartCount(game, source);
        parts.reserve(static_cast<size_t>(std::max(count, 0)));
        for (int index = 0; index < count; ++index)
            parts.push_back(nativeVehiclePart(game, source, index));
    };
    if (!vehiclePartsLoaded) {
        // Mods scan the parts of every vehicle, often one vehicle per call. Reading all of them in one pass
        // shares each heap region's VirtualQuery across vehicles instead of paying it per vehicle.
        vehiclePartsLoaded = true;
        loadVehicles();
        const ReadableScope memory;
        for (const auto& each : vehicles) {
            auto [entry, added] = vehiclePartCache.try_emplace(each.id);
            if (added)
                readParts(each, entry->second);
        }
    }
    auto [entry, added] = vehiclePartCache.try_emplace(vehicle.id);
    if (added) {
        const ReadableScope memory;
        readParts(vehicle, entry->second);
    }
    return entry->second;
}

bool LuaGrid::canReachVehiclePart(const VehicleState& vehicle, int64_t part) const
{
    return playerPosition && nativeVehiclePartAccessible(tileImage(), context, vehicle, part);
}

void LuaGrid::pushPlayerVehicle(lua_State* l) const
{
    if (const auto vehicle = nativePlayerVehicle(tileImage()))
        pushVehicle(l, vehicle->id);
    else
        lua_pushnil(l);
}

int LuaGrid::vehicleListQuery(lua_State* l)
{
    const ReadableScope memory;
    auto& world = grid(l);
    const auto owner = *static_cast<const int64_t*>(luaL_checkudata(l, 1, listClass));
    if (!world.tileImage() || owner != world.generation)
        return luaL_error(l, "The vehicle list belongs to a world that is no longer active");
    world.loadVehicles();
    const auto operation = static_cast<ListMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (operation) {
        case ListMethod::Size: lua_pushinteger(l, static_cast<lua_Integer>(world.vehicles.size())); break;
        case ListMethod::Empty: lua_pushboolean(l, world.vehicles.empty()); break;
        case ListMethod::Get: {
            const auto index = luaL_checkinteger(l, 2);
            if (index < 0 || static_cast<size_t>(index) >= world.vehicles.size())
                return luaL_argerror(l, 2, "list index out of bounds");
            world.pushVehicle(l, world.vehicles[static_cast<size_t>(index)].id);
            break;
        }
        case ListMethod::Contains: {
            const auto* vehicle = static_cast<const VehicleHandle*>(luaL_testudata(l, 2, vehicleClass));
            lua_pushboolean(l, vehicle && vehicle->generation == owner && findVehicle(world.vehicles, vehicle->id));
            break;
        }
        case ListMethod::ToArray:
        case ListMethod::Iterator: {
            lua_createtable(l, static_cast<int>(world.vehicles.size()), 0);
            lua_Integer index = 1;
            for (const auto& vehicle : world.vehicles) {
                world.pushVehicle(l, vehicle.id);
                lua_rawseti(l, -2, index++);
            }
            if (operation == ListMethod::Iterator) {
                auto* iterator = static_cast<VehicleIterator*>(lua_newuserdatauv(l, sizeof(VehicleIterator), 1));
                *iterator = {owner, 1};
                luaL_setmetatable(l, iteratorClass);
                lua_pushvalue(l, -2);
                lua_setiuservalue(l, -2, 1);
            }
            break;
        }
    }
    return 1;
}

int LuaGrid::vehicleIteratorQuery(lua_State* l)
{
    const ReadableScope memory;
    const auto& world = grid(l);
    auto& iterator = *static_cast<VehicleIterator*>(luaL_checkudata(l, 1, iteratorClass));
    if (!world.tileImage() || iterator.generation != world.generation)
        return luaL_error(l, "The vehicle iterator belongs to a world that is no longer active");
    lua_getiuservalue(l, 1, 1);
    const bool hasNext = iterator.next <= static_cast<lua_Integer>(lua_rawlen(l, -1));
    if (static_cast<IteratorMethod>(lua_tointeger(l, lua_upvalueindex(2))) == IteratorMethod::HasNext) {
        lua_pushboolean(l, hasNext);
    } else {
        if (!hasNext)
            return luaL_error(l, "The vehicle iterator is exhausted");
        lua_rawgeti(l, -1, iterator.next++);
    }
    return 1;
}

int LuaGrid::vehicleById(lua_State* l)
{
    auto& world = grid(l);
    const auto id = luaL_checkinteger(l, 1);
    world.loadVehicles();
    if (world.tileImage() && id >= 0 && id <= UINT32_MAX && findVehicle(world.vehicles, static_cast<uint32_t>(id)))
        world.pushVehicle(l, static_cast<uint32_t>(id));
    else
        lua_pushnil(l);
    return 1;
}

int LuaGrid::vehicleValue(lua_State* l)
{
    const ReadableScope memory;
    auto& world = grid(l);
    const auto* image = world.tileImage();
    const auto& handle = *static_cast<const VehicleHandle*>(luaL_checkudata(l, 1, vehicleClass));
    if (!image || handle.generation != world.generation)
        return luaL_error(l, "The vehicle belongs to a world that is no longer active");
    world.loadVehicles();
    const auto* vehicle = findVehicle(world.vehicles, handle.id);
    const auto property = static_cast<Property>(lua_tointeger(l, lua_upvalueindex(2)));
    if (property == Property::Removed) {
        lua_pushboolean(l, vehicle == nullptr);
        return 1;
    }
    if (!vehicle) {
        lua_pushnil(l);
        return 1;
    }

    switch (property) {
        case Property::Id: lua_pushinteger(l, vehicle->id); break;
        case Property::X: lua_pushnumber(l, vehicle->x); break;
        case Property::Y: lua_pushnumber(l, vehicle->y); break;
        case Property::Z: lua_pushnumber(l, vehicle->z); break;
        case Property::Square: world.pushSquare(l, vehicle->x, vehicle->y, vehicle->z); break;
        case Property::Skin: lua_pushinteger(l, vehicle->skin); break;
        case Property::EngineRunning: lua_pushboolean(l, vehicle->engineRunning); break;
        case Property::Speed: lua_pushnumber(l, vehicle->speedKmHour); break;
        case Property::Towing:
        case Property::TowedBy: {
            const uint32_t id = property == Property::Towing ? vehicle->towing : vehicle->towedBy;
            if (id && findVehicle(world.vehicles, id))
                world.pushVehicle(l, id);
            else
                lua_pushnil(l);
            break;
        }
        case Property::ScriptName: {
            const auto name = nativeVehicleScriptName(image, vehicle->definition);
            if (name.empty()) {
                lua_pushnil(l);
            } else if (name.find('.') == std::string_view::npos) {
                lua_pushliteral(l, "Base.");
                lua_pushlstring(l, name.data(), name.size());
                lua_concat(l, 2);
            } else {
                lua_pushlstring(l, name.data(), name.size());
            }
            break;
        }
        case Property::ModData:
            pushObjectModData(l, "vehicle:" + std::to_string(vehicle->id));
            break;
        case Property::Seat:
        case Property::IsDriver: {
            const auto seat = nativePlayerVehicle(image);
            world.localPlayer(l);
            const bool matches = lua_type(l, -1) == LUA_TUSERDATA && lua_rawequal(l, 2, -1);
            lua_pop(l, 1);
            const int index = matches && seat && seat->id == vehicle->id ? seat->seat : -1;
            if (property == Property::IsDriver)
                lua_pushboolean(l, index == 0);
            else
                lua_pushinteger(l, index);
            break;
        }
        case Property::SeatCount:
            lua_pushinteger(l, static_cast<lua_Integer>(nativeVehicleOccupancy(image, *vehicle).seatCount));
            break;
        case Property::Driver:
        case Property::Occupant: {
            const auto index = property == Property::Driver ? 0 : luaL_checkinteger(l, 2);
            const auto seat = nativePlayerVehicle(image);
            if (seat && seat->id == vehicle->id && seat->seat == index)
                world.localPlayer(l);
            else
                lua_pushnil(l);
            break;
        }
        case Property::Intersects: {
            const auto x = luaL_checkinteger(l, 2);
            const auto y = luaL_checkinteger(l, 3);
            const auto z = luaL_checkinteger(l, 4);
            lua_pushboolean(l, x >= 0 && x < 65536 && y >= 0 && y < 65536 && z >= -32 && z < 32 &&
                vehicleIntersectsTile(*vehicle, static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)));
            break;
        }
        case Property::PartCount:
            lua_pushinteger(l, static_cast<lua_Integer>(world.cachedVehicleParts(*vehicle).size()));
            break;
        case Property::PartByIndex: {
            const auto index = luaL_checkinteger(l, 2);
            if (index >= 0 && static_cast<size_t>(index) < world.cachedVehicleParts(*vehicle).size())
                world.pushVehiclePart(l, 1, vehicle->id, index);
            else
                lua_pushnil(l);
            break;
        }
        case Property::PartById: {
            const std::string_view name = luaL_checkstring(l, 2);
            const auto& parts = world.cachedVehicleParts(*vehicle);
            for (int index = 0; index < static_cast<int>(parts.size()); ++index) {
                const auto& part = parts[static_cast<size_t>(index)];
                if (part && part->name == name) {
                    world.pushVehiclePart(l, 1, vehicle->id, index);
                    return 1;
                }
            }
            lua_pushnil(l);
            break;
        }
        case Property::AccessPart: {
            const auto index = luaL_checkinteger(l, 2);
            const bool supplied = lua_type(l, 3) == LUA_TUSERDATA;
            world.localPlayer(l);
            const bool player = supplied && lua_type(l, -1) == LUA_TUSERDATA && lua_rawequal(l, 3, -1);
            lua_pushboolean(l, player && world.canReachVehiclePart(*vehicle, index));
            break;
        }
        case Property::Sprite:
            // Vehicle visuals come from the native model renderer.
            lua_pushnil(l);
            break;
        case Property::Removed: break;
    }
    return 1;
}

int LuaGrid::vehiclePartValue(lua_State* l)
{
    const ReadableScope memory;
    auto& world = grid(l);
    const auto* image = world.tileImage();
    const auto& handle = *static_cast<const VehiclePartHandle*>(luaL_checkudata(l, 1, partClass));
    if (!image || handle.generation != world.generation)
        return luaL_error(l, "The vehicle part belongs to a world that is no longer active");
    world.loadVehicles();
    const auto* vehicle = findVehicle(world.vehicles, handle.vehicle);
    std::optional<NativeVehiclePart> part;
    if (vehicle) {
        const auto& parts = world.cachedVehicleParts(*vehicle);
        if (handle.index >= 0 && static_cast<size_t>(handle.index) < parts.size())
            part = parts[static_cast<size_t>(handle.index)];
    }
    if (!part) {
        lua_pushnil(l);
        return 1;
    }
    switch (static_cast<PartProperty>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case PartProperty::Id: lua_pushlstring(l, part->name.data(), part->name.size()); break;
        case PartProperty::Index: lua_pushinteger(l, handle.index); break;
        case PartProperty::Vehicle: lua_getiuservalue(l, 1, 1); break;
        case PartProperty::SeatNumber: lua_pushinteger(l, part->storage ? part->seat : -1); break;
        case PartProperty::IsSeat: lua_pushboolean(l, part->storage && part->seat >= 0); break;
        case PartProperty::ModData: {
            const auto key = "vehicle-part:" + std::to_string(vehicle->id) + ":" + std::string(part->name);
            pushObjectModData(l, key);
            break;
        }
        case PartProperty::Inventory: {
            auto owner = part->inventory;
            if (!owner && !eightELayout() && part->storage && world.canReachVehiclePart(*vehicle, handle.index))
                owner = exploreVehiclePart(image, world.context, *vehicle, handle.index);
            lua_getiuservalue(l, 1, 1);
            world.inventory->pushVehicleInventory(l, owner, -1, 1);
            break;
        }
    }
    return 1;
}
}

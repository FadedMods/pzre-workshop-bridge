#include "lua_grid.hpp"
#include "lua_inventory.hpp"
#include "lua_mod_data.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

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
    IsDriver, SeatCount, Intersects, PartCount, PartByIndex, PartById, AccessPart, Sprite, Removed, Script,
    Basis, Passenger, Quality, HasData, Headlights, Hotwired, Pose, Remove, Awake, SetLights, Power, Engine };
enum class PartProperty { Id, Index, Vehicle, Inventory, SeatNumber, IsSeat, ModData, HasData, Condition, Amount, Capacity,
    Installed, Area, Open, Locked, Container, SetCondition, SetAmount, SetOpen, SetLocked, Repair };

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

void LuaGrid::prepareVehicleItems(const Config& config)
{
    // The installed part ID is one-based in the active items bake. Keep the
    // same row filter as items_load, including workshop-added definitions.
    vehicleItemCapacities.clear();
    const std::string path = "data/items/items.txt";
    const auto baked = config.bakedAssets.find(path);
    std::ifstream input(std::filesystem::u8path(baked == config.bakedAssets.end() ? path : baked->second));
    std::string line;
    unsigned index = 0;
    while (std::getline(input,line)) {
        if (line.empty() || line[0]=='#' || std::count(line.begin(),line.end(),'\t') < 5) continue;
        if (++index > UINT16_MAX) break;
        const auto pos = line.find("\tvpart=");
        if (pos == std::string::npos) continue;
        std::istringstream fields(line.substr(pos+7));
        char comma;
        float maximum, other, scales;
        if (fields >> maximum >> comma >> other >> comma >> other >> comma >> other >> comma >> other >> comma >> scales
                && std::isfinite(maximum) && maximum >= 0.f)
            vehicleItemCapacities.emplace(static_cast<uint16_t>(index),PartCapacity{maximum,scales != 0.f});
    }
}

float LuaGrid::partCapacity(const NativeVehiclePart& part) const noexcept
{
    if (part.name == "Battery") return 1.f;
    if (!part.storage) return 0.f;
    const auto item = vehicleItemCapacities.find(part.installedItem);
    if (item == vehicleItemCapacities.end()) return std::max(0.f,part.capacity);
    const auto capacity = part.capacity > 0.f ? part.capacity : item->second.maximum;
    return item->second.scales && capacity > 0.f ?
        std::max(1.f,std::floor(capacity * part.condition / 100.f)) : capacity;
}

void LuaGrid::addVehicleExtents(lua_State* l, const unsigned char* image, uint16_t definition)
{
    if (eightELayout() && image) {
        lua_pushlightuserdata(l,const_cast<unsigned char*>(image));
        lua_pushinteger(l,definition);
        lua_pushcclosure(l, [](lua_State* state) {
            const ReadableScope memory;
            const auto* base = static_cast<const unsigned char*>(lua_touserdata(state,lua_upvalueindex(1)));
            const auto id = static_cast<uint16_t>(lua_tointeger(state,lua_upvalueindex(2)));
            const auto* name = luaL_checkstring(state,2);
            const auto area = vehicleScriptArea(base,id,name);
            if (!area) { lua_pushnil(state); return 1; }
            lua_createtable(state,0,5);
            lua_pushstring(state,name);
            lua_setfield(state,-2,"id");
            size_t i = 0;
            for (const char* axis : {"x","y","w","h"}) {
                lua_pushnumber(state,(*area)[i++]);
                lua_setfield(state,-2,axis);
            }
            return 1;
        },2);
        lua_setfield(l,-2,"getAreaById");
        if (const auto force = vehicleScriptForce(image,definition)) {
            lua_pushnumber(l,*force);
            lua_pushcclosure(l,[](lua_State* state){ lua_pushvalue(state,lua_upvalueindex(1)); return 1; },1);
            lua_setfield(l,-2,"getEngineForce");
        }
    }
    const auto extents = nativeVehicleExtents(image, definition);
    if (!extents)
        return;
    for (const auto value : *extents)
        lua_pushnumber(l, value);
    lua_pushcclosure(l, [](lua_State* state) {
        lua_createtable(state, 0, 3);
        int index = 1;
        for (const auto* axis : {"x", "y", "z"}) {
            lua_pushvalue(state, lua_upvalueindex(index));
            lua_pushcclosure(state, [](lua_State* current) {
                lua_pushvalue(current, lua_upvalueindex(1));
                return 1;
            }, 1);
            lua_setfield(state, -2, axis);
            ++index;
        }
        return 1;
    }, 3);
    lua_setfield(l, -2, "getExtents");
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
        method("getScript", vehicleValue, Property::Script);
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
        method("getEngineQuality", vehicleValue, Property::Quality);
        method("getEnginePower", vehicleValue, Property::Power);
        method("setEngineFeature", vehicleValue, Property::Engine);
        method("getHeadlightsOn", vehicleValue, Property::Headlights);
        method("isHotwired", vehicleValue, Property::Hotwired);
        method("hasModData", vehicleValue, Property::HasData);
        method("_workshopBasis", vehicleValue, Property::Basis);
        method("_workshopSeat", vehicleValue, Property::Passenger);
        method("_workshopPose", vehicleValue, Property::Pose);
        method("_workshopRemove", vehicleValue, Property::Remove);
        method("setPhysicsActive", vehicleValue, Property::Awake);
        method("setHeadlightsOn", vehicleValue, Property::SetLights);
        // Keep vanilla PZ:RE native vehicle physics authoritative: expose safe telemetry getters and
        // block mod Lua physics-override setters (BetterVehicleDynamics, tsarslib, amclub, etc.) as no-ops.
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 800.0); return 1; });
        lua_setfield(l, -2, "getMass");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 100.0); return 1; });
        lua_setfield(l, -2, "getMaxSpeed");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
        lua_setfield(l, -2, "isPhysicsActive");
        for (const char* blocked : {
                "setMass", "setEngineForce", "setBrakingForce", "applyImpulse", "applyForce",
                "setMaxSpeed", "setRegulatorSpeed", "setCurrentSpeed", "setForceBrake", "setAngle" }) {
            lua_pushcfunction(l, [](lua_State*) { return 0; });
            lua_setfield(l, -2, blocked);
        }
        lua_pushlightuserdata(l,this);
        lua_pushcclosure(l,[](lua_State* state) {
            auto& world=grid(state);
            size_t length=0;
            const auto* script=luaL_checklstring(state,1,&length);
            const auto x=static_cast<float>(luaL_checknumber(state,2));
            const auto y=static_cast<float>(luaL_checknumber(state,3));
            const auto z=static_cast<float>(luaL_checknumber(state,4));
            const auto degrees=static_cast<float>(luaL_checknumber(state,5));
            const auto skin=luaL_optinteger(state,6,-1);
            if (world.placedThisFrame>=32 || skin<-1 || skin>255 || !world.playerPosition) return 0;
            const auto id=placeScriptVehicle(world.tileImage(),world.context,{script,length},
                                             x,y,z,degrees,static_cast<int>(skin));
            if (!id) return 0;
            ++world.placedThisFrame;
            world.scriptVehicles[id]=world.generation;
            world.vehiclesLoaded=false;
            world.vehiclePartCache.erase(id);
            world.pushVehicle(state,id);
            return 1;
        },1);
        lua_setglobal(l,"pzrePlaceVehicle");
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
        if (eightELayout()) {
            method("hasModData", vehiclePartValue, PartProperty::HasData);
            method("getArea", vehiclePartValue, PartProperty::Area);
            method("getCondition", vehiclePartValue, PartProperty::Condition);
            method("getContainerCapacity", vehiclePartValue, PartProperty::Capacity);
            method("getContainerContentAmount", vehiclePartValue, PartProperty::Amount);
            method("isInventoryItemUninstalled", vehiclePartValue, PartProperty::Installed);
            method("isContainer", vehiclePartValue, PartProperty::Container);
            method("_isOpen", vehiclePartValue, PartProperty::Open);
            method("_isLocked", vehiclePartValue, PartProperty::Locked);
            method("setCondition", vehiclePartValue, PartProperty::SetCondition);
            method("setContainerContentAmount", vehiclePartValue, PartProperty::SetAmount);
            method("_setOpen", vehiclePartValue, PartProperty::SetOpen);
            method("_setLocked", vehiclePartValue, PartProperty::SetLocked);
            method("repair", vehiclePartValue, PartProperty::Repair);
        }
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
        case Property::SetLights:
        case Property::Awake:
        case Property::Remove:
        case Property::Pose: {
            const bool remove=property==Property::Remove;
            if (remove && world.scriptVehicles.find(vehicle->id)==world.scriptVehicles.end()) {
                lua_pushboolean(l,false);
                break;
            }
            const auto op=remove ? VehicleEdit::Remove : property==Property::Pose ? VehicleEdit::Position :
                property==Property::Awake ? VehicleEdit::Awake : VehicleEdit::Headlights;
            const bool pose=op==VehicleEdit::Position;
            const bool changed=editScriptVehicle(image,world.context,*vehicle,op,
                pose ? static_cast<float>(luaL_checknumber(l,2)) : static_cast<float>(lua_toboolean(l,2)),
                pose ? static_cast<float>(luaL_checknumber(l,3)) : 0.f,
                pose ? static_cast<float>(luaL_checknumber(l,4)) : 0.f);
            if (changed && (remove || pose)) {
                world.vehiclesLoaded=false;
                if (remove) {
                    world.scriptVehicles.erase(handle.id);
                    world.vehiclePartCache.clear();
                    world.vehiclePartsLoaded=false;
                }
            }
            lua_pushboolean(l,changed);
            break;
        }
        case Property::Basis:
            if (!vehicle->footprint) return 0;
            lua_pushnumber(l, vehicle->footprint->axisX);
            lua_pushnumber(l, vehicle->footprint->axisY);
            return 2;
        case Property::Passenger: {
            const auto index = luaL_checkinteger(l, 2);
            if (index < 0 || index >= 16) return 0;
            const auto seat = workshopSeat(image, *vehicle, static_cast<int>(index));
            if (!seat) return 0;
            for (const auto& v : {seat->inside, seat->outside})
                for (float number : v) lua_pushnumber(l, number);
            lua_pushlstring(l, seat->door.data(), seat->door.size());
            const auto occupied = nativeVehicleOccupancy(image, *vehicle);
            lua_pushboolean(l, !occupied.available || static_cast<size_t>(index) >= occupied.actors.size() ||
                occupied.actors[static_cast<size_t>(index)] != 0);
            return 8;
        }
        case Property::Engine: {
            // The fork derives loudness from installed parts.
            const auto quality=static_cast<float>(luaL_checknumber(l,2));
            const auto power=static_cast<float>(luaL_checknumber(l,4));
            lua_pushboolean(l,editScriptVehicle(image,world.context,*vehicle,VehicleEdit::Engine,quality,power,0.f));
            break;
        }
        case Property::Power:
        case Property::Quality:
        case Property::Headlights:
        case Property::Hotwired: {
            const auto data = nativeVehicleDashboard(image, *vehicle);
            if (!data) return 0;
            if (property == Property::Quality) lua_pushinteger(l, data->quality);
            else if (property == Property::Power) lua_pushnumber(l, data->power);
            else lua_pushboolean(l, property == Property::Headlights ? data->headlights : data->hotwired);
            break;
        }
        case Property::HasData:
            peekObjectModData(l, "vehicle:" + std::to_string(vehicle->id));
            lua_pushboolean(l, lua_istable(l, -1));
            break;
        case Property::Towing:
        case Property::TowedBy: {
            const uint32_t id = property == Property::Towing ? vehicle->towing : vehicle->towedBy;
            if (id && findVehicle(world.vehicles, id))
                world.pushVehicle(l, id);
            else
                lua_pushnil(l);
            break;
        }
        case Property::Script:
        case Property::ScriptName: {
            if (property == Property::Script)
                lua_createtable(l, 0, 2);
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
            if (property == Property::Script) {
                lua_pushcclosure(l, [](lua_State* current) {
                    lua_pushvalue(current, lua_upvalueindex(1));
                    return 1;
                }, 1);
                lua_setfield(l, -2, "getFullName");
                addVehicleExtents(l, image, vehicle->definition);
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
            lua_pushboolean(l, x >= 0 && x < worldTileLimit() && y >= 0 && y < worldTileLimit() && z >= -32 && z < 32 &&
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
    const auto property = static_cast<PartProperty>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (property) {
        case PartProperty::Condition: lua_pushinteger(l, part->condition); break;
        case PartProperty::Amount: lua_pushnumber(l, part->amount); break;
        case PartProperty::Capacity: lua_pushnumber(l, world.partCapacity(*part)); break;
        case PartProperty::Container: lua_pushboolean(l, part->storage); break;
        case PartProperty::Open: lua_pushboolean(l, part->open); break;
        case PartProperty::Locked: lua_pushboolean(l, part->locked); break;
        case PartProperty::Installed: lua_pushboolean(l, part->installedItem == 0); break;
        case PartProperty::Area:
            if (!part->area.empty()) lua_pushlstring(l, part->area.data(), part->area.size());
            else lua_pushnil(l);
            break;
        case PartProperty::HasData:
            peekObjectModData(l, "vehicle-part:" + std::to_string(vehicle->id) + ":" + std::string(part->name));
            lua_pushboolean(l, lua_istable(l, -1));
            break;
        case PartProperty::SetCondition:
        case PartProperty::SetAmount:
        case PartProperty::SetOpen:
        case PartProperty::SetLocked:
        case PartProperty::Repair: {
            const auto op = property == PartProperty::SetCondition ? PartEdit::Condition :
                property == PartProperty::SetAmount ? PartEdit::Amount : property == PartProperty::SetOpen ? PartEdit::Open :
                property == PartProperty::SetLocked ? PartEdit::Locked : PartEdit::Repair;
            float value = 0;
            if (op == PartEdit::Open || op == PartEdit::Locked) {
                luaL_checktype(l, 2, LUA_TBOOLEAN);
                value = static_cast<float>(lua_toboolean(l, 2));
            } else if (op != PartEdit::Repair) value = static_cast<float>(luaL_checknumber(l, 2));
            const bool changed = editVehiclePart(image, *vehicle, handle.index, op, value, world.partCapacity(*part));
            if (changed)
                world.vehiclePartCache.at(vehicle->id)[static_cast<size_t>(handle.index)] =
                    nativeVehiclePart(image, *vehicle, handle.index);
            lua_pushboolean(l, changed);
            break;
        }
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

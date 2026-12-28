#include "lua_global_objects.hpp"
#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <stdexcept>

namespace pzre {
namespace {
constexpr char saveKey[] = "pzre.global-objects";

// The stock Lua classes derive their systems and objects from the ModData
// tables returned here. Keep those tables live and save only declared fields.
constexpr char bindings[] = R"lua(
local List, Object, System = {}, {}, {}
List.__index, Object.__index, System.__index = List, Object, System
local server, client = {}, {}
local saved = {}
local worldActive = false
local stockWorldVersion = 251

local function list(values)
    return setmetatable(values or {}, List)
end

function List:size() return #self end
function List:isEmpty() return #self == 0 end
function List:get(index) return self[index + 1] end
function List:contains(value)
    for _, item in ipairs(self) do if item == value then return true end end
    return false
end

local function coordinate(x, y, z)
    x, y, z = math.tointeger(x), math.tointeger(y), math.tointeger(z)
    local edge = pzreWorldTileLimit or 65536
    assert(x and y and z and x >= 0 and x < edge and y >= 0 and y < edge and z >= -32 and z < 32,
        "Invalid global-object square")
    return ((z + 32) * edge + x) * edge + y
end

local function chunkKey(x, y)
    return (x // 8) * (pzreWorldChunkAxis or 8192) + y // 8
end

local function insertAt(system, object)
    local key = coordinate(object.x, object.y, object.z)
    assert(not system.locations[key], "A global object already occupies this square")
    system.locations[key] = object
    local chunk = chunkKey(object.x, object.y)
    local entries = system.chunks[chunk]
    if not entries then entries = {}; system.chunks[chunk] = entries end
    entries[key] = object
end

local function removeAt(system, object)
    local key = coordinate(object.x, object.y, object.z)
    system.locations[key] = nil
    local chunk = chunkKey(object.x, object.y)
    local entries = system.chunks[chunk]
    entries[key] = nil
    if not next(entries) then system.chunks[chunk] = nil end
end

local function setOf(keys)
    local result = {}
    -- Stock SCampfireSystem and SFeedingTroughSystem pass nil for "no system keys".
    if keys == nil then return result end
    for _, name in pairs(keys) do
        if type(name) == "string" then result[name] = true end
    end
    return result
end

local function selectFields(data, keys)
    local out = {}
    for key in pairs(keys) do out[key] = rawget(data, key) end
    return out
end

local function importFields(target, source, keys)
    for key in pairs(keys) do target[key] = source[key] end
end

function Object:getX() return self.x end
function Object:getY() return self.y end
function Object:getZ() return self.z end
function Object:getSystem() return self.system end
function Object:getModData() return self.data end

function Object:getSquare()
    local cell = getCell()
    return cell and cell:getGridSquare(self.x, self.y, self.z) or nil
end

function Object:getIsoObject()
    local data = self.system and self.system.data
    return data and data.getIsoObjectAt and data:getIsoObjectAt(self.x, self.y, self.z) or nil
end

function Object:isValidIsoObject(object)
    local data = self.system and self.system.data
    return data and data.isValidIsoObject and data:isValidIsoObject(object) or false
end

function Object:setLocation(x, y, z)
    local system = assert(self.system, "Global object is removed")
    local key = coordinate(x, y, z)
    if self.x == x and self.y == y and self.z == z then return end
    assert(not system.locations[key], "A global object already occupies this square")
    removeAt(system, self)
    self.x, self.y, self.z = x, y, z
    insertAt(system, self)
end

function Object:destroyThisObject()
    if self.system then self.system:removeObject(self) end
end

function System:getName() return self.name end
function System:getModData() return self.data end
function System:getObjectCount() return #self.objects end
function System:getObjectByIndex(index) return self.objects[index + 1] end
function System:loadedWorldVersion() return self.version end
function System:setModDataKeys(keys) self.modKeys = setOf(keys) end
function System:setObjectModDataKeys(keys) self.objectKeys = setOf(keys) end
function System:setObjectSyncKeys(keys) self.syncKeys = setOf(keys) end

function System:getObjectAt(x, y, z)
    if y == nil and x then x, y, z = x:getX(), x:getY(), x:getZ() end
    if x == nil then return nil end
    return self.locations[coordinate(x, y, z)]
end

function System:newObject(x, y, z)
    assert(worldActive and self.active, "A global object requires an active world")
    local object = setmetatable({system = self, x = x, y = y, z = z, data = {}}, Object)
    insertAt(self, object)
    self.objects[#self.objects + 1] = object
    return object
end

function System:removeObject(object)
    assert(object and object.system == self and self.active, "Global object does not belong to this world")
    removeAt(self, object)
    object.system = nil
    for i, value in ipairs(self.objects) do
        if value == object then table.remove(self.objects, i); break end
    end
end

function System:hasObjectsInChunk(x, y) return self.chunks[x * (pzreWorldChunkAxis or 8192) + y] ~= nil end

function System:getObjectsInChunk(x, y)
    local result = list()
    for _, object in pairs(self.chunks[x * (pzreWorldChunkAxis or 8192) + y] or {}) do result[#result + 1] = object end
    return result
end

function System:getObjectsAdjacentTo(x, y, z)
    local result = list()
    for dy = -1, 1 do
        for dx = -1, 1 do
            local xx, yy = x + dx, y + dy
            if (dx ~= 0 or dy ~= 0) and xx >= 0 and xx < (pzreWorldTileLimit or 65536) and yy >= 0 and yy < (pzreWorldTileLimit or 65536) then
                local object = self:getObjectAt(xx, yy, z)
                if object then result[#result + 1] = object end
            end
        end
    end
    return result
end

function System:allocList() return list() end
function System:finishedWithList(values)
    for i = #values, 1, -1 do values[i] = nil end
end

function System:sendCommand(command, player, args)
    if self.authoritative then
        local receiving = client.byName[self.name]
        if receiving and receiving.data.OnServerCommand then
            receiving.data:OnServerCommand(command, player)
        end
    else
        local receiving = server.byName[self.name]
        if receiving and receiving.data.OnClientCommand then
            receiving.data:OnClientCommand(command, player, args)
        end
    end
end

function System:getInitialStateForClient()
    return self.data.getInitialStateForClient and self.data:getInitialStateForClient() or nil
end

function System:addGlobalObjectOnClient(object)
    local receiver = client.byName[self.name]
    if not self.authoritative or not receiver or receiver:getObjectAt(object.x, object.y, object.z) then return end
    -- The vanilla client Lua class owns the wrapper over the client-side object.
    if receiver.data.newLuaObjectAt then
        receiver.data:newLuaObjectAt(object.x, object.y, object.z)
    else
        receiver:newObject(object.x, object.y, object.z)
    end
    self:updateGlobalObjectOnClient(object)
end

function System:updateGlobalObjectOnClient(object)
    local receiver = client.byName[self.name]
    local other = receiver and receiver:getObjectAt(object.x, object.y, object.z)
    if not self.authoritative or not other then return end
    importFields(other.data, object.data, self.syncKeys)
    if receiver.data.OnLuaObjectUpdated then receiver.data:OnLuaObjectUpdated(other.data) end
end

function System:removeGlobalObjectOnClient(object)
    local receiver = client.byName[self.name]
    local other = receiver and receiver:getObjectAt(object.x, object.y, object.z)
    if self.authoritative and other then receiver:removeObject(other) end
end

local function makeRegistry(lookup, authoritative)
    lookup.byName, lookup.order = {}, {}
    local api = {}
    function api.getSystemCount() return #lookup.order end
    function api.getSystemByIndex(index) return lookup.order[index + 1] end
    function api.getSystemByName(name) return lookup.byName[name] end

    function api.newSystem(name)
        assert(worldActive and type(name) == "string" and name ~= "", "A global object system needs an active world")
        assert(not lookup.byName[name], "Global object system already exists")
        local previous = authoritative and saved[name] or nil
        local system = setmetatable({ name = name, active = true, authoritative = authoritative,
            objects = {}, locations = {}, chunks = {},
            version = previous and previous.version or -1,
            data = previous and previous.data or {}, modKeys = {}, objectKeys = {}, syncKeys = {} }, System)
        lookup.byName[name], lookup.order[#lookup.order + 1] = system, system
        if previous then
            for _, row in ipairs(previous.objects or {}) do
                local object = system:newObject(row.x, row.y, row.z)
                object.data = row.data or {}
            end
        elseif not authoritative then
            local authority = server.byName[name]
            local initial = authority and authority:getInitialStateForClient()
            if type(initial) == "table" then
                for key, value in pairs(initial) do system.data[key] = value end
            end
            if authority then
                for _, source in ipairs(authority.objects) do
                    local object = system:newObject(source.x, source.y, source.z)
                    importFields(object.data, source.data, authority.syncKeys)
                end
            end
        end
        return system
    end

    function api.registerSystem(name) return lookup.byName[name] or api.newSystem(name) end
    return api
end

SGlobalObjects = makeRegistry(server, true)
CGlobalObjects = makeRegistry(client, false)

local function clearWorld()
    worldActive = false
    for _, registry in ipairs({server, client}) do
        for _, system in ipairs(registry.order) do system.active = false end
        registry.byName, registry.order = {}, {}
    end
    saved = {}
end

local function beginWorld(input)
    clearWorld()
    if type(input) == "table" and input.schema == 1 and type(input.systems) == "table" then
        saved = input.systems
    end
    worldActive = true
end

local function captureWorld()
    local systems = {}
    for name, previous in pairs(saved) do systems[name] = previous end
    for _, system in ipairs(server.order) do
        local row = {version = stockWorldVersion, data = selectFields(system.data, system.modKeys), objects = {}}
        for _, object in ipairs(system.objects) do
            row.objects[#row.objects + 1] = {x = object.x, y = object.y, z = object.z,
                data = selectFields(object.data, system.objectKeys)}
        end
        systems[system.name] = row
    end
    return {schema = 1, systems = systems}
end

Events.OnTick.Add(function()
    for _, system in ipairs(server.order) do
        local data = system.data
        if type(data.update) == "function" then data:update() end
    end
end)

return {beginWorld, captureWorld, clearWorld}
)lua";

void callback(lua_State* l, int reference, int index)
{
    lua_rawgeti(l, LUA_REGISTRYINDEX, reference);
    lua_rawgeti(l, -1, index);
    lua_remove(l, -2);
}

void reportFailure(lua_State* l)
{
    log("Global object system", lua_tostring(l, -1));
    lua_pop(l, 1);
}
}

void LuaGlobalObjects::expose(lua_State* l)
{
    if (luaL_loadbuffer(l, bindings, sizeof(bindings) - 1, "PZ:RE global objects") != LUA_OK ||
        lua_pcall(l, 0, 1, 0) != LUA_OK)
        throw std::runtime_error(lua_tostring(l, -1));
    callbacks = luaL_ref(l, LUA_REGISTRYINDEX);
}

void LuaGlobalObjects::load(lua_State* l)
{
    if (networkRole() != NetworkRole::Standalone)
        return;
    callback(l, callbacks, 1);
    pushObjectModData(l, saveKey);
    lua_getfield(l, -1, "snapshot");
    lua_remove(l, -2);
    loaded = lua_pcall(l, 1, 0, 0) == LUA_OK;
    if (!loaded)
        reportFailure(l);
}

void LuaGlobalObjects::save(lua_State* l) const
{
    if (!loaded)
        return;
    pushObjectModData(l, saveKey);
    callback(l, callbacks, 2);
    if (lua_pcall(l, 0, 1, 0) == LUA_OK)
        lua_setfield(l, -2, "snapshot");
    else
        reportFailure(l);
    lua_pop(l, 1);
}

void LuaGlobalObjects::clear(lua_State* l)
{
    if (!loaded)
        return;
    loaded = false;
    callback(l, callbacks, 3);
    if (lua_pcall(l, 0, 0, 0) != LUA_OK)
        reportFailure(l);
}
}

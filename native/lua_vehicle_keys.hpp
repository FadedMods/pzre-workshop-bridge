#pragma once
namespace pzre {
// Vehicle keys. The fork keeps no key ids. A vehicle gets one the first time it is asked, kept in its ModData,
// which is saved with the vehicle as stock saves its random keyId. A key item keeps its id in its own ModData
// (stock's default, -1, means no key). createVehicleKey makes the stock Base.CarKey for the vehicle and
// haveThisKeyId finds a key in a container or in a key ring or bag inside it. Real methods are never replaced.
inline constexpr char vehicleKeyApi[] = R"lua(
local KEY = "pzre.keyId"
local classes = rawget(_G, "__classmetatables")
local function methods(javaName)
    local holder = type(classes) == "table" and classes[javaName] or nil
    local index = type(holder) == "table" and holder.__index or nil
    return type(index) == "table" and index or nil
end
local function define(index, name, fn)
    if type(index) == "table" and rawget(index, name) == nil then index[name] = fn end
end
local function itemKeyId(self)
    local data = self:getModData()
    return type(data) == "table" and tonumber(data[KEY]) or -1
end
local function setItemKeyId(self, id)
    local data = self:getModData()
    if type(data) == "table" then data[KEY] = tonumber(id) or -1 end
end
-- A detached item's __index is either its metatable or (8e family) a function that reads the metatable first.
local detached = pzreBridgeMetatable("pzre.DetachedInventoryItem")
if type(detached) == "table" and type(rawget(detached, "__index")) == "table" then detached = rawget(detached, "__index") end
for _, index in pairs({methods("InventoryItem"), type(detached) == "table" and detached or nil}) do
    define(index, "getKeyId", itemKeyId)
    define(index, "setKeyId", setItemKeyId)
end
local function findKey(list, id, depth)
    if not list or depth > 3 then return nil end
    for i = 0, list:size() - 1 do
        local item = list:get(i)
        if item and item.getKeyId and item:getKeyId() == id then return item end
        local inner = item and item.getInventory and item:getInventory()
        if type(inner) ~= "nil" and type(inner) ~= "boolean" and inner.getItems then
            local found = findKey(inner:getItems(), id, depth + 1)
            if found then return found end
        end
    end
end
pzreFindKey = function(container, id)
    id = tonumber(id)
    if not id or id < 0 or not container or not container.getItems then return nil end
    return findKey(container:getItems(), id, 0)
end
define(methods("ItemContainer"), "haveThisKeyId", pzreFindKey)
local car = methods("BaseVehicle")
define(car, "getKeyId", function(self)
    local data = self:getModData()
    local id = type(data) == "table" and tonumber(data[KEY]) or nil
    if not id and type(data) == "table" then
        id = ZombRand(100000000)
        data[KEY] = id
    end
    return id or -1
end)
define(car, "createVehicleKey", function(self)
    local key = instanceItem("Base.CarKey")
    if key and key.setKeyId then key:setKeyId(self:getKeyId()) end
    return key
end)
)lua";
}

require "Map/SGlobalObjectSystem"
require "Map/SGlobalObject"
require "Map/CGlobalObjectSystem"
require "Map/CGlobalObject"

local key = "WorkshopBridge.GlobalObjectsProbe"
local ServerObject = SGlobalObject:derive("BridgeGlobalProbeObject")
local Server = SGlobalObjectSystem:derive("BridgeGlobalProbeSystem")
local ClientObject = CGlobalObject:derive("BridgeClientGlobalProbeObject")
local Client = CGlobalObjectSystem:derive("BridgeClientGlobalProbeSystem")

function Server:new() return SGlobalObjectSystem.new(self, key) end
function Server:newLuaObject(object) return ServerObject:new(self, object) end
function Server:initSystem()
    self.system:setModDataKeys({"total"})
    self.system:setObjectModDataKeys({"charge"})
    self.system:setObjectSyncKeys({"charge"})
end
function Server:OnClientCommand(command, player, args)
    assert(command == "charge" and player == getPlayer())
    local entry = assert(self:getLuaObjectAt(args.x, args.y, 0))
    entry.charge = args.charge
    entry:updateOnClient()
    self:sendCommand("charged", {value = entry.charge})
end

function Client:new() return CGlobalObjectSystem.new(self, key) end
function Client:newLuaObject(object) return ClientObject:new(self, object) end
function Client:OnServerCommand(command, args)
    assert(command == "charged")
    self.received = args.value
end

SGlobalObjectSystem.RegisterSystemClass(Server)
CGlobalObjectSystem.RegisterSystemClass(Client)

local checked, ready
Events.OnInitGlobalModData.Add(function(isNew)
    checked = false
    ready = phase == "create" or not isNew
end)
Events.OnTick.Add(function()
    if checked or not ready then return end
    local player = getPlayer()
    if not player or player:DistToSquared(8066.5, 11711.5) > 1 then return end
    local s, c = assert(Server.instance), assert(Client.instance)
    local x, y, z = 8067, 11711, 0
    local current = getCell():getGridSquare(x, y, z)
    if not current or not current:getChunk() then return end
    assert(s.system == SGlobalObjects.getSystemByName(key))
    assert(c.system == CGlobalObjects.getSystemByName(key))
    if phase == "create" then
        assert(s.system:getObjectCount() == 0)
        s.total, s.temporary = 3, true
        local removed = s:newLuaObjectAt(x - 1, y, z)
        s:removeLuaObject(removed)
        local entry = s:newLuaObjectAt(x, y, z)
        entry.temporary = true
        c:sendCommand(player, "charge", {x = x, y = y, charge = 37})
        assert(c.received == 37)
    end
    assert(s.system:getObjectCount() == 1 and c.system:getObjectCount() == 1)
    local object = assert(s.system:getObjectAt(x, y, z))
    local mirror = assert(c.system:getObjectAt(x, y, z))
    assert(object:getModData().charge == 37 and mirror:getModData().charge == 37)
    local square = assert(object:getSquare())
    local chunk = assert(square:getChunk())
    local found = s.system:getObjectsInChunk(chunk.wx, chunk.wy)
    assert(found:size() == 1 and found:get(0) == object)
    assert(s.system:getObjectsAdjacentTo(x - 1, y, z):contains(object))
    assert(s.total == 3)
    if phase == "reopen" then
        assert(s.temporary == nil and object:getModData().temporary == nil)
        assert(s.system:loadedWorldVersion() == 251)
    end
    for _, mod in ipairs(expectedMods or {}) do
        if mod == "SolarNeverFaded" then
            local snf = require "SolarNeverFaded/SNF_Core"
            assert(snf.PBSystem_Server and SGlobalObjects.getSystemByName(snf.BankSystemKey) == snf.PBSystem_Server.system)
            print("Global object probe initialized Solar Never Faded's original Power Bank system")
        end
    end
    checked = true
    print("Global object probe " .. phase .. " matched saved state, live square lookup and client mirror")
end)

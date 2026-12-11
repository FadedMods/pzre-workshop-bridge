local scripts = getScriptManager()
local hammer = assert(scripts:FindItem("Base.Hammer"))
assert(hammer == ScriptManager.instance:getItem("Hammer"))
assert(hammer:getName() == "Hammer" and hammer:getModuleName() == "Base")
assert(hammer:getFullName() == "Base.Hammer")
assert(scripts:FindItem("Hammer", false) == nil)
assert(scripts:FindItem("Base.Hammer", false) == hammer)
assert(scripts:getItem("BridgeMissingItem") == nil)
local items = scripts:getAllItems()
assert(not items:isEmpty() and items:size() > 4000)
assert(items:contains(hammer) and getAllItems():contains(items:get(0)))
local mods = getActivatedMods()
assert(mods:contains("PZRELuaRuntimeExample") and mods:contains("PZREVanillaApiProbe"))

local procedures = require "Items/ProceduralDistributions"
local vehicles = require "Vehicles/VehicleDistributions"
local rooms = require "Items/SuburbsDistributions"
local pottery = assert(procedures.list.PotteryBooks)
assert(pottery.rolls == 8 and pottery.items[1] == "BookPottery1")
assert(rooms.all.sidetable.rolls > 0)
local phase = 0
local savedItems
local function removed()
    error("Removed event callback still ran")
end
Events.OnInitWorld.Add(removed)
Events.OnInitWorld.Remove(removed)

Events.OnGameBoot.Add(function()
    rawset(_G, "SuburbsDistributions", {})
end)

Events.OnPreDistributionMerge.Add(function()
    assert(phase == 0)
    assert(SuburbsDistributions == rooms)
    phase = 1
    pottery.rolls = 2
    pottery.items = { "Base.Hammer", 100 }
    savedItems = pottery.items
    pottery.junk.items = {}
    vehicles.GloveBox.items = { "Base.Pencil", 100 }
    rooms.all.sidetable.items = { "Base.Screwdriver", 100 }
    hammer:DoParam(" weight = 0.37 ")
end)

local function afterMerge()
    assert(phase == 2 and pottery.rolls == 2 and pottery.items == savedItems and #savedItems == 2)
    assert(math.abs(hammer:getActualWeight() - 0.37) < 0.0001)
    assert(vehicles.GloveBox.items[1] == "Base.Pencil")
    assert(rooms.all.sidetable.items[1] == "Base.Screwdriver")
    phase = 3
end
Events.OnPostDistributionMerge.Add(afterMerge)
Events.OnPostDistributionMerge.Add(function()
    rawset(savedItems, 2, -1)
end)
Events.OnDistributionMerge.Add(function()
    assert(phase == 1)
    phase = 2
    Events.OnPostDistributionMerge.Remove(afterMerge)
    pottery.rolls = 25
    pottery.items[9] = "Base.BridgeMissingItem"
    pottery.items[10] = 100
    hammer:setActualWeight(25)
end)

Events.OnInitWorld.Add(function()
    assert(phase == 3, "Stock distribution phases did not run in order")
    assert(savedItems[2] == 100, "The rejected raw write was not rolled back")
    print("Verified stock item identity, activated dependencies, loot events, and rollback")
end)

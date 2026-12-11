local list = require("Items/ProceduralDistributions").list
local rooms = require("Items/Distributions")
require "Items/Distribution_DeskJunk"
local vehicles = require("Vehicles/VehicleDistributions")
assert(rooms[1] == SuburbsDistributions)
assert(vehicles.CarNormal.GloveBox == vehicles.GloveBox)
assert(vehicles.CarNormal.GloveBox.junk == ClutterTables.GloveBoxJunk)
assert(list.DeskGeneric.junk == ClutterTables.DeskJunk)

Events.OnPreDistributionMerge.Add(function()
    ClutterTables.DeskJunk.rolls = 4
    ClutterTables.DeskJunk.items = {"Base.Hammer", 100}
    list.PotteryBooks.rolls = 0
    list.PotteryBooks.items = {}
    list.PotteryBooks.junk = ClutterTables.DeskJunk
end)

local reported
Events.OnTick.Add(function()
    if reported then return end
    local player = getPlayer()
    if not player or player:DistToSquared(8120.5, 11627.5) > 1 then return end
    local square = getCell():getGridSquare(8120, 11627, 0)
    if not square then return end
    local objects = square:getObjects()
    for index = 0, objects:size() - 1 do
        local container = objects:get(index):getContainer()
        if container and not container:isEmpty() then
            local items = container:getItems()
            local hammers = 0
            for i = 0, items:size() - 1 do
                local fullType = items:get(i):getFullType()
                assert(not fullType:match("%.BookPottery"), fullType)
                if fullType == "Base.Hammer" then hammers = hammers + 1 end
            end
            assert(hammers == 4, hammers)
            print(string.format("Stock loot alias probe found %d native hammers among %d pottery shelf items",
                hammers, items:size()))
            reported = true
            return
        end
    end
end)

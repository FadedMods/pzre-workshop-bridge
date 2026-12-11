local observedEmpty, verified
local initialList
local dataKey = "WorkshopBridge.DroppedItemsProbe"

Events.OnInitGlobalModData.Add(function()
    observedEmpty, verified, initialList = nil, nil, nil
end)

local function checkTile(square, expectedType, count)
    local list = square:getWorldObjects()
    assert(list == square:getWorldObjects() and list:size() == count and not list:isEmpty())
    local ids = {}
    for i = 0, count - 1 do
        local object = assert(list:get(i))
        local item = assert(object:getItem())
        assert(instanceof(object, "IsoWorldInventoryObject") and instanceof(object, "IsoObject"))
        assert(item:getFullType() == expectedType and item:getContainer() == nil)
        assert(object:getSquare() == square and item:getWorldItem() == object)
        assert(list:contains(object) and object:getWorldObjectIndex() == i)
        if withTileObjects then
            local all = square:getObjects()
            assert(all:contains(object) and all:get(object:getObjectIndex()) == object)
            assert(object:getContainer() == nil and object:getModData() ~= item:getModData())
        end
        assert(object:getX() == square:getX() and object:getY() == square:getY() and object:getZ() == square:getZ())
        assert(math.abs(object:getWorldPosX() - object:getX() - object:getOffX()) < 0.0001)
        assert(math.abs(object:getWorldPosY() - object:getY() - object:getOffY()) < 0.0001)

        local id = item:getID()
        ids[#ids + 1] = id
        if withCSR then
            local reader = require "CSR_CooperativeShared"
            local found, container = reader.findItemOnSquare(square, id, expectedType)
            assert(found == item and container == nil)
            assert(reader.getItemWorldSquare(found) == square)
        end
        if phase == "create" then
            if checkIsoObjectModData then assert(not object:hasModData()) end
            item:getModData().bridgeDroppedId = id
            if checkIsoObjectModData then assert(not object:hasModData()) end
            object:getModData().bridgeDroppedWorldId = id
        else
            assert(item:getModData().bridgeDroppedId == id, "Dropped item ModData was not restored")
            assert(object:getModData().bridgeDroppedWorldId == id, "Dropped world object ModData was not restored")
        end
        if checkIsoObjectModData then assert(object:hasModData()) end
    end
    table.sort(ids)
    return table.concat(ids, ",")
end

Events.OnTick.Add(function()
    if verified then return end
    local cell = getCell()
    local square = cell and cell:getGridSquare(8066, 11711, 0)
    local nextTile = cell and cell:getGridSquare(8067, 11711, 0)
    local emptyTile = cell and cell:getGridSquare(8065, 11711, 0)
    if not square or not nextTile or not emptyTile then return end

    local list = square:getWorldObjects()
    if phase == "create" and not observedEmpty and list:isEmpty() then
        observedEmpty = true
        initialList = list
        print("Dropped items probe empty square returned a live list")
    end
    if list:size() ~= 2 or nextTile:getWorldObjects():size() ~= 1 then return end
    local carried = getPlayer():getInventory():getItemFromType("Screwdriver")
    if not carried then return end
    verified = true

    assert(carried:getWorldItem() == nil and carried:getContainer() == getPlayer():getInventory())
    assert(emptyTile:getWorldObjects():isEmpty())
    assert(not nextTile:getWorldObjects():contains(list:get(0)))
    local ids = checkTile(square, "Base.Hammer", 2) .. ";" .. checkTile(nextTile, "Base.Screwdriver", 1)
    assert(list:get(0):getItem():getID() ~= list:get(1):getItem():getID())

    local data = ModData.getOrCreate(dataKey)
    local clockData = getGameTime():getModData()
    assert(clockData == GameTime.getInstance():getModData())
    if phase == "create" then
        assert(observedEmpty and initialList == list, "The active square's list changed when the items appeared")
        data.ids, clockData.bridgeDroppedIds = ids, ids
    else
        assert(data.ids == ids, "Dropped item IDs changed across the save and reload: " .. tostring(data.ids) .. " -> " .. ids)
        assert(clockData.bridgeDroppedIds == ids)
        print("Dropped items probe restored global, clock, item and world object ModData")
    end
    if expectedMods then
        local active = getActivatedMods()
        for _, id in ipairs(expectedMods) do
            assert(active:contains(id), "Missing activated mod " .. id)
        end
        print("Playable probe confirmed all " .. #expectedMods .. " selected IDs in Lua")
    end
    if withCSR then
        assert(CSR_ServerGuide.serverData() == clockData.CSR_ServerGuide)
        print("Dropped items probe Common Sense server guide read GameTime ModData")
        print("Dropped items probe Common Sense reader matched all three native items")
    end
    print("Dropped items probe " .. phase .. " floor IDs " .. ids)
end)

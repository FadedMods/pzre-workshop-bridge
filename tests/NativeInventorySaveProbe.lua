local key = "PZRE.InventorySaveProbe"
local active, fresh, restoring = false, false, false
local wornHammer
local verified, captured = false, false

local function checkInventory(player, hammer)
    local inventory = player:getInventory()
    local list = inventory:getItems()
    assert(not list:isEmpty() and list:contains(hammer))
    assert(inventory:contains(hammer) and hammer:getContainer() == inventory)
    assert(inventory:getItemCount("Base.Hammer") == 1)
    assert(inventory:getItemsFromFullType("Base.Hammer"):get(0) == hammer)
    assert(instanceof(hammer, "InventoryItem") and hammer:getFullType() == "Base.Hammer")
    assert(math.abs(hammer:getActualWeight() - 1.5) < 0.001)
    assert(hammer:getCondition() == 0 and hammer:isBroken())
    assert(type(hammer:getID()) == "number" and hammer:getName() ~= "")

    local screwdriver = assert(inventory:getItemFromType("Base.Screwdriver"))
    assert(screwdriver:hasTag(ItemTag.SCREWDRIVER))
    assert(inventory:getFirstTagEvalRecurse(ItemTag.SCREWDRIVER, function(item)
        return item == screwdriver
    end) == screwdriver)
    local pack = assert(inventory:getItemFromType("Base.Bag_Schoolbag"))
    local contents = assert(pack:getInventory(), "Schoolbag needs its native container")
    assert(instanceof(pack, "InventoryContainer") and instanceof(pack, "InventoryItem"))
    assert(pack:getContainer() == inventory and contents:isEmpty() and contents:getItems():isEmpty())
    assert(contents:getCapacity() > 0 and contents:getContentsWeight() == 0)

    if withCSR then
        local antibodies = assert(CSR_Antibodies, "Common Sense inventory reader must be loaded")
        assert(antibodies.findInventoryItemById(player, hammer:getID(), "Base.Hammer") == hammer)
        assert(antibodies.findInventoryItemByType(player, "Base.Screwdriver") == screwdriver)
        print("Inventory/save probe Common Sense inventory reader found both tools")
    end
    print(string.format("Inventory/save probe inventory %d items, %.2f / %d",
        list:size(), inventory:getContentsWeight(), inventory:getCapacity()))
end

local function preference(player, set)
    if not withCSR then return end
    local prefs = assert(CSR_PlayerPrefs, "Common Sense preferences must be loaded")
    prefs.ensureLoaded(player)
    if set then
        assert(prefs.set("QuickSit", false))
        print("Inventory/save probe Common Sense Quick Sit preference saved")
    else
        assert(prefs.getOverride("QuickSit") == false)
        print("Inventory/save probe Common Sense Quick Sit preference restored")
    end
end

Events.OnInitGlobalModData.Add(function(newGame)
    active = false
    verified, captured, wornHammer = false, false, nil
    local data = ModData.get(key)
    fresh = newGame and data == nil
    restoring = not newGame and data ~= nil
    if phase == "reopen" and restoring then
        assert(data.itemID and data.finished == true)
        print("Inventory/save probe OnInitGlobalModData restored the save")
    end
end)

Events.OnLoad.Add(function()
    active = true
end)

Events.OnTick.Add(function()
    if not active or verified then return end
    local player = assert(getPlayer())
    local inventory = player:getInventory()
    local hammer = inventory:getItemFromType("Base.Hammer")
    local square = player:getCurrentSquare()
    if not square or square:getX() ~= 8066 or square:getY() ~= 11711 then return end
    if phase == "separate" then
        assert(fresh and ModData.get(key) == nil)
        assert(hammer == nil and player:getModData()[key] == nil and square:getModData()[key] == nil)
        if withCSR then
            local prefs = assert(CSR_PlayerPrefs)
            prefs.ensureLoaded(player)
            assert(prefs.getOverride("QuickSit") == nil)
        end
        verified = true
        print("Inventory/save probe separate world is clean")
        return
    end
    if not hammer then return end
    if phase == "create" and not wornHammer then
        if hammer:getCondition() == 3 then
            assert(not hammer:isBroken())
            wornHammer = hammer
            print("Inventory/save probe saw worn condition 3")
        end
        return
    end
    if not hammer:isBroken() then return end
    if phase == "create" then
        assert(hammer == wornHammer, "Changing condition must retain the live item handle")
        checkInventory(player, hammer)
        preference(player, true)
    elseif phase == "reopen" and restoring then
        local data = assert(ModData.get(key))
        assert(data.itemID == hammer:getID())
        assert(player:getModData()[key] == "player" and hammer:getModData()[key] == "hammer"
            and square:getModData()[key] == "square")
        assert(data.afterExplicitSave == true)
        checkInventory(player, hammer)
        preference(player, false)
        print("Inventory/save probe restored global, player, item and square data")
        print("Inventory/save probe restored the quit sentinel")
    else
        return
    end
    verified = true
end)

Events.OnSave.Add(function()
    if phase ~= "create" or not verified then return end
    local player = assert(getPlayer())
    local hammer = assert(player:getInventory():getItemFromType("Base.Hammer"))
    assert(hammer == wornHammer and hammer:isBroken())
    local data = ModData.getOrCreate(key)
    data.finished = true
    data.itemID = hammer:getID()
    player:getModData()[key] = "player"
    hammer:getModData()[key] = "hammer"
    player:getCurrentSquare():getModData()[key] = "square"
    captured = true
    if data.afterExplicitSave then
        print("Inventory/save probe OnSave captured the quit sentinel")
    else
        print("Inventory/save probe OnSave captured the broken hammer")
    end
end)

Events.OnPostSave.Add(function()
    if phase ~= "create" or not captured then return end
    local data = assert(ModData.get(key))
    if data.afterExplicitSave then return end
    data.afterExplicitSave = true
    print("Inventory/save probe OnPostSave confirmed the explicit save")
end)

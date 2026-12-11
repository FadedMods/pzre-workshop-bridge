local nested = { value = 37 }
local source = { first = nested, second = nested }
local clone = copyTable(source)
assert(clone.first.value == 37 and clone.second.value == 37)
assert(clone ~= source and clone.first ~= nested and clone.first ~= clone.second)
local destination = { stale = true }
assert(copyTable(destination, source) == destination)
assert(destination.stale == nil and destination.first.value == 37)
assert(next(copyTable(destination, nil)) == nil)
print("Shared Lua probe verified stock table copying")

local scripts = getScriptManager()
local hammer = assert(scripts:FindItem("Base.Hammer", false))
local instance = assert(instanceItem("Base.Hammer"))
local originalCategory = hammer:getDisplayCategory()
hammer:DoParam(" displayCategory = WorkshopBridgeProbe ")
assert(hammer:getDisplayCategory() == "WorkshopBridgeProbe")
assert(instance:getDisplayCategory() == "WorkshopBridgeProbe")
hammer:DoParam("DisplayCategory", originalCategory or "")
assert(instance:getDisplayCategory() == originalCategory)
print("Shared Lua probe verified script and inventory item display categories")

local human = BodyLocations.getGroup("Human")
assert(BodyLocations.getAllGroups():contains(human))
assert(human:getLocation(ItemBodyLocation.SHIRT):getId() == ItemBodyLocation.SHIRT)
local shirt = assert(scripts:FindItem("Base.Shirt_FormalWhite", false))
assert(shirt:getBodyLocation() == ItemBodyLocation.SHIRT)
assert(instanceItem("Base.Shirt_FormalWhite"):getBodyLocation() == ItemBodyLocation.SHIRT)
assert(hammer:getBodyLocation() == nil)
print("Shared Lua probe verified native body groups and wearable item locations")

local root, child = UIElement.new({}), UIElement.new({})
local alreadyModal = UIManager.isModalVisible()
assert(not alreadyModal, "The disposable UI probe needs an idle input state")
root:AddChild(child)
UIManager.AddUI(root)
child:setCapture(true)
local captured = UIManager.isModalVisible() and root:isModalVisible()
root:setVisible(false)
local hidden = not UIManager.isModalVisible()
root:setVisible(true)
child:setCapture(false)
UIManager.RemoveElement(root)
assert(captured and hidden and not UIManager.isModalVisible())
print("Shared Lua probe verified child capture and modal visibility")

if checkIsoObjectModData then
    local object = assert(IsoObject.new())
    assert(not object:hasModData())
    local data = object:getModData()
    assert(not object:hasModData())
    data.probe = false
    assert(object:hasModData())
    data.probe = nil
    assert(not object:hasModData())
    print("Shared Lua probe verified IsoObject mod data presence")
end

if checkLuaWorldReload then
    local entered = false
    local previousItemWeight, previousRecipeTime = 71.25, 731
    local previousLootWeight = 73.75
    Events.OnGameStart.Add(function()
        local world = getWorld():getWorld()
        assert(not entered, "world entry reused the previous Lua environment")
        entered = true
        local recipe = assert(scripts:getCraftRecipe("DryCorn"))
        assert(hammer:getActualWeight() ~= previousItemWeight, "the previous world's item edit survived Lua reload")
        assert(recipe:getTime() ~= previousRecipeTime, "the previous world's recipe edit survived Lua reload")
        local antiques = checkLuaWorldLoot and assert(ProceduralDistributions.list.Antiques.items)
        if antiques then
            assert(antiques[2] ~= previousLootWeight, "the previous world's loot edit survived Lua reload")
        end
        if phase == "reopen" and world ~= PlayableSmokeWorld then
            hammer:setActualWeight(previousItemWeight)
            recipe:Load("DryCorn", "{ time = " .. previousRecipeTime .. ", }")
            assert(hammer:getActualWeight() == previousItemWeight and recipe:getTime() == previousRecipeTime)
            print("World reload probe staged native item and recipe edits in the preceding world")
            if antiques then
                antiques[2] = previousLootWeight
                print("World reload probe staged a live loot weight in the preceding world")
            end
        end
        print("World reload probe verified a fresh Lua environment\t" .. tostring(world))
    end)
end

if checkWorldRegistry then
    local now = os.time()
    assert(type(os.date("!%Y-%m-%d", now)) == "string" and os.difftime(now, now - 5) == 5)
    assert(os.execute == nil and os.remove == nil and os.getenv == nil)
    print("Shared Lua probe verified stock date and time functions")

    Events.OnGameStart.Add(function()
        local vehicleScripts = getScriptManager():getAllVehicleScripts()
        local foundCar = false
        for index = 0, vehicleScripts:size() - 1 do
            if vehicleScripts:get(index):getFullName() == "Base.CarNormal" then foundCar = true end
        end
        assert(foundCar, "The active native vehicle registry did not contain CarNormal")
        print("Shared Lua probe verified native vehicle script enumeration")
    end)

    local observedZombieIds = false
    Events.OnTick.Add(function()
        if observedZombieIds then return end
        local zombies = getCell():getZombieList()
        local ids = {}
        for index = 0, zombies:size() - 1 do
            local zombie = zombies:get(index)
            if zombie and not zombie:isDead() then
                local id = zombie:getOnlineID()
                assert(math.type(id) == "integer" and id >= 0 and not ids[id] and id == zombie:getOnlineID())
                ids[id] = true
            end
        end
        if next(ids) then
            observedZombieIds = true
            print("Shared Lua probe verified stable native zombie IDs")
        end
    end)
end

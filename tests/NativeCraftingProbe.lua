local ready = false
local queued = false
local originalHooks
local completed = false

local function countHooks(inventory)
    local items = inventory:getItems()
    local hooks = 0
    for index = 0, items:size() - 1 do
        if items:get(index):getType() == "FishingHook" then hooks = hooks + 1 end
    end
    return hooks
end

Events.OnTick.Add(function()
    if PriorityProbeWorld and getWorld():getWorld() ~= PriorityProbeWorld then return end
    if ready then return end
    local scripts = getScriptManager()
    local recipe = assert(scripts:getCraftRecipe("OpenBoxOfFishingHooks"))
    assert(recipe:getName() == "OpenBoxOfFishingHooks" and recipe:getInputs():size() == 1)
    assert(recipe:getOutputs():size() == 1 and recipe:getOutputs():get(0):getIntAmount() == 10)
    print("Crafting probe resolved stock fishing-hook inputs and outputs")
    ready = true
end)

Events.OnTick.Add(function()
    if phase ~= "create" or not ready or completed then return end
    local player = getSpecificPlayer(0)
    if not player then return end
    local inventory = player:getInventory()
    if queued then
        if inventory:getItemFromType("FishingHookBox") then return end
        assert(countHooks(inventory) - originalHooks == 10)
        completed = true
        print("Crafting probe consumed the box and produced ten native hooks")
    elseif inventory:getItemFromType("FishingHookBox") then
        local recipe = assert(getScriptManager():getCraftRecipe("OpenBoxOfFishingHooks"))
        originalHooks = countHooks(inventory)
        assert(recipe:canCraft() and recipe:queueCraft(), "native handcraft could not queue a valid recipe")
        queued = true
    end
end)

local collectorChecked = false
Events.OnTick.Add(function()
    if PriorityProbeWorld and getWorld():getWorld() ~= PriorityProbeWorld then return end
    if collectorChecked then return end
    local collector = assert(getScriptManager():getGameEntityScript("RainCollector"))
    local container = assert(collector:getComponentScriptFor(ComponentType.FluidContainer))
    assert(container:getCapacity() > 0)
    collector:Load(collector:getFullName(), "{ component FluidContainer { Capacity = 137, } }")
    assert(container:getCapacity() == 137)
    collectorChecked = true
    print("Crafting probe updated the native collector definition to 137 litres")
end)

-- Use only in a disposable world. All three stock constructors must promote the
-- same object into the inventory and round-trip its item-specific ModData.
local key = "PZRE.WorkshopItemInstance"
local checked = false
Events.OnTick.Add(function()
    if checked or not getPlayer() then return end
    checked = true
    local inventory = getPlayer():getInventory()
    local data = ModData.get(key)
    if data then
        for name, id in pairs(data) do
            local found = false
            local items = inventory:getItemsFromFullType(name)
            for i = 0, items:size() - 1 do
                local item = items:get(i)
                if item:getID() == id then
                    assert(item:getModData()[key] == name, name)
                    found = true
                end
            end
            assert(found, name)
        end
        assert(data["Base.Hammer"] and data["Base.Screwdriver"] and data["Base.Pencil"])
        print("PZRE-INSTANCES restored three items")
        return
    end
    data = ModData.getOrCreate(key)
    local function add(item, name)
        assert(item and item:getFullType() == name, name)
        local info = item:getModData()
        info[key] = name
        assert(inventory:AddItem(item) == item, name)
        assert(item:getContainer() == inventory and item:getModData() == info, name)
        assert(inventory:contains(item) and item:getID() > 0, name)
        data[name] = item:getID()
    end
    add(instanceItem("Base.Hammer"), "Base.Hammer")
    add(InventoryItemFactory.CreateItem("Base.Screwdriver"), "Base.Screwdriver")
    add(getScriptManager():FindItem("Base.Pencil"):InstanceItem(), "Base.Pencil")
    print("PZRE-INSTANCES added three items")
end)

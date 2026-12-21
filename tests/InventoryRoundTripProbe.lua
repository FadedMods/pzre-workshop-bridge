-- Add to an isolated create/reopen profile. Assert the native charge, ID and
-- item metadata survive across processes. Never attach this to a live save.
local done = false
local function check(name, fn)
    local ok, detail = pcall(fn)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(detail))
end
Events.OnTick.Add(function()
    local p = getPlayer()
    if done or not p then return end
    done = true
    check("translation catalog", function()
        local lang = Translator.getLanguage()
        assert(Translator.getDefaultLanguage():name() == "EN" and lang:text() ~= "")
        assert(not lang:isAzerty() and lang:base() == nil and tostring(lang) == lang:toString())
        local available = Translator.getAvailableLanguage()
        assert(available:size() == 6 and available:get(0) == Translator.getDefaultLanguage())
        assert(Translator.getText("UI_Yes") == getText("UI_Yes"))
        assert(Translator.getTextOrNull("PZRE_Nonexistent_Label") == nil)
        return lang:text()
    end)
    local memo = p:getModData()
    local id = memo.BridgeBatteryTestID
    check("charge "..(id and "reopen" or "create"), function()
        local inv = p:getInventory()
        local battery
        if not id then
            battery = assert(instanceItem("Base.Battery"), "detached battery")
            battery:setCurrentUsesFloat(1.2)
            assert(battery:getCurrentUsesFloat() == 1, "high clamp")
            battery:setCurrentUsesFloat(-1)
            assert(battery:getCurrentUsesFloat() == 0, "low clamp")
            battery:setCurrentUsesFloat(0.5)
            assert(math.abs(battery:getCurrentUsesFloat()-0.5) < 0.01, "detached charge")
            battery:getModData().BridgeBattery = "partial"
            inv:AddItem(battery)
            memo.BridgeBatteryTestID = battery:getID()
        else
            battery = assert(inv:getItemWithIDRecursiv(id), "persisted ID")
        end
        assert(battery:getModData().BridgeBattery == "partial", "item data")
        assert(inv:containsID(battery:getID()) and not inv:containsID(-1), "id lookup")
        assert(inv:getFirstType("Base.Battery") and inv:getFirstTypeRecurse("Battery"), "type lookup")
        assert(battery:getMaxUses()>1 and battery:getCurrentUses()>0, "uses")
        local charge = battery:getCurrentUsesFloat()
        assert(math.abs(charge-0.5)<0.01 and math.abs(charge-battery:getCurrentUses()*battery:getUseDelta())<0.0001, "live charge "..charge)
        local worn = p:getWornItems()
        assert(not worn:contains(battery))
        for i=0,worn:size()-1 do assert(worn:contains(worn:getItemByIndex(i))) end
        return battery:getID().." "..battery:getCurrentUses().."/"..battery:getMaxUses().." worn="..worn:size()
    end)
end)

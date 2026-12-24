local function check(name, action)
    local ok, reason = pcall(action)
    print("PROFILE-PROBE " .. (ok and "ok " or "fail ") .. name .. " " .. tostring(reason or ""))
end
check("case", function()
    local button = require("NeatUI_Framework/UI/NI_SquareButton")
    assert(button == require("neatui_framework/UI/NI_SQUAREBUTTON.lua"))
    assert(button == require("ui/ni_squarebutton"))
    assert(button == require("shared/NeatUI_Framework/UI/NI_SquareButton"))
    assert(button == require("NeatUI_Framework.UI.NI_SquareButton"))
    assert(not pcall(require, "duplicate"))
    assert(not pcall(require, "../NI_SquareButton"))
end)
check("vehicles", function()
    local vehicles = require("Vehicles/VehicleDistributions")
    local index = vehicles[1]
    assert(index.CarNormal.Normal.GloveBox == vehicles.GloveBox)
    assert(index.CarNormal.Specific[1] == vehicles.Clothing)
    index.BridgeCar = index.CarNormal
    assert(require("vehicles/vehicledistributions")[1].BridgeCar == index.CarNormal)
end)
check("zones", function() assert(VehicleZoneDistribution.parkingstall.vehicles["Base.CarNormal"]) end)
check("bags", function() assert(BagsAndContainers.ALICEpack_Army.items[1]) end)
check("hair", function() assert(HairOutfitDefinitions.haircutDefinition[1]) end)
check("skills", function() assert(SkillBook.Maintenance.maxMultiplier1 == 3) end)
check("context", function() assert(type(ContextualActionHandlers.ClimbOverFence) == "function") end)
check("scroll", function() assert(PZAPI.UI.ScrollBarVertical) end)
check("sandbox", function() getSandboxOptions():initSandboxVars() end)
check("weapon", function()
    assert(getFileSeparator() == "\\")
    assert(Long.toUnsignedString(-1) == "18446744073709551615")
    assert(Long.parseUnsignedLong("FFFFFFFFFFFFFFFF", 16) == -1)
    assert(Long.toUnsignedString(Long.parseUnsignedLong("101101", 2), 16) == "2d")
    assert(not pcall(Long.parseUnsignedLong, "18446744073709551616"))
    assert(zombie.inventory.types.HandWeapon == HandWeapon)
    assert(__classmetatables[zombie.inventory.types.HandWeapon.class].__index.setContainsClip)
end)
check("swing", function()
    local hammer = assert(getScriptManager():FindItem("Base.Hammer"))
    hammer:DoParam("SwingSound = BridgeHammer")
    assert(hammer:getSwingSound() == "BridgeHammer")
end)
check("maxCapacity", function()
    local bag = assert(getScriptManager():FindItem("Base.Bag_Schoolbag"))
    local capacity = bag:getCapacity()
    bag:DoParam("MaxCapacity = 39")
    assert(bag:InstanceItem():getMaxCapacity() == 39)
    assert(bag:getCapacity() == capacity)
    assert(not pcall(function() bag:DoParam("MaxCapacity = bad") end))
end)
check("profiles", function()
    local profile = ActiveMods.getById("default")
    assert(profile:getMods():size() == 193 and profile:isModActive("BridgeMod192"))
    assert(profile:getMapOrder():isEmpty())
    assert(ActiveMods.getById("default") == profile)
    local other = ActiveMods.getById("serversettings")
    assert(other:getMods():isEmpty())
    other:copyFrom(profile)
    assert(not ActiveMods.requiresResetLua(other))
    other:setModActive("BridgeMod192", false)
    assert(ActiveMods.requiresResetLua(other) and profile:isModActive("BridgeMod192"))
    assert(getActivatedMods():contains("BridgeMod192"))
end)
check("ui", function()
    local manager = getTextManager()
    local labels = {"Inventory", "Crafting", "Condition: 100%", "Equipment", "Primary weapon"}
    local widths = {}
    for i,label in ipairs(labels) do
        widths[i] = manager:MeasureStringX(UIFont.Small, label)
        assert(widths[i] > 0)
    end
    assert(manager:MeasureStringX(UIFont.Large, labels[1]) ~= widths[1])
    assert(manager:MeasureStringX(UIFont.Small, labels[1]) == widths[1])
    local elapsed, samples = 0, {}
    -- Synthetic UI work only. Each sample times ten passes over 193 labels.
    for sample=1,101 do
        local start = getTimestampMs()
        for pass=1,10 do
            for i=1,193 do
                local k = i % #labels + 1
                assert(manager:MeasureStringX(UIFont.Small, labels[k]) == widths[k])
                assert(getActivatedMods():contains("BridgeMod192"))
            end
        end
        if sample > 1 then
            local ms = getTimestampMs()-start
            elapsed = elapsed + ms
            samples[#samples+1] = ms
        end
    end
    table.sort(samples)
    print("PROFILE-PROBE ui_ms avg=" .. elapsed/1000 .. " p95=" .. samples[95]/10)
    local start = getTimestampMs()
    for i=1,100000 do
        local k = i % #labels + 1
        assert(manager:MeasureStringX(UIFont.Small, labels[k]) == widths[k])
    end
    print("PROFILE-PROBE widths_ms=" .. (getTimestampMs()-start))
end)
check("lists", function()
    local mods, items = getActivatedMods(), getAllItems()
    assert(mods:size() == 193 and mods:get(0) == "BridgeMod0" and not mods:contains("absent"))
    assert(items:size() > 4000 and items:contains(getScriptManager():FindItem("Base.Hammer")))
    assert(items:get(0) == getScriptManager():getAllItems():get(0))
    assert(not items:contains("Base.Hammer"))
    assert(not pcall(function() return mods:get(193) end))
    local start = getTimestampMs()
    for i=1,20000 do assert(getActivatedMods():contains("BridgeMod192")) end
    local middle = getTimestampMs()
    for i=1,200 do assert(getAllItems():get(0) == items:get(0)) end
    print("PROFILE-PROBE ms mods=" .. (middle-start) .. " items=" .. (getTimestampMs()-middle))
    assert(mods == getActivatedMods() and items == getAllItems(), "rebuilt read-only lists")
end)
Events.OnGameStart.Add(function()
    check("player", function()
        local player = assert(getPlayer())
        assert(player:isAnimal() == false and player:isNpc() == false)
        assert(player:getAccessLevel() == "None")
        local data = player:getModData()
        assert(player:hasModData() == (next(data) ~= nil))
        data.profileProbe = true
        assert(player:hasModData())
        data.profileProbe = nil
    end)
    print("PROFILE-PROBE complete")
end)

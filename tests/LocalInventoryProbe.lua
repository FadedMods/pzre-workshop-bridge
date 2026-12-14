-- Exercise installed local actions with the player's actual inventory.
local function check(name, fn)
    local ok, detail = pcall(fn)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(detail))
end
local ran = false
Events.OnTick.Add(function()
    local p = getPlayer()
    if ran or not p or p:hasTimedActions() then return end
    ran = true
    local inv = p:getInventory()
    check("battery exchange", function()
        local nv = ArmorPK.NightVision
        local item = assert(inv:AddItem("ArmorPK.Hat_Sam_NV_OFF"),"headgear")
        local battery = assert(inv:AddItem("Base.Battery"),"battery")
        battery:setCurrentUsesFloat(0.5)
        local charge = battery:getCurrentUsesFloat()
        assert(math.abs(charge-0.5) < 0.01 and battery:getCurrentUses() > 0, "partial charge")
        local id = battery:getID()
        local action = ArmorPK_NightVisionBatteryAction:new(p, item, battery)
        assert(action:isValid(), "insert validation")
        assert(action:complete() and not action:isValid(), "insert")
        assert(not inv:containsID(id) and nv.charge(item) == charge, "charge transfer")
        assert(not action:complete(), "duplicate insert")
        local remove = ArmorPK_NightVisionBatteryAction:new(p, item, nil)
        assert(remove:isValid() and remove:complete(), "eject")
        assert(nv.charge(item) == nil and not remove:isValid(), "empty")
        local returned = assert(inv:getFirstType("Base.Battery"), "returned battery")
        assert(returned:getID() ~= id and math.abs(returned:getCurrentUsesFloat()-charge) < 0.001)
        inv:Remove(returned)
        inv:Remove(item)
        return "inventory removal, charge retention, repeat rejection and return"
    end)
    check("blanket cancellation", function()
        local item = assert(inv:AddItem("Base.Sheet"))
        local called = false
        local action = ISMoveBlanketsFadeAction:new(p, nil, item, function() called = true end)
        action:create()
        assert(not action:isValid(), "missing bed")
        action:stop()
        assert(inv:contains(item) and not called and not p:hasTimedActions())
        inv:Remove(item)
        return "missing target rejected, inventory preserved and action stopped"
    end)
end)

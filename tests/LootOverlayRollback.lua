local ok, detail = pcall(function()
    local prior = assert(BridgePriorLoot)
    assert(prior.root == ProceduralDistributions and prior.list == ProceduralDistributions.list)
    assert(prior.list.BridgeInvalidSibling == nil and prior.list.BridgeValidSibling == nil)
    assert(prior.list.bar and prior.list.GarageTools.items == prior.garage)
    local found = false
    for i=1,#prior.garage,2 do
        if prior.garage[i] == "Base.Hammer" and prior.garage[i+1] == 0.125 then found=true end
    end
    assert(found)
    -- Make the next capture revisit all enrolled pools.
    table.insert(prior.garage, "Base.Hammer")
    table.insert(prior.garage, 0.25)
    return "invalid overlay discarded, earlier pools intact"
end)
print("PZRE-COVERAGE loot rollback "..(ok and "ok " or "fail ")..tostring(detail))

-- Run after the original Workshop files. This deliberately checks data and
-- identity across callbacks, not just a successful module return.
local prior = assert(BridgePriorLoot)
local function weight(items, name, expected)
    for i = 1, #items, 2 do
        if items[i] == name and math.abs(items[i+1] - expected) < 0.00001 then return true end
    end
    return false
end
local function check(label, fn)
    local ok, detail = pcall(fn)
    print("PZRE-COVERAGE "..label.." "..(ok and "ok " or "fail ")..tostring(detail))
end
check("loot identity", function()
    assert(ProceduralDistributions == prior.root and ProceduralDistributions.list == prior.list)
    assert(SuburbsDistributions == prior.suburbs and SuburbsDistributions.bar.sidetable == prior.direct)
    assert(Distributions[2] == prior.suburbs and prior.garage == prior.list.GarageTools.items)
    assert(weight(prior.garage, "Base.Hammer", 0.125))
    return "retained roots, stock direct distribution, old item array and prior edit"
end)
check("room links", function()
    local count = 0
    for _, room in pairs(Distributions[1]) do
        for _, container in pairs(room) do
            assert(container.procedural)
            for _, route in ipairs(container.procList) do
                local pool = assert(prior.list[route.name], route.name)
                assert(route.min == 1 and route.max == 10 and pool.rolls > 0 and #pool.items > 0)
                count = count + 1
            end
        end
    end
    assert(count == 24, count)
    assert(weight(prior.list.bar.items, "Cabbage", 50))
    assert(weight(prior.list.bar.junk.items, "DeadMouseSkinned", 10))
    return count.." procedural links with main and junk items"
end)
check("armory weights", function()
    local rate = SandboxVars.ZevonArmsEuro.Rate
    assert(type(rate) == "number" and rate > 0)
    assert(weight(prior.list.PoliceStorageGuns.items, "Base.Dagger_stal", 2*rate), "boost")
    assert(weight(prior.garage, "Base.Dagger_stal", rate), "normal")
    assert(not pcall(function() return rate.Rate end), "number indexing changed")
    return "base and doubled rates, numeric indexing still rejected"
end)

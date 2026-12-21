-- Disposable single-player worlds only. Let the mod choose the cast and issue
-- its own orders. Change one actor so a reroll of the same profile cannot pass.
local tick, first, last, observed = 0, {}, {}, {}
local updates, distant = 0, {}
Events.OnZombieUpdate.Add(function(shell)
    if shell:hasModData() and shell:getModData().ProjectALifeOwned then
        updates = updates + 1
    end
end)
local function carries(shell)
    local items, found = shell:getInventory():getItems(), 0
    for i = 0, items:size() - 1 do
        local item = items:get(i)
        if item:getFullType() == "Base.Pencil" and item:getModData().ProjectALifeScavenged then
            found = found + 1
        end
    end
    return found
end

local function itemTypes(shell)
    local list, result = shell:getInventory():getItems(), {}
    for i = 0, list:size()-1 do
        result[#result+1] = tostring(list:get(i):getFullType())
    end
    table.sort(result)
    return table.concat(result, "|")
end

local function sample()
    local world = ModData.getOrCreate("PZRE.AL.PersistenceProbe")
    local list = getCell():getZombieList()
    local live = {}
    for i = 0, list:size() - 1 do
        local shell = list:get(i)
        if shell:hasModData() and shell:getModData().ProjectALifeOwned then
            local uid = assert(shell:getModData().ProjectALifeUID)
            assert(not live[uid], "Duplicate body for " .. uid)
            live[uid] = shell
        end
    end
    for uid, binding in pairs(ProjectALife.Watchdog.bindings) do
        local shell = binding.shell
        if shell and shell:isExistInTheWorld() then
            local data = shell:getModData()
            assert(live[uid] == shell and shell:isUseless() and not shell:isDead(), "Lost " .. uid)
            local square = assert(shell:getCurrentSquare())
            assert(square:getMovingObjects():contains(shell), "Missing occupant " .. uid)
            if not distant[uid] and not getCell():getGridSquare(square:getX(), square:getY(), square:getZ()) then
                distant[uid] = true
                print("PZRE-NPC outside uid=" .. uid)
            end
            local x, y, id = shell:getX(), shell:getY(), shell:getOnlineID()
            if not first[uid] then
                first[uid] = {x=x, y=y, id=id}
                local skin = shell:getHumanVisual():getSkinTexture()
                local item = shell:getPrimaryHandItem()
                print(string.format("PZRE-NPC enter uid=%s profile=%s gen=%d id=%d x=%.3f y=%.3f hp=%.3f items=%d skin=%s hand=%s",
                    uid, tostring(data.ProjectALifeProfileId), data.ProjectALifeGeneration, id, x, y, shell:getHealth(),
                    shell:getInventory():getItems():size(), tostring(skin), item and item:getFullType() or "empty"))
                print("PZRE-NPC inventory uid="..uid.." types="..itemTypes(shell))
                if not world.uid and carries(shell) == 0 then
                    local pencil = assert(shell:getInventory():AddItem("Base.Pencil"))
                    pencil:getModData().ProjectALifeScavenged = true
                    ProjectALife.ShellSimulation.setHealth(shell, shell:getHealth() - 3.25)
                    world.uid, world.profile, world.health = uid, data.ProjectALifeProfileId, shell:getHealth()
                    world.gen = data.ProjectALifeGeneration
                    print(string.format("PZRE-NPC marked uid=%s hp=%.3f", uid, world.health))
                elseif world.uid == uid then
                    assert(world.profile == data.ProjectALifeProfileId and world.gen < data.ProjectALifeGeneration,
                        "Profile or generation mismatch")
                    assert(carries(shell) == 1, "Carried item lost or duplicated")
                    assert(math.abs(world.health - shell:getHealth()) < 0.02, "Health reset")
                    print(string.format("PZRE-NPC restored uid=%s hp=%.3f carried=1", uid, shell:getHealth()))
                end
            end
            if not observed[uid] and first[uid].id == id and (x-first[uid].x)^2 + (y-first[uid].y)^2 >= 1 then
                observed[uid] = true
                print(string.format("PZRE-NPC moved uid=%s id=%d x=%.3f y=%.3f", uid, id, x, y))
            end
            local held = shell:getPrimaryHandItem()
            last[uid] = {x=x, y=y, id=id, hp=shell:getHealth(), hand=held and held:getFullType() or "empty",
                         types=itemTypes(shell), tick=tick}
        end
    end
end

Events.OnTick.Add(function()
    tick = tick + 1
    if tick % 15 == 0 and ProjectALife and ProjectALife.Runtime.started then sample() end
end)

Events.OnSave.Add(function()
    local n, moved = 0, 0
    for uid, row in pairs(last) do
        n = n + 1
        if observed[uid] then moved = moved + 1 end
        print(string.format("PZRE-NPC last uid=%s id=%d x=%.3f y=%.3f hp=%.3f", uid, row.id, row.x, row.y, row.hp))
        -- The mod may already have parked this shell by OnSave.
        print(string.format("PZRE-NPC last-inventory uid=%s hand=%s age=%d types=%s",
            uid, row.hand, tick-row.tick, row.types))
    end
    local list = getCell():getZombieList()
    local remaining = 0
    for i = 0, list:size() - 1 do
        local body = list:get(i)
        if body:hasModData() and body:getModData().ProjectALifeOwned then remaining = remaining + 1 end
    end
    print(string.format("PZRE-NPC save seen=%d moved=%d updates=%d remaining=%d", n, moved, updates, remaining))
end)

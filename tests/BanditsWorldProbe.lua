-- Disposable Bandits2 world only. Exercise the mod's real clan spawner and update loop.
local tick, stage, record, seen = 0, nil, nil, {}
local function onTick()
    tick = tick + 1
    if tick == 60 then
        local player = getPlayer()
        record = ModData.getOrCreate("BridgeBanditTest")
        stage = record.spawned and "reload" or "create"
        if stage == "create" then
            local clan
            for id in pairs(BanditCustom.ClanGetAll()) do
                local count = 0
                for _ in pairs(BanditCustom.GetFromClan(id) or {}) do count = count + 1 end
                if count >= 3 and (not clan or id < clan) then clan = id end
            end
            assert(clan, "no clan of three")
            local x, y = math.floor(player:getX()), math.floor(player:getY())
            local points = {}
            for radius = 10, 4, -1 do
                for offset = -3, 3, 3 do
                    local square = getCell():getGridSquare(x + radius, y + offset, 0)
                    if square and square:isFree(false) and #points < 3 then
                        points[#points+1] = {x=x+radius, y=y+offset, z=0}
                    end
                end
                if #points == 3 then break end
            end
            assert(#points == 3, "no clear squares")
            BanditServer.Spawner.Clan(player, {cid=clan, size=3, spawnPoints=points, hostile=false, hostileP=false})
            record.spawned, record.ids = true, {}
        end
    end
    if not stage or tick % 30 ~= 0 then return end
    local actors = getCell():getZombieList()
    local linked, active, dressed, jobs, moved = 0, 0, 0, 0, 0
    local ids = {}
    for i=0,actors:size()-1 do
        local actor = actors:get(i)
        local name = actor:getOutfitName()
        if name and name:match("^Naked%d+$") then
            local id = actor:getPersistentOutfitID()
            assert(id ~= 0 and not ids[id] and id == BanditUtils.GetZombieID(actor), "invalid or duplicate ID")
            ids[id] = true
            local brain = GetBanditClusterData(id)[id]
            assert(brain and not brain.virtual, "actor without cluster")
            if stage == "create" then record.ids[tostring(id)] = brain.bid end
            assert(record.ids[tostring(id)] == brain.bid, "lost persistent identity")
            linked = linked + 1
            if actor:getVariableBoolean("Bandit") and BanditBrain.Get(actor) then active = active + 1 end
            local skin = actor:getHumanVisual():getSkinTexture()
            if skin and skin:find("Body") and not skin:find("Zed") and actor:getItemVisuals():size() > 0 then
                dressed = dressed + 1
            end
            local state = seen[id] or {x=actor:getX(), y=actor:getY()}
            seen[id] = state
            local task = Bandit.GetTask(actor)
            if task and task.action then state.task = task.action end
            if state.task then jobs = jobs + 1 end
            if math.abs(actor:getX()-state.x) + math.abs(actor:getY()-state.y) > 0.7 then moved = moved + 1 end
            if tick == 300 or tick == 600 then
                local visuals = actor:getItemVisuals()
                for j=0,visuals:size()-1 do
                    local garment = BanditCompatibility.InstanceItem(visuals:get(j):getItemType())
                    if garment and garment:IsClothing() then assert(garment:getCoveredParts():size() >= 0) end
                end
                print("BANDIT-ACTOR "..id.." "..name.." "..tostring(skin).." task="..tostring(state.task).." hp="..actor:getHealth())
            end
        end
    end
    if tick == 60 or tick % 300 == 0 then
        print("BANDIT-WORLD "..stage.." tick="..tick.." linked="..linked.." active="..active.." dressed="..dressed.." jobs="..jobs.." moved="..moved)
    end
end
Events.OnTick.Add(onTick)

-- Disposable solo world only. Use the Workshop mod's own data and spawners.
local ticks = 0
local function check(name, fn)
    local ok, result = pcall(fn)
    print("BANDITS-PROBE " .. name .. " " .. (ok and "ok " or "fail ") .. tostring(result))
end

Events.OnTick.Add(function()
    ticks = ticks + 1
    if ticks ~= 90 then return end
    local player = getPlayer()
    local clan
    check("files", function()
        local path = BanditCustom.filePath .. BanditCustom.clanFile
        local file = assert(getModFileReader("Bandits2", path, false), path)
        local first = file:readLine()
        file:close()
        assert(first and first:find("%["), "missing clan records")
        return path .. " original=" .. tostring(SandboxVars.Bandits.General_OriginalBandits)
    end)
    check("catalog", function()
        local stats = BanditCustom.GetStats()
        for id in pairs(BanditCustom.ClanGetAll()) do
            if next(BanditCustom.GetFromClan(id) or {}) and (not clan or id < clan) then clan = id end
        end
        local counts = "clans=" .. stats.clanCount .. " bandits=" .. stats.banditCount
        assert(clan, counts)
        return counts
    end)
    check("clusters", function()
        assert(type(GetBanditModData().Bandits) == "table" and type(GetBanditClusterData(1)) == "table")
        return "initialized"
    end)
    check("virtual", function()
        assert(clan, "no populated clan")
        local id = BanditServer.Spawner.Virtual(player, {cid=clan, x=9000, y=11000, z=0})
        assert(id and GetBanditClusterData(id)[id].virtual, "no virtual brain")
        return id
    end)
    check("physical", function()
        assert(clan, "no populated clan")
        local cell = getCell()
        local before = cell:getZombieList():size()
        local point = {x=math.floor(player:getX())+3, y=math.floor(player:getY()), z=0}
        BanditServer.Spawner.Clan(player, {cid=clan, size=1, spawnPoints={point}})
        local actors = cell:getZombieList()
        assert(actors:size() > before, "no new actor")
        for i=0,actors:size()-1 do
            local actor = actors:get(i)
            local id = actor:getPersistentOutfitID()
            local brain = id and GetBanditClusterData(id)[id]
            if brain and not brain.virtual then return "actor with brain " .. tostring(id) end
        end
        error("no matching actor and brain")
    end)
end)

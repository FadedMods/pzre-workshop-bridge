-- Disposable solo world only. This intentionally injures the test player.
-- Exercise a real clan spawn and the mod's own queued damage command.
-- The attack is directed. AI accuracy and animation timing are separate.
local tick, actor, before = 0
Events.OnTick.Add(function()
    tick = tick + 1
    local player = getPlayer()
    if tick == 60 then
        local clan
        for id in pairs(BanditCustom.ClanGetAll()) do
            if next(BanditCustom.GetFromClan(id) or {}) and (not clan or id < clan) then clan = id end
        end
        local point = {x=math.floor(player:getX())+3, y=math.floor(player:getY()), z=0}
        BanditServer.Spawner.Clan(player, {cid=assert(clan),size=1,spawnPoints={point},hostile=true,hostileP=true})
        local actors = getCell():getZombieList()
        for i=0,actors:size()-1 do
            if actors:get(i):getOutfitName() then actor = actors:get(i) break end
        end
        assert(actor, "no physical attacker")
        actor:faceThisObject(player)
    elseif tick == 180 then
        assert(BanditBrain.Get(actor) and Bandit.IsHostile(actor), "hostile brain not running")
        before = player:getBodyDamage():getOverallBodyHealth()
        local item = BanditCompatibility.InstanceItem("Base.BaseballBat")
        assert(item:getMinDamage() > 0 and item:getMaxDamage() >= item:getMinDamage())
        PlayerDamageModel.MeleeHit(actor, player, item)
    elseif tick == 190 then
        local after = player:getBodyDamage():getOverallBodyHealth()
        assert(after < before, "player damage command did not land")
        print("BANDIT-MELEE health="..before.."->"..after)
    end
end)

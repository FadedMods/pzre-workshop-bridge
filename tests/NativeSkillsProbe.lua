local checked
Events.OnInitGlobalModData.Add(function() checked = false end)
Events.OnTick.Add(function()
    if checked then return end
    local player = getPlayer()
    if not player or player:DistToSquared(8066.5, 11711.5) > 1 then return end
    local mechanics = Perks.Mechanics
    local level = player:getPerkLevel(mechanics)
    if phase == "create" and (level ~= 2 or player:getPerkLevel(Perks.Woodwork) ~= 10) then return end
    assert(Perks.FromString("Mechanics") == mechanics)
    assert(Perks.fromIndex(mechanics:index()) == mechanics)
    assert(Perks.FromString("BridgeUnknownPerk") == Perks.MAX)
    assert(PerkFactory.getPerkName(Perks.Woodwork) == "Carpentry")
    assert(player:getPerkLevel(Perks.Woodwork) == 10)
    local xp = player:getXp()
    assert(xp == player:getXp() and xp ~= player:getCharacterActions())
    if phase == "create" then
        local initial = xp:getXP(mechanics)
        print(string.format("Skill probe read %d xp %d", level, initial))
        xp:AddXPNoMultiplier(mechanics, 500)
        xp:AddXP(mechanics, 17, true)
        assert(xp:getXP(mechanics) == initial + 517)
        assert(player:getPerkLevel(mechanics) == 3)
    end
    checked = true
    print(string.format("Skill probe %s Mechanics %d xp %d", phase,
        player:getPerkLevel(mechanics), xp:getXP(mechanics)))
end)

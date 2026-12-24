-- December town fixture with 30,685 original sprites and Water Expanded's cistern and tank packs.
-- The same IDs must work with the six cisterns pre-baked or both packs added in one pass.
local expectedSprites = {{"Fire_01_0", 0}, {"weapons_01_9", 30684}, {"cistern_0", 30685}}
for i = 0, 4 do
    table.insert(expectedSprites, {"cistern_small_" .. i, 30686 + i})
end
for i, suffix in ipairs({0, 1, 10, 11, 16, 17, 18, 19, 2, 24, 25, 26, 27, 3, 32, 33, 34, 35, 8, 9}) do
    table.insert(expectedSprites, {"strong_heavy_tanks_" .. suffix, 30690 + i})
end
Events.OnGameStart.Add(function()
    local manager = getSpriteManager("")
    for _, row in ipairs(expectedSprites) do
        local name, id = row[1], row[2]
        local sprite = assert(getSprite(name), "missing town sprite " .. name)
        assert(sprite:getName() == name and sprite:getID() == id, name .. " ID " .. tostring(sprite:getID()))
        assert(manager:getSprite(id) == sprite, "reverse lookup failed for " .. name)
        print("PZRE-TOWN verified " .. name .. " " .. tostring(id))
    end
    local tank = assert(getSprite("strong_heavy_tanks_0"))
    assert(tank:getProperty("CustomName") == "500L", "missing Workshop property")
    print("PZRE-TOWN passed")
end)

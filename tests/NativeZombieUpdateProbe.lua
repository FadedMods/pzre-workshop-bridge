local checked = false

Events.OnZombieUpdate.Add(function(zombie)
    if checked or zombie:isDead() then return end
    local x, y, z = zombie:getX(), zombie:getY(), zombie:getZ()
    if math.abs(x - 8496.5) > 3 or math.abs(y - 11562.5) > 3 or z ~= 0 then return end

    assert(instanceof(zombie, "IsoZombie"))
    assert(zombie:getOnlineID() > 0 and zombie:getHealth() > 0)
    assert(type(zombie:isFemale()) == "boolean" and type(zombie:isCrawling()) == "boolean")
    assert(zombie:getActionStateName() ~= "")
    assert(type(zombie:getPersistentOutfitID()) == "number")

    local roster = getCell():getZombieList()
    local found = false
    for i = 0, roster:size() - 1 do
        if roster:get(i) == zombie then
            found = true
            break
        end
    end
    assert(found, "updated zombie missing from the native cell list")

    local square = zombie:getCurrentSquare()
    if not square then return end
    assert(square:getX() == math.floor(x) and square:getY() == math.floor(y) and square:getZ() == z)
    local moving = square:getMovingObjects()
    for i = 0, moving:size() - 1 do
        if moving:get(i) == zombie then
            checked = true
            print(string.format("8e26 zombie probe passed: native update, cell and square share zombie %d", zombie:getOnlineID()))
            return
        end
    end
    error("updated zombie missing from the current square")
end)

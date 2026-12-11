local list
local first
local previousLive, previousDead, previousNear
local hasSeenCrowd = false
local checkedFloor
local previousHudCount

Events.OnGameStart.Add(function()
    local player = assert(getSpecificPlayer(0))
    local cell = assert(getCell())
    assert(player:getCell() == cell)
    assert(getNumActivePlayers() == 1)
    local square = assert(player:getCurrentSquare())
    assert(square:getX() == math.floor(player:getX()))
    assert(square:getY() == math.floor(player:getY()))
    assert(square:getZ() == math.floor(player:getZ()))
    list = assert(cell:getZombieList())
    first = nil
    assert(getGameTime():getTimeOfDay() >= 0 and getGameTime():getTimeOfDay() < 24)
    print(string.format("Zombie probe player %.2f %.2f %.2f", player:getX(), player:getY(), player:getZ()))
    print(string.format("Zombie probe world age %.4f hours", getGameTime():getWorldAgeHours()))
end)

Events.OnTick.Add(function()
    local player = assert(getPlayer())
    assert(list == getCell():getZombieList(), "Zombie list changed within the same world")
    if not checkedFloor then
        local tile = getCell():getGridSquare(8066, 11711, 0)
        if tile and tile:isSolidFloor() then
            assert(tile:getX() == 8066 and tile:getY() == 11711)
            assert(getCell():getGridSquare(-1, 11711, 0) == nil)
            checkedFloor = true
            print("Zombie probe loaded floor")
        end
    end
    local size = list:size()
    assert(list:isEmpty() == (size == 0))
    assert(list:get(-1) == nil and list:get(size) == nil)

    local live, dead, near = 0, 0, 0
    local blocks = {}
    for index = 0, size - 1 do
        local zombie = assert(list:get(index))
        assert(instanceof(zombie, "IsoZombie"))
        local x, y, z = zombie:getX(), zombie:getY(), zombie:getZ()
        assert(x == x and y == y and z == z)
        if zombie:isDead() then
            dead = dead + 1
        else
            live = live + 1
            local dx, dy = x - player:getX(), y - player:getY()
            if dx * dx + dy * dy <= 900 and math.abs(z - player:getZ()) <= 1 then
                near = near + 1
                blocks[math.floor(x / 8)] = true
            end
        end
    end
    if live == 3 and near == 2 then
        assert(blocks[1008] and blocks[1009], "Nearby zombies did not span two native blocks")
        assert(not first or first == list:get(0), "Zombie identity changed while the zombie was still alive")
        first = list:get(0)
        hasSeenCrowd = true
    end
    if hasSeenCrowd and dead == 3 then
        assert(first == list:get(0) and first:isDead(), "A cached zombie did not reflect its native death")
    end
    if live ~= previousLive or dead ~= previousDead or near ~= previousNear then
        previousLive, previousDead, previousNear = live, dead, near
        print(string.format("Zombie probe live=%d dead=%d near=%d", live, dead, near))
    end
    local hud = CSR_NearbyDensityHUD
    if hud and hud.getCachedCount then
        local count = hud.getCachedCount(0)
        if count ~= previousHudCount then
            previousHudCount = count
            print("Common Sense probe nearby=" .. tostring(count))
        end
    end
end)

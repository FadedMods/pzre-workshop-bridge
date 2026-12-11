local sim = assert(FpeSimulation)
assert(sim.apiVersion == 1)
assert(not sim.status().available and sim.status().zombies == -1)
assert(sim.nearby(8066, 11711, 0, 8) == nil)
assert(#sim.nearbyBatch({{8066, 11711, 0, 8}}) == 0)
assert(not pcall(sim.nearby, 8066, 11711, 0, 129))
assert(not pcall(sim.nearby, 8066, 11711, 0.5, 8))
assert(not pcall(sim.nearbyBatch, {{8066, 11711, 0, '8'}}))
assert(not pcall(sim.addSystem, "invalid", 1, function() end))

local order, sample, empty = {}, {}, {}
local firstWorld, previousWorld = nil, 0
local orderVerified, deathVerified = false, false

assert(sim.addSystem("probe.first", 1, function(tick, world, backend)
    assert(backend == "pzre")
    firstWorld = firstWorld or world
    local status = sim.status()
    assert(status.available and status.world == world and status.tick == tick)
    if world ~= firstWorld or tick > 2 then return end
    order[#order + 1] = "first" .. tick
    if tick == 1 then
        assert(sim.removeSystem("probe.second"))
        assert(sim.addSystem("probe.third", 1, function(step, generation)
            if generation == firstWorld and step <= 2 then order[#order + 1] = "third" .. step end
        end))
    end
end))
assert(sim.addSystem("probe.second", 1, function(tick, world)
    if world == firstWorld and tick <= 2 then order[#order + 1] = "second" .. tick end
end))
assert(sim.addSystem("probe.rollback", 1, function(tick, world)
    if world == firstWorld and tick == 1 then
        assert(sim.removeSystem("probe.first"))
        error("intentional simulation registration rollback")
    end
end))
assert(not sim.addSystem("probe.first", 1, function() end))
assert(not sim.removeSystem("probe.absent"))

local function liveRows()
    local cell = assert(getCell())
    local list = assert(cell:getZombieList())
    local live, dead = {}, 0
    for i = 0, list:size() - 1 do
        local zombie = assert(list:get(i))
        if zombie:isDead() then
            dead = dead + 1
        else
            live[#live + 1] = {x = zombie:getX(), y = zombie:getY(), floor = math.floor(zombie:getZ())}
        end
    end
    return live, dead
end

local function compare(queries, answers, live, status)
    assert(#queries == #answers)
    for i, query in ipairs(queries) do
        local count, distance, nearest = 0, math.huge, nil
        for _, zombie in ipairs(live) do
            local dx, dy = zombie.x - query[1], zombie.y - query[2]
            local square = dx * dx + dy * dy
            if zombie.floor == query[3] and square <= query[4] * query[4] then
                count = count + 1
                if square < distance then
                    distance, nearest = square, zombie
                end
            end
        end
        local answer = answers[i]
        assert(answer.world == status.world and answer.tick == status.tick)
        assert(answer.zombies == count, "Neighborhood disagrees with the native list")
        if nearest then
            assert(answer.nearest.x == nearest.x and answer.nearest.y == nearest.y)
            assert(answer.nearest.floor == nearest.floor)
        else
            assert(answer.nearest == nil)
        end
    end
end

Events.OnGameStart.Add(function()
    local status = sim.status()
    assert(not status.available and status.tick == 0 and status.zombies == -1)
    print("FPE simulation snapshot retired before world start")
end)

Events.OnTick.Add(function()
    local status = sim.status()
    if not status.available then return end
    if status.world ~= previousWorld then
        assert(status.world > previousWorld and status.tick == 1)
        previousWorld = status.world
        print(string.format("FPE simulation generation %d starts at tick %d", status.world, status.tick))
    end
    if not orderVerified and status.world == firstWorld and status.tick == 2 then
        assert(table.concat(order, ",") == "first1,second1,first2,third2")
        orderVerified = true
        print("FPE simulation preserved callback order, deferred changes and failure rollback")
    end

    if status.zombies == 320 and not sample[status.world] then
        local live = liveRows()
        assert(#live == 320)
        local player = assert(getPlayer())
        local x, y, floor = player:getX(), player:getY(), math.floor(player:getZ())
        local first = live[1]
        local queries = {{first.x, first.y, first.floor, 0}, {first.x + 8, first.y, first.floor, 8},
            {x, y, floor + 1, 128}, {x, y, floor, 128}}
        for i = 5, 128 do queries[i] = {x + i % 7, y - i % 5, floor, i % 129} end
        compare(queries, sim.nearbyBatch(queries), live, status)
        compare({queries[1]}, {sim.nearby(table.unpack(queries[1]))}, live, status)
        local after = sim.status()
        assert(after.queries == status.queries + 129 and after.nativeBatches == status.nativeBatches + 2)
        assert(after.nativeSteps > 0 and after.javaSteps == 0 and after.rejectedFrames == 0)
        sample[status.world] = true
        print(string.format("FPE simulation matched 129 queries against 320 live zombies in world %d", status.world))
    elseif sample[status.world] and status.zombies == 0 and not deathVerified then
        local _, dead = liveRows()
        assert(dead == 320, "Native fixture should retain all 320 dead zombies")
        local result = assert(sim.nearby(8066, 11711, 0, 128))
        assert(result.zombies == 0 and result.nearest == nil)
        deathVerified = true
        print("FPE simulation excluded 320 native dead zombies")
    elseif status.zombies == 0 and not empty[status.world] then
        local result = assert(sim.nearby(8066, 11711, 0, 8))
        assert(result.zombies == 0 and result.nearest == nil)
        empty[status.world] = true
        print(string.format("FPE simulation returned an empty neighborhood in world %d", status.world))
    end
end)

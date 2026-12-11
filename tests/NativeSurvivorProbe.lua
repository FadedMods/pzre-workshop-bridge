local owner = "pzre.test.survivor"
local data, stage, beforeRestore

local function call(name, ...)
    local value, why = FadedJavaLoaderBridge.callJava(owner, name, ...)
    assert(why == nil and value ~= nil, tostring(why))
    return value
end

local function state()
    local value = call("state")
    if value == "pending" then return end
    local id, x, y, energy, active, draws, entered = value:match("^(%d+)|([%d.-]+)|([%d.-]+)|([%d.-]+)|(%d+)|(%d+)|(%d+)$")
    assert(id, value)
    return tonumber(id), tonumber(x), tonumber(y), tonumber(energy), active == "1", tonumber(draws), tonumber(entered)
end

Events.OnGameStart.Add(function()
    data = ModData.getOrCreate("pzre.survivor.probe")
    stage = data.id and "restore" or "spawn"
    if stage == "restore" then
        local id, _, _, _, _, draws, entered = state()
        assert(id == data.id and entered == id, "Java OnGameStart ran before survivor restoration")
        beforeRestore = draws
    end
end)

Events.OnTick.Add(function()
    local player = getPlayer()
    if not player or math.abs(player:getX() - 8067.5) > 0.1 then return end
    if stage == "spawn" then
        assert(call("spawn", 8070.5, 11711.5) > 0)
        stage = "wait"
        return
    end
    if stage == "done" then return end
    local id, x, y, energy, active, draws = state()
    if not active or draws == 0 then return end
    if stage == "wait" then
        assert(math.abs(x - player:getX()) > 2 and call("move", 8079.5, 11711.5))
        stage = "move"
    elseif stage == "move" and x > 8075 then
        data.id = id
        stage = "done"
        print(string.format("Java survivor probe moved actor %d to %.3f %.3f with %d body submissions", id, x, y, draws))
    elseif stage == "restore" and draws > beforeRestore then
        assert(id == data.id and math.abs(x - data.x) < 2 and math.abs(y - data.y) < 2
            and math.abs(energy - data.energy) < 0.03, "Incorrect restored survivor state")
        stage = "done"
        print(string.format("Java survivor probe restored actor %d at %.3f %.3f endurance %.3f with %d new body submissions",
            id, x, y, energy, draws - beforeRestore))
    end
end)

Events.OnSave.Add(function()
    if not data or not data.id then return end
    local id, x, y, energy = state()
    assert(id == data.id)
    data.x, data.y, data.energy = x, y, energy
    print(string.format("Java survivor probe captured actor %d at %.3f %.3f endurance %.3f", id, x, y, energy))
end)

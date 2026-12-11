local owner = "pzre.test.actors"
local progress, reopened, completed

local function near(a, b, tolerance)
    return math.abs(a - b) < tolerance
end

local function call(name, ...)
    local value, failure = FadedJavaLoaderBridge.callJava(owner, name, ...)
    assert(failure == nil and value ~= nil, tostring(failure))
    return value
end

Events.OnGameStart.Add(function()
    progress = ModData.getOrCreate("PZRE.JavaActorProbe")
    reopened = progress.jogger == true
    completed = {}
end)

Events.OnTick.Add(function()
    if not completed then return end
    local player = getPlayer()
    if not player then return end
    local x, y, z = player:getX(), player:getY(), player:getZ()
    if completed.reload and near(x, 8071.5, 3) and near(y, 11711.5, 3) and not completed.exited then
        local seat, vehicle = call("actor"):match("|(-?%d+)|(%d+)$")
        if seat == "0" and vehicle ~= "0" and not completed.mounted then
            completed.mounted = vehicle
            print("Java actor probe mounted native vehicle " .. vehicle .. " in the driver seat")
        elseif seat == "-1" and vehicle == "0" and completed.mounted then
            completed.exited = true
            print("Java actor probe cleared the vehicle on exit")
        end
    end
    local phase = near(x, 8066.5, 0.1) and near(y, 11711.5, 0.1) and "plain"
        or near(x, 8180.5, 0.1) and near(y, 11690.5, 0.1) and (reopened and "reload" or "jogger")
    if not phase or completed[phase] or (phase == "jogger" and not progress.plain) then return end

    local actor = call("actor")
    local jx, jy, jz, health, endurance, direction, world = actor:match(
        "^([%d.-]+)|([%d.-]+)|([%d.-]+)|([%d.-]+)|([%d.-]+)|(%a+)|(%d+)|")
    assert(jx and near(x, tonumber(jx), 0.01) and near(y, tonumber(jy), 0.01)
        and near(z, tonumber(jz), 0.01), "Java coordinates disagree with the native Lua actor")
    if phase == "plain" and (direction ~= "N" or not near(tonumber(health), 0.74, 0.02)) then return end
    if phase == "jogger" and (direction ~= "E" or not near(tonumber(health), 0.68, 0.02)) then return end

    local cx, cy, chunkX, chunkY, tiles, sequence = call("scene"):match(
        "^([%d.-]+)|([%d.-]+)|(%d+)|(%d+)|(%d+)|(%d+)$")
    if not cx or not near(x, tonumber(cx), 4) or not near(y, tonumber(cy), 4) then return end

    completed[phase] = true
    local delta = call("exert", 0.20)
    local expected = phase == "plain" and 0.20 or 0.18
    assert(near(delta, expected, 0.0001), "Unexpected native endurance cost " .. tostring(delta))
    if phase ~= "reload" then progress[phase] = true end
    print(string.format("Java actor probe %s world %s at %.2f %.2f %.2f facing %s health %s endurance %s -> %.4f",
        phase, world, x, y, z, direction, health, endurance, tonumber(endurance) - delta))
    print(string.format("Java actor probe %s frame %s camera %s %s chunk %s %s decoded %s tile floors",
        phase, sequence, cx, cy, chunkX, chunkY, tiles))
end)

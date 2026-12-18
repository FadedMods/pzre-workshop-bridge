-- Disposable single-player worlds only. Drives Project A-Life's own admin actions
-- (the same specs its admin panel runs) one at a time and records what the mod
-- reports back, so each subsystem is exercised through its real entry point.
-- Prints one PZRE-SWEEP line per step, reply, console message and fault change.
local STEPS = {
    -- The mod's own Diagnostics switch (what its options toggle sends); its debug commands refuse without it.
    { at = 1, command = "alifeDiagnostics", args = { enabled = true } },
    -- Read-only diagnostics first: the mod's own view of its modules.
    { at = 2, id = "diag.qa" }, { at = 3, id = "diag.health" }, { at = 4, id = "pop.report" },
    { at = 5, id = "rep.view" }, { at = 6, id = "world.visit.state" }, { at = 7, id = "world.raidvoice.info" },
    { at = 8, id = "world.pickedover.info" }, { at = 9, id = "pop.census" },
    -- Friendly or ambient world events.
    { at = 12, id = "world.meta.gunfire" }, { at = 14, id = "world.meta.ambience" },
    { at = 16, id = "world.meta.heli" }, { at = 20, id = "world.meta.military" },
    { at = 24, id = "world.whiz.test" }, { at = 26, id = "world.meta.crash" },
    { at = 34, id = "world.visit.mark" }, { at = 36, id = "world.visit.tick" }, { at = 37, id = "world.visit.diag" },
    { at = 38, id = "world.pickedover.mark" }, { at = 40, id = "world.outpost.lights" },
    { at = 44, id = "overview.quickSpawn" }, { at = 46, id = "cars.spawn" },
    { at = 52, id = "world.support.car" }, { at = 70, id = "world.support.heli" },
    { at = 88, id = "world.heli.orbit" }, { at = 100, id = "world.heli.orbit.stop" },
    -- Hostile encounters last: they can kill the test player.
    { at = 104, id = "world.car.pullup" }, { at = 124, id = "world.car.driveby.test" },
    { at = 150, id = "world.heli.drop" }, { at = 175, id = "world.heli2.drop" },
    { at = 200, id = "world.raid" },
    { at = 232, id = "diag.blackbox.combat" }, { at = 234, id = "diag.qa" }, { at = 236, id = "diag.health" },
}

local started, nextStep, lastFaults, lastHealth, installed = nil, 1, 0, nil, false

local function now() return (getTimestampMs and getTimestampMs() or 0) / 1000 end

local function flat(value, depth)
    depth = depth or 0
    if type(value) ~= "table" then return tostring(value) end
    if depth > 1 then return "{...}" end
    local keys = {}
    for k in pairs(value) do keys[#keys + 1] = tostring(k) end
    table.sort(keys)
    local parts = {}
    for i = 1, math.min(#keys, 14) do
        local k = keys[i]
        local v = value[k]
        if v == nil then v = value[tonumber(k)] end
        parts[#parts + 1] = k .. "=" .. flat(v, depth + 1)
    end
    if #keys > 14 then parts[#parts + 1] = "+" .. (#keys - 14) end
    return "{" .. table.concat(parts, " ") .. "}"
end

local function line(kind, text)
    print("PZRE-SWEEP " .. kind .. " " .. string.gsub(tostring(text), "[\r\n]+", " | "))
end

local function install(a)
    if installed then return end
    installed = true
    local receive = a.DebugClientReceive
    if type(receive) == "function" then
        a.DebugClientReceive = function(module, command, payload)
            line("reply", tostring(command) .. " " .. string.sub(flat(payload), 1, 600))
            return receive(module, command, payload)
        end
    end
    Events.OnServerCommand.Add(function(module, command, payload)
        if module == "ProjectALife" then
            line("server", tostring(command) .. " " .. string.sub(flat(payload), 1, 400))
        end
    end)
    local console = a.AdminConsole
    if console and type(console.log) == "function" then
        local log = console.log
        console.log = function(playerNum, text, level, ...)
            line("console", tostring(level or "info") .. " " .. tostring(text))
            return log(playerNum, text, level, ...)
        end
    end
end

local function run(a, id)
    local spec = a.AdminActions.get(id)
    if not spec then line("step", id .. " fail unknown action") return end
    local ok, result = pcall(a.AdminConsole.execute, spec, 0, nil)
    line("step", id .. " " .. ((ok and result ~= false) and "sent" or "fail") .. " " .. tostring(result) ..
        " scope=" .. tostring(spec.scope) .. " " .. tostring(spec.command or spec.client))
end

Events.OnTick.Add(function()
    local a, player = ProjectALife, getPlayer()
    if not player or not a or not a.Runtime or not a.Runtime.started or not a.AdminConsole then return end
    install(a)
    local t = now()
    started = started or t
    local elapsed = t - started
    local metrics = a.Runtime.metrics
    if metrics.faults ~= lastFaults then
        line("fault", tostring(metrics.faults) .. " " .. tostring(metrics.lastFault or a.Runtime.lastError))
        lastFaults = metrics.faults
    end
    local health = player:getHealth()
    if health ~= lastHealth then
        if lastHealth and math.abs((health or 0) - lastHealth) >= 0.01 then
            line("player", string.format("health %.3f -> %.3f dead=%s", lastHealth, health, tostring(player:isDead())))
        end
        lastHealth = health
    end
    local step = STEPS[nextStep]
    if step and elapsed >= step.at then
        nextStep = nextStep + 1
        line("at", string.format("%.1f", elapsed))
        if step.command then
            sendClientCommand(player, "ProjectALife", step.command, step.args or {})
            line("step", step.command .. " sent command")
        else
            run(a, step.id)
        end
    end
end)

Events.OnSave.Add(function()
    local a = ProjectALife
    if not a or not a.Runtime then return end
    local count = 0
    if a.ActorRegistry and a.ActorRegistry.each then a.ActorRegistry.each(function() count = count + 1 end) end
    line("save", string.format("steps=%d/%d actors=%d ticks=%d faults=%d error=%s", nextStep - 1, #STEPS, count,
        a.Runtime.metrics.ticks, a.Runtime.metrics.faults, tostring(a.Runtime.metrics.lastFault or a.Runtime.lastError)))
end)

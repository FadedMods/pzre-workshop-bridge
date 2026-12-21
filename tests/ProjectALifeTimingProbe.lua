-- Add to a disposable LuaSweep session with Project A-Life. Read the mod's own
-- timing counters without wrapping its callbacks or changing simulation settings.
local reported = false
Events.OnSave.Add(function()
    if reported then return end
    local runtime = ProjectALife and ProjectALife.Runtime
    local metrics = runtime and runtime.metrics
    assert(metrics and metrics.subsystems, "Project A-Life timing counters unavailable")
    local names = {}
    for name in pairs(metrics.subsystems) do names[#names+1] = name end
    table.sort(names, function(a,b)
        return metrics.subsystems[a].totalMs > metrics.subsystems[b].totalMs
    end)
    print("PZRE-ALIFE-TIMING ticks=" .. tostring(metrics.ticks) .. " faults=" .. tostring(metrics.faults))
    for i=1,math.min(12,#names) do
        local name = names[i]
        local row = metrics.subsystems[name]
        print(string.format("PZRE-ALIFE-TIMING %s calls=%d total_ms=%d max_ms=%d",
            name, row.calls, row.totalMs, row.maximumMs))
    end
    reported = true
end)

-- Read only. Run alongside an unmodified Workshop copy on a fresh world and on reload.
local first, reported
Events.OnTick.Add(function()
    local runtime = ProjectALife and ProjectALife.Runtime
    if reported or not runtime or not runtime.started then return end
    local ticks = runtime.metrics.ticks
    first = first or ticks
    if ticks < first + 3 then return end
    reported = true
    local catalog = assert(ProjectALife.Catalog.current)
    assert(runtime.enabled and #catalog.factionOrder > 0 and #catalog.npcOrder > 0)
    print(string.format("PZRE-ALIFE ticking factions=%d profiles=%d ticks=%d faults=%d",
        #catalog.factionOrder, #catalog.npcOrder, ticks, runtime.metrics.faults))
end)

Events.OnSave.Add(function()
    local runtime = assert(ProjectALife.Runtime)
    print(string.format("PZRE-ALIFE save started=%s ticks=%d faults=%d error=%s",
        tostring(runtime.started), runtime.metrics.ticks, runtime.metrics.faults,
        tostring(runtime.metrics.lastFault or runtime.lastError)))
end)

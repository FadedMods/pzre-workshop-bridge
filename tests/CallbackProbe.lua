-- Registration changes apply to the next dispatch. Removed callbacks must
-- be skipped even if a dispatch already holds a snapshot of the old list.
local event = LuaEventManager.AddEvent("BridgeProbe")
local order = ""
local function third() order = order .. "3" end
local function second() order = order .. "2" end
local function first()
    order = order .. "1"
    event.Remove(first)
    event.Remove(second)
    event.Add(third)
    triggerEvent("BridgeProbe")
end
event.Add(first)
event.Add(second)
event.Add(second)
triggerEvent("BridgeProbe")
assert(order == "1232", order)
order = ""
triggerEvent("BridgeProbe")
assert(order == "23", order)

-- The failing callback changes two old lists and creates a fresh event.
-- The following callback and the next tick must see the original lists.
local ticks, hits = 0, 0
local function poison() error("mutation escaped rollback") end
local function healthy() hits = hits + 1 end
event.Add(healthy)
local function failOnce()
    ticks = ticks + 1
    if ticks > 1 then return end
    event.Remove(healthy)
    event.Add(poison)
    Events.OnTick.Remove(failOnce)
    Events.OnTick.Add(poison)
    LuaEventManager.AddEvent("BridgeTransient").Add(poison)
    Events.BridgeImplicit.Add(poison)
    error("expected callback rollback")
end
Events.OnTick.Add(failOnce)
Events.OnTick.Add(function()
    if ticks <= 2 then
        assert(rawget(Events, "BridgeTransient") == nil)
        assert(rawget(Events, "BridgeImplicit") == nil)
        triggerEvent("BridgeProbe")
        assert(hits == ticks)
        if ticks == 2 then print("CALLBACK-PROBE passed") end
    end
end)

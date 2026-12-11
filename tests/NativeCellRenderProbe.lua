local reported

Events.OnTick.Add(function()
    local value, failure = FadedJavaLoaderBridge.callJava("pzre.test.cellrender", "state")
    assert(failure == nil, tostring(failure))
    if value == "pending" then return end
    local world, frames, snapshot = value:match("^(%d+)|(%d+)|(%d+)$")
    assert(world, "Malformed Java cell render state")
    if world ~= reported then
        reported = world
        print(string.format("Java cell render probe world %s with %s mixed frames and native scene %s",
            world, frames, snapshot))
    end
end)

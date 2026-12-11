local frames = 0

local function call(label, owner, name, ...)
    local bridge = FadedJavaLoaderBridge
    if not bridge or type(bridge.callJava) ~= "function" then
        print("FPE/Echoes probe " .. label .. " unavailable: Java bridge missing")
        return
    end

    local ok, value, detail = pcall(bridge.callJava, owner, name, ...)
    print(string.format("FPE/Echoes probe %s returned=%s value=%s detail=%s",
        label, tostring(ok), tostring(value), tostring(detail)))
end

Events.OnGameStart.Add(function()
    frames = 0
    local player = assert(getPlayer(), "Combined probe requires a native player")
    print(string.format("FPE/Echoes probe native player %.2f %.2f %.2f", player:getX(), player:getY(), player:getZ()))
    call("FPE select ISOMETRIC_3D", "faded.performance.evolution", "selectPerspective", "ISOMETRIC_3D")
    call("Echoes encounterRuntime", "faded.echoesofhumanity", "encounterRuntime")
end)

Events.OnTick.Add(function()
    frames = frames + 1
    if frames == 120 then
        call("FPE status after 120 frames", "faded.performance.evolution", "status")
        call("Echoes encounterRuntime after 120 frames", "faded.echoesofhumanity", "encounterRuntime")
    end
end)

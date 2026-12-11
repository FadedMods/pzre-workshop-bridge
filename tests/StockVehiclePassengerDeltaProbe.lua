local function sample()
    if not getSpecificPlayer(0) then return end
    local message, failure = FadedJavaLoaderBridge.callJava("pzre.vehiclepassengerprobe", "sample")
    assert(not failure, tostring(failure))
    if message and message ~= "" then print("Stock vehicle passenger probe " .. message) end
end

Events.OnTick.Add(sample)

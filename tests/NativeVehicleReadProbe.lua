local checked = false
local seenList = false

Events.OnTick.Add(function()
    if checked then return end
    local cell = getCell()
    if not cell then return end
    local vehicles = cell:getVehicles()
    if not seenList then
        seenList = true
        print("8e26 vehicle probe saw native roster size " .. vehicles:size())
    end
    for i = 0, vehicles:size() - 1 do
        local car = vehicles:get(i)
        if math.abs(car:getX() - 8071.5) < 1 and math.abs(car:getY() - 11711.5) < 1
                and car:getScriptName() == "Base.CarNormal" then
            assert(getVehicleById(car:getId()) == car and vehicles:contains(car))
            assert(car:getZ() == 0 and car:getSkinIndex() >= 0)
            assert(car:getScript():getFullName() == car:getScriptName())
            local extents = car:getScript():getExtents()
            assert(extents:x() > 0 and extents:y() > 0 and extents:z() > extents:x())
            local scripts = getScriptManager():getAllVehicleScripts()
            local matched = false
            for j = 0, scripts:size() - 1 do
                local script = scripts:get(j)
                if script:getFullName() == car:getScriptName() then
                    local box = script:getExtents()
                    assert(box:x() == extents:x() and box:y() == extents:y() and box:z() == extents:z())
                    matched = true
                    break
                end
            end
            assert(matched)
            assert(not car:isEngineRunning() and math.abs(car:getCurrentSpeedKmHour()) < 0.1)
            assert(car:isIntersectingSquare(8071, 11711, 0))
            assert(car:getMaxPassengers() > 0 and car:getSeat(getPlayer()) == -1 and car:getDriver() == nil)
            assert(car:getPartCount() > 0 and car:getPartByIndex(-1) == nil)
            local engine = assert(car:getPartById("Engine"))
            assert(engine:getId() == "Engine" and engine:getVehicle() == car)
            assert(car:getPartByIndex(engine:getIndex()) == engine)
            assert(car:getVehicleTowing() == nil and car:getVehicleTowedBy() == nil)
            local square = car:getSquare()
            if square then assert(square:getVehicleContainer() == car) end
            checked = true
            print(string.format("8e26 vehicle probe passed: CarNormal %d, %d parts, %d seats", car:getId(),
                car:getPartCount(), car:getMaxPassengers()))
            return
        end
    end
end)

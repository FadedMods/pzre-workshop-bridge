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

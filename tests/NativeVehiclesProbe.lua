local verifiedVehicle
local verifiedTow
local verifiedEngine
local vehicleDataKey = "WorkshopBridge.VehicleProbe"

-- Stock Kahlua returns a java.util.Random and seeds it with the Java hash.
local random = newrandom()
random:seed("bridge")
assert(random:random(100) == 56 and random:random(-3, 4) == 1)
assert(math.abs(random:random() - 0.19421591543666505) < 1e-15)
random:seed(337)
assert(random:random(100) == 40)
local first, second = unpack({17, 33})
assert(first == 17 and second == 33)
print("Vehicle probe matched stock seeded random and unpack")

Events.OnInitGlobalModData.Add(function()
    verifiedVehicle = false
    verifiedTow = false
    verifiedEngine = false
end)

Events.OnTick.Add(function()
    if verifiedVehicle then return end
    local cell = getCell()
    local list = cell and cell:getVehicles()
    if not list or list:isEmpty() then return end
    local probe = ModData.getOrCreate(vehicleDataKey)
    for i = 0, list:size() - 1 do
        local vehicle = list:get(i)
        local atStart = phase == "create" and math.abs(vehicle:getX() - 8071.5) < 0.1
            and math.abs(vehicle:getY() - 11711.5) < 0.1
        if atStart or vehicle:getId() == probe.car then
            local square = vehicle:getSquare()
            if not square then return end
            verifiedVehicle = true
            assert(instanceof(vehicle, "BaseVehicle") and instanceof(vehicle, "IsoMovingObject"))
            assert(vehicle:getScriptName() == "Base.CarNormal", tostring(vehicle:getScriptName()))
            assert(list == cell:getVehicles() and list:contains(vehicle))
            assert(instanceof(list, "Set"))
            local iterator, array = list:iterator(), list:toArray()
            assert(#array == list:size() and array[i + 1] == vehicle)
            for index = 1, #array do
                assert(iterator:hasNext() and iterator:next() == array[index])
            end
            assert(not iterator:hasNext() and not pcall(function() iterator:next() end))
            print("Vehicle probe matched iterator and array to the live vehicle list")
            assert(square:getX() == math.floor(vehicle:getX()) and square:getY() == math.floor(vehicle:getY())
                and square:getZ() == 0)
            local id = vehicle:getId()
            assert(id == vehicle:getSqlId() and getVehicleById(id) == vehicle)
            assert(getVehicleById(-1) == nil and vehicle:getSkinIndex() >= 0)
            local data = vehicle:getModData()
            if phase == "create" then
                data[vehicleDataKey], probe.car = id, id
                assert(not vehicle:getVehicleTowing() and not vehicle:getVehicleTowedBy())
                assert(not vehicle:isEngineRunning())
            end
            assert(data[vehicleDataKey] == id, "Vehicle ModData was not restored")
            print(string.format("Vehicle probe %s id %d at %.2f %.2f %.0f", phase, id,
                vehicle:getX(), vehicle:getY(), vehicle:getZ()))
            return
        end
    end
end)

Events.OnTick.Add(function()
    if verifiedEngine or not verifiedVehicle then return end
    local car = getVehicleById(ModData.getOrCreate(vehicleDataKey).car)
    if car and car:isEngineRunning() then
        verifiedEngine = true
        print(string.format("Vehicle probe %s engine running %d", phase, car:getId()))
    end
end)

Events.OnTick.Add(function()
    if verifiedTow or not verifiedVehicle then return end
    local probe = ModData.getOrCreate(vehicleDataKey)
    local car = assert(getVehicleById(probe.car))
    local trailer = car:getVehicleTowing()
    if not trailer then return end
    verifiedTow = true
    assert(trailer:getScriptName() == "Base.Trailer")
    assert(trailer:getVehicleTowedBy() == car and getVehicleById(trailer:getId()) == trailer)
    assert(not car:getVehicleTowedBy() and not trailer:getVehicleTowing())
    if withCSR then
        local server = require "CSR_RopeTowServer"
        local store = ModData.getOrCreate("CSR_RopeTow_Server")
        if phase == "create" then
            car:getModData().csrTowMaterial = "Base.Rope"
            store.legacySnapshotDone = false
            server.captureLegacy()
        end
        local entry = assert(store.vehicles[tostring(car:getSqlId())])
        assert(entry.peer == tostring(trailer:getSqlId()) and entry.legacy and entry.material == "Base.Rope")
        print("Vehicle probe Common Sense recorded the native tow partner")
    end
    print(string.format("Vehicle probe %s tow %d %d", phase, car:getId(), trailer:getId()))
end)

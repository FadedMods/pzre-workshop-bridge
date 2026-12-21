-- Disposable worlds only. Checks the bridge's answers for stock objects that are not class userdata:
-- GameTime's added methods, the stock fallback on plain tables from stock getters and on the bridge's own
-- Lua classes (an NPC's detached inventory), vehicle keys, and that setmetatable keeps its errors.
-- Prints PZRE-COVERAGE <check> ok|fail <detail>, once per check.
local done = {}
local function check(name, fn)
    if done[name] then return end
    done[name] = true
    local ok, pass, detail = pcall(fn)
    print("PZRE-COVERAGE " .. name .. " " .. ((ok and pass) and "ok" or "fail") .. " " ..
        tostring(ok and detail or pass))
end

local function worldChecks()
    check("global resolution", function()
        -- A second Lua state may reuse an address from the first. Check the
        -- names used by Gunworks and the stock character screen on each boot.
        local sync=type(addVariableToSyncList)
        local lookup=CharacterProfessionDefinition and type(CharacterProfessionDefinition.getCharacterProfessionDefinition)
        return sync=="function" and lookup=="function", "sync="..sync.." profession="..tostring(lookup)
    end)
    check("gametime methods", function()
        local t = getGameTime()
        local perDay, start, night = t:getMinutesPerDay(), t:getStartTimeOfDay(), t:getNight()
        local day = t:getHelicopterDay()
        t:setHelicopterDay(day - 1)
        local moved = t:getHelicopterDay()
        t:setHelicopterDay(day)
        return type(perDay) == "number" and perDay > 0 and type(start) == "number" and start >= 0 and start < 24
            and type(night) == "number" and night >= 0 and night <= 1 and day >= 100000 and moved == day - 1
            and t:getTrueMultiplier() == t:getMultiplier(),
            string.format("perDay=%s start=%s night=%.2f heli=%s", perDay, start, night, day)
    end)
    check("getter fallback", function()
        -- Stock methods the bridge does not implement on these plain tables answer their type's default.
        local season = getClimateManager():getSeasonName()
        local days = getGameTime():getDaysSurvived()
        local phase = getClimateMoon():getPhaseName()
        return season == "" and days == 0 and phase == "",
            string.format("season=%q days=%s phase=%q", season, tostring(days), phase)
    end)
    check("setmetatable errors", function()
        local protected = setmetatable({}, {__metatable = "locked"})
        local ok, message = pcall(function() setmetatable(protected, {}) end)
        local ok2, message2 = pcall(function() setmetatable({}, 5) end)
        return not ok and message:find("StockObjectCoverageProbe.lua:%d+: cannot change a protected metatable") ~= nil
            and not ok2 and message2:find("StockObjectCoverageProbe.lua:%d+: bad argument #2") ~= nil,
            tostring(message) .. " | " .. tostring(message2)
    end)
end

local function inventoryChecks(player)
    check("npc inventory fallback", function()
        local body = assert(createZombie(player:getX() + 3, player:getY(), 0, nil, 0, IsoDirections.S))
        local inventory = body:getInventory()
        local count = inventory:getCountType("Base.Hammer")
        local none = inventory:haveThisKeyId(424242)
        local key = assert(instanceItem("Base.CarKey"))
        key:setKeyId(424242)
        inventory:AddItem(key)
        local found = inventory:haveThisKeyId(424242)
        body:removeFromWorld()
        return count == 0 and none == nil and found == key, "countType=" .. tostring(count)
    end)
end

local function vehicleChecks(player)
    local list = getCell():getVehicles()
    local car
    for i = 0, list:size() - 1 do
        local v = list:get(i)
        if v:getScriptName() == "Base.CarNormal" then car = v break end
    end
    if not car then return end
    check("vehicle keys", function()
        local id = car:getKeyId()
        local held = player:getInventory():haveThisKeyId(id)
        if held then
            -- A reopened world: the key added before saving came back with the vehicle's id.
            return id >= 0 and held:getKeyId() == id and car:getModData()["pzre.keyId"] == id,
                "restored keyId=" .. tostring(id) .. " item=" .. tostring(held:getFullType())
        end
        local key = assert(car:createVehicleKey(), "no key item")
        assert(key:getKeyId() == id, "key id " .. tostring(key:getKeyId()))
        local inventory = player:getInventory()
        assert(inventory:haveThisKeyId(id) == nil, "found a key before adding one")
        inventory:AddItem(key)
        local found = inventory:haveThisKeyId(id)
        local stored = car:getModData()["pzre.keyId"]
        return id >= 0 and car:getKeyId() == id and found ~= nil and found:getKeyId() == id and stored == id,
            "keyId=" .. tostring(id) .. " item=" .. tostring(key:getFullType())
    end)
end

local ticks = 0
Events.OnTick.Add(function()
    local player = getPlayer()
    if not player then return end
    ticks = ticks + 1
    if ticks == 30 then worldChecks() end
    if ticks == 60 then inventoryChecks(player) end
    if ticks >= 90 and ticks % 30 == 0 then vehicleChecks(player) end
end)

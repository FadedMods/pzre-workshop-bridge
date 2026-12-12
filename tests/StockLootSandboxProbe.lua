-- Exercises three stock paths that the unchanged Common Sense Reborn and ClearView
-- packages depend on, and prints one "PZRE-PROBE <check> pass|FAIL <detail>" line each:
--   * the stock loot-window handler loop on every nearby world container;
--   * the stock campfire global object systems that four of those handlers use;
--   * the CSR settings window's catalog check and its in-game Apply, then the
--     applied value after the world is saved and reopened.
require "ISUI/LootWindow/ISLootWindowContainerControls"

local OPTION = "CommonSenseReborn.OutfitSetsMaxSlots"
local MARK = 13
local newWorld, done, waited = nil, false, 0

local function report(check, ok, detail)
    print(string.format("PZRE-PROBE %s %s %s", check, ok and "pass" or "FAIL", tostring(detail or "")))
end

local function containersNear(player, radius)
    local found, seen, cell = {}, {}, getCell()
    local px, py, pz = math.floor(player:getX()), math.floor(player:getY()), math.floor(player:getZ())
    local function add(object, container, kind)
        if object and container and not seen[container] then
            seen[container] = true
            found[#found + 1] = {object, container, kind}
        end
    end
    for y = py - radius, py + radius do
        for x = px - radius, px + radius do
            local square = cell:getGridSquare(x, y, pz)
            if square then
                local objects = square:getObjects()
                for i = 0, objects:size() - 1 do
                    local object = objects:get(i)
                    add(object, object:getContainer(), "tile")
                end
                local vehicle = square.getVehicleContainer and square:getVehicleContainer()
                if vehicle and not seen[vehicle] then
                    seen[vehicle] = true
                    for i = 0, vehicle:getPartCount() - 1 do
                        add(vehicle, vehicle:getPartByIndex(i):getItemContainer(), "vehicle")
                    end
                end
                local items = square.getWorldObjects and square:getWorldObjects()
                for i = 0, (items and items:size() or 0) - 1 do
                    local worldItem = items:get(i)
                    local item = worldItem:getItem()
                    if item and instanceof(item, "InventoryContainer") then
                        add(worldItem, item:getInventory(), "floor-bag")
                    end
                end
                local bodies = square.getStaticMovingObjects and square:getStaticMovingObjects()
                for i = 0, (bodies and bodies:size() or 0) - 1 do
                    local body = bodies:get(i)
                    add(body, body.getContainer and body:getContainer(), "corpse")
                end
            end
        end
    end
    local vehicles = cell.getVehicles and cell:getVehicles()
    for i = 0, (vehicles and vehicles:size() or 0) - 1 do
        local vehicle = vehicles:get(i)
        if not seen[vehicle] and math.abs(vehicle:getX() - px) <= radius and math.abs(vehicle:getY() - py) <= radius then
            seen[vehicle] = true
            local before = #found
            for part = 0, vehicle:getPartCount() - 1 do
                add(vehicle, vehicle:getPartByIndex(part):getItemContainer(), "vehicle")
            end
            -- A vehicle whose storage this fork does not expose still answers as the handlers' object.
            if #found == before then found[#found + 1] = {vehicle, player:getInventory(), "vehicle-object"} end
        end
    end
    return found
end

-- The same loop as ISLootWindowContainerControls:arrange and ClearView's collectHandlers.
local function checkLootHandlers(player)
    local entries = containersNear(player, 20)
    local failures, kinds = {}, {}
    for _, entry in ipairs(entries) do
        local object, container, kind = entry[1], entry[2], entry[3]
        kinds[kind] = (kinds[kind] or 0) + 1
        local lootWindow = {onCharacter = false, inventory = container, player = 0, backpacks = {}}
        for _, class in ipairs(ISLootWindowContainerControls_HandlerList) do
            local handler = class:new()
            handler.lootWindow, handler.playerNum, handler.playerObj = lootWindow, 0, player
            handler.object, handler.container = object, container
            local ok, result = pcall(handler.shouldBeVisible, handler)
            if not ok then
                local key = kind .. " " .. tostring(class.Type) .. ": " .. tostring(result)
                failures[key] = (failures[key] or 0) + 1
            end
        end
    end
    local summary = {}
    for kind, count in pairs(kinds) do summary[#summary + 1] = kind .. "=" .. count end
    local problems = {}
    for key, count in pairs(failures) do problems[#problems + 1] = key .. " x" .. count end
    table.sort(problems)
    report("loot-handlers", #entries > 0 and #problems == 0,
        "containers " .. table.concat(summary, ",") .. (#problems > 0 and " | " .. table.concat(problems, " | ") or ""))
end

local function checkCampfireSystems()
    local server = rawget(_G, "SCampfireSystem") and SCampfireSystem.instance
    local client = rawget(_G, "CCampfireSystem") and CCampfireSystem.instance
    report("campfire-systems", server ~= nil and client ~= nil,
        "server=" .. tostring(server ~= nil) .. " client=" .. tostring(client ~= nil))
end

local function checkSettings()
    local options = getSandboxOptions()
    local count = options:getNumOptions()
    local csr = 0
    for i = 0, count - 1 do
        local option = options:getOptionByIndex(i)
        if option and option:getName():find("CommonSenseReborn.", 1, true) == 1 then csr = csr + 1 end
    end
    local validation = CSRSettingsCatalog.validateRuntime(options)
    report("csr-catalog", validation.ok, "options=" .. count .. " csr=" .. csr .. " expected=" ..
        tostring(CSRSettingsCatalog.EXPECTED_OPTION_COUNT) .. " " .. table.concat(validation.errors or {}, "; "))

    local live = options:getOptionByName(OPTION)
    local function current()
        local vars = SandboxVars.CommonSenseReborn
        return live:getValue(), vars and vars.OutfitSetsMaxSlots
    end
    if newWorld then
        local value, mirror = current()
        report("csr-default", value == 8 and mirror == 8 and live:getDefaultValue() == 8,
            "value=" .. tostring(value) .. " SandboxVars=" .. tostring(mirror) .. " default=" .. tostring(live:getDefaultValue()))
        local window = CSRSettings.open(0)
        report("csr-window-editable", window and window.canEdit == true, "canEdit=" .. tostring(window and window.canEdit))
        window.working:getOptionByName(OPTION):setValue(MARK)
        window:onApply()
        value, mirror = current()
        report("csr-apply", value == MARK and mirror == MARK, "value=" .. tostring(value) .. " SandboxVars=" .. tostring(mirror))
    else
        local value, mirror = current()
        report("csr-persisted", value == MARK and mirror == MARK, "value=" .. tostring(value) .. " SandboxVars=" .. tostring(mirror))
        -- Left open: the runner reads the bridge's UI error lines while the window draws.
        local window = CSRSettings.open(0)
        report("csr-window-open", window and window:isVisible() and window.canEdit == true,
            "canEdit=" .. tostring(window and window.canEdit))
    end
end

local function checkTextMeasure()
    local text = getTextManager()
    local small, medium, large = text:MeasureFont(UIFont.Small), text:MeasureFont(UIFont.Medium), text:MeasureFont(UIFont.Large)
    report("text-measure-font", small == 10 and medium == 20 and large == 24,
        "Small=" .. tostring(small) .. " Medium=" .. tostring(medium) .. " Large=" .. tostring(large))
end

Events.OnInitGlobalModData.Add(function(isNew)
    newWorld, done, waited = isNew, false, 0
end)

Events.OnTick.Add(function()
    if done or newWorld == nil then return end
    local player = getPlayer()
    if not player then return end
    waited = waited + 1
    if waited < 90 then return end
    done = true
    for _, check in ipairs({
        {"loot-handlers", function() checkLootHandlers(player) end},
        {"campfire-systems", checkCampfireSystems},
        {"text-measure-font", checkTextMeasure},
        {"csr-settings", checkSettings},
    }) do
        local ok, failure = pcall(check[2])
        if not ok then report(check[1], false, "error: " .. tostring(failure)) end
    end
    print("PZRE-PROBE finished " .. (newWorld and "create" or "reopen"))
end)

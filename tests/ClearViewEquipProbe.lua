-- Opens ClearView's panel on its Gear (equip) tab and checks the pieces the center column draws from:
-- worn items, items in hand, the equipped-entry list and the live 3D avatar. Each check prints
-- "PZRE-PROBE <check> pass|FAIL <detail>". Bridge UI errors print separately as "PZ: RE Lua UI ...".
local ticks, stage = 0, 0

local function report(check, ok, detail)
    print(string.format("PZRE-PROBE %s %s %s", check, ok and "pass" or "FAIL", tostring(detail or "")))
end

local function try(check, fn)
    local ok, result = pcall(fn)
    if not ok then report(check, false, "error: " .. tostring(result)) end
    return ok, result
end

local function checkPlayer(player)
    try("worn-items", function()
        local worn = player:getWornItems()
        local names = {}
        for i = 0, worn:size() - 1 do
            local entry = worn:get(i)
            names[#names + 1] = tostring(entry:getLocation()) .. "=" .. tostring(entry:getItem():getFullType())
        end
        report("worn-items", worn:size() > 0, worn:size() .. " " .. table.concat(names, ","))
    end)
    try("hands", function()
        local primary, secondary = player:getPrimaryHandItem(), player:getSecondaryHandItem()
        report("hands", primary ~= nil, "primary=" .. tostring(primary and primary:getFullType())
            .. " secondary=" .. tostring(secondary and secondary:getFullType()))
    end)
end

local function checkPanel(panel)
    try("equipped-entries", function()
        local entries = panel:buildEquippedEntries()
        local names = {}
        for _, entry in ipairs(entries) do names[#names + 1] = tostring(entry.item and entry.item:getFullType()) end
        report("equipped-entries", #entries > 0, #entries .. " " .. table.concat(names, ","))
    end)
    try("avatar", function()
        panel:createEquipmentAvatar()
        local avatar = panel.equipmentAvatar
        report("avatar", avatar ~= nil and avatar.javaObject ~= nil,
            "avatar=" .. tostring(avatar) .. " java=" .. tostring(avatar and avatar.javaObject)
            .. " character=" .. tostring(avatar and avatar.javaObject and avatar.javaObject.getCharacter
                and avatar.javaObject:getCharacter()))
    end)
    report("panel-state", true, "visible=" .. tostring(panel:isVisible()) .. " body=" .. tostring(panel.isBodyVisible
        and panel:isBodyVisible()) .. " infoMode=" .. tostring(panel.infoMode) .. " stable="
        .. tostring(panel._equipmentAvatarStable))
end

Events.OnTick.Add(function()
    local player = getPlayer()
    if not player or stage >= 2 then return end
    ticks = ticks + 1
    local panel = rawget(_G, "ErgonomicUI") and ErgonomicUI.panel
    if stage == 0 and ticks >= 120 then
        stage = 1
        if not panel then report("panel", false, "ErgonomicUI.panel is nil"); stage = 2; return end
        if not panel:isVisible() then try("open-panel", function() panel:togglePanelManual() end) end
        panel.infoMode = "equip"
        ticks = 0
    elseif stage == 1 and ticks >= 180 then
        stage = 2
        checkPlayer(player)
        checkPanel(panel)
        print("PZRE-PROBE finished")
    end
end)

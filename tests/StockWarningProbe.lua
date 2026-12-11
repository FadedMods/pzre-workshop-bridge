local sentPoint = false
local confirmed = false
local warning = getText("ContextMenu_WEX_Tank_StartupNotice"):gsub("\\n", "\n")

Events.OnTick.Add(function()
    if confirmed or getWorld():getWorld() ~= PriorityProbeWorld then return end
    local ui = UIManager.getUI()
    local current
    for i = 0, ui:size() - 1 do
        local root = ui:get(i)
        local widget = root.table
        if widget and widget.text == warning and root:isVisible() then current = widget break end
    end
    local player = getSpecificPlayer(0)
    if not player then return end
    if not current then
        if player:getModData().TankWaterStartupNoticeVersion == "1.4.2-final-cleanup-1" then
            confirmed = true
            print("Stock warning probe verified Tank Water acknowledgement " .. phase)
        end
    elseif phase == "create" and not sentPoint then
        local button = assert(current.ok.javaObject)
        local x = math.floor(button:getAbsoluteX() + button:getWidth() / 2)
        local y = math.floor(button:getAbsoluteY() + button:getHeight() / 2)
        sentPoint = true
        print("Stock warning button at " .. x .. " " .. y)
    end
end)

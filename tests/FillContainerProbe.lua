-- Probe for OnFillContainer (0.34.127): logs the first fills' arguments, adds an item on the first fill as a
-- loot mod would, and prints the running count every 300 ticks.
local count, added = 0, false

local function size(container)
    local ok, items = pcall(function() return container:getItems() end)
    if ok and items and items.size then return items:size() end
    return "?"
end

Events.OnFillContainer.Add(function(room, kind, container)
    count = count + 1
    if count <= 6 then
        local ctype = container and container.getType and container:getType()
        print("PZRE-PROBE fill #" .. count .. " room=" .. tostring(room) .. " type=" .. tostring(kind) ..
            " container:getType()=" .. tostring(ctype) .. " items=" .. tostring(container and size(container)))
    end
    if not added and container then
        added = true
        local before = size(container)
        local ok, err = pcall(function() return container:AddItem("Base.Axe") end)
        print("PZRE-PROBE add ok=" .. tostring(ok) .. " result=" .. tostring(err) .. " items " .. tostring(before) ..
            " -> " .. tostring(size(container)))
    end
end)

local ticks = 0
Events.OnTick.Add(function()
    ticks = ticks + 1
    if ticks % 300 == 0 then print("PZRE-PROBE fills@" .. ticks .. " " .. count) end
end)

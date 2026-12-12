-- Probe for the stock events the bridge derives from native state (0.34.126): logs each event's first call
-- with its argument types, and the call counts every 300 ticks.
local events = {"OnRenderTick", "OnPostRender", "OnTickEvenPaused", "OnPlayerMove", "OnEquipPrimary",
    "OnEquipSecondary", "OnZombieCreate", "OnWeaponSwing", "OnWeaponSwingHitPoint", "OnWeaponHitCharacter",
    "OnHitZombie", "OnZombieDead", "OnCharacterDeath"}
local counts = {}

local function describe(value)
    local kind = type(value)
    if kind ~= "userdata" and kind ~= "table" then
        return kind == "nil" and "nil" or (kind .. ":" .. tostring(value))
    end
    local class = getmetatable(value)
    local name = type(class) == "string" and class or kind
    if value.getFullType then
        local ok, full = pcall(value.getFullType, value)
        if ok then name = name .. "(" .. tostring(full) .. ")" end
    end
    return name
end

for _, name in ipairs(events) do
    counts[name] = 0
    Events[name].Add(function(...)
        counts[name] = counts[name] + 1
        if counts[name] == 1 then
            local parts = {}
            for i = 1, select("#", ...) do parts[#parts + 1] = describe(select(i, ...)) end
            print("PZRE-PROBE first " .. name .. " (" .. table.concat(parts, ", ") .. ")")
        end
    end)
end

local ticks = 0
Events.OnTick.Add(function()
    ticks = ticks + 1
    if ticks % 300 == 0 then
        local parts = {}
        for _, name in ipairs(events) do parts[#parts + 1] = name .. "=" .. counts[name] end
        print("PZRE-PROBE counts@" .. ticks .. " " .. table.concat(parts, " "))
    end
end)

local profile = ActiveMods.getById("default")
local mods = profile:getMods()
local count = mods:size()
local last = mods:get(count-1)
assert(count >= 2 and profile:isModActive(last))
assert(not ActiveMods.requiresResetLua(profile))
local start = getTimestampMs()
for i=1,20000 do assert(profile:isModActive(last)) end
local middle = getTimestampMs()
for i=1,500 do assert(not ActiveMods.requiresResetLua(profile)) end
print("SCALE-PROBE count=" .. count .. " membership_ms=" .. (middle-start)
    .. " reset_ms=" .. (getTimestampMs()-middle))

-- ModSelector and third-party mods may mutate the returned ArrayList directly.
mods:set(count-1, "Replaced")
assert(ActiveMods.requiresResetLua(profile))
assert(not profile:isModActive(last) and profile:isModActive("Replaced"))
mods:set(count-1, last)
assert(not ActiveMods.requiresResetLua(profile) and profile:isModActive(last))
mods:add(last)
mods:remove(last)
assert(profile:isModActive(last) and not ActiveMods.requiresResetLua(profile))
mods:clear()
assert(not profile:isModActive(last) and ActiveMods.requiresResetLua(profile))
profile:copyFrom(ActiveMods.getById("currentgame"))
assert(profile:isModActive(last) and not ActiveMods.requiresResetLua(profile))
local directory = "media/ui/BridgeIcons/"
assert(getTexture(directory .. "override.png"):getWidth() == 17)
assert(getTexture(directory .. "first.png"):getWidth() == 11)
assert(not getTexture(directory .. "../BridgeIcons/first.png"))
local lookup = getTimestampMs()
for i=1,100 do assert(not getTexture(directory .. "missing" .. i .. ".png")) end
print("SCALE-PROBE 100_texture_misses_ms=" .. (getTimestampMs()-lookup))
print("SCALE-PROBE passed")

-- Disposable diagnostic only. Time nested calls inside the mod's world entry event.
local function watch(module, key)
    local owner = ProjectALife[module]
    local fn = owner and owner[key]
    if type(fn) ~= "function" then return end
    owner[key] = function(...)
        local start = getTimestampMs()
        local function done(...)
            local ms = getTimestampMs() - start
            if ms >= 5 then print("PZRE-ENTRY " .. module .. "." .. key .. " " .. ms) end
            return ...
        end
        return done(fn(...))
    end
end
for module, names in pairs({
    Settings = {"applySavedPresetUpgrade", "runtimeOptions"},
    StartApply = {"onStart"}, RoadGraph = {"buildRoadIndex"},
    Runtime = {"start"}, Catalog = {"load", "loadFromText", "readOwn"},
    CatalogParser = {"parseText"}, RecordCodec = {"decode"},
    RosterBalance = {"apply"}, Factions3 = {"applyCatalog", "applyLooks"},
    Persistence = {"load"}, Registry = {"restore"}, OrphanGuard = {"purgeLoaded"},
    OfflineDirector = {"configure"}, Population = {"configure"},
    ModCompat = {"scan", "refresh", "load"}
}) do
    for _, key in ipairs(names) do watch(module, key) end
end

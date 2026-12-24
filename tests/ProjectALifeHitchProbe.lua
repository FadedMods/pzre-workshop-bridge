-- Record the runtime's own subsystem measurements on a disposable profile.
Events.OnGameStart.Add(function()
    local runtime = ProjectALife.Runtime
    local note = runtime.noteHitch
    runtime.noteHitch = function(name, ms)
        if ms >= 8 then print("PZRE-HITCH " .. tostring(name) .. " " .. tostring(ms)) end
        return note(name, ms)
    end

    -- Only instrument this disposable session. Retain all return values.
    local builder = ProjectALife.OutpostBuilder
    local meta = getmetatable(getWorld():getMetaGrid())
    if type(meta) == "table" and type(meta.getBuildingsIntersecting) == "function" then
        local query = meta.getBuildingsIntersecting
        meta.getBuildingsIntersecting = function(self, x, y, w, h, list)
            local start = getTimestampMs()
            query(self, x, y, w, h, list)
            local ms = getTimestampMs() - start
            if ms >= 2 then print("PZRE-DETAIL getBuildingsIntersecting " .. ms .. " count=" .. list:size()) end
        end
    end
    for _, pair in ipairs({
        {"OutpostTownGuard", "buildings"}, {"OutpostTownGuard", "tick"},
        {"OutpostKeepout", "observePlayer"}, {"OutpostKeepout", "tick"},
        {"OutpostDirector", "tick"}, {"OutpostDirector", "scanAdvance"}, {"OutpostDirector", "siteStep"},
        {"OutpostDirector", "stageBuilding"}, {"OutpostDirector", "stageAt"}, {"OutpostDirector", "stageGround"},
        {"OutpostDirector", "stageKeepout"}, {"OutpostDirector", "stageCheck"}, {"EncounterDirector", "placeStep"},
        {"OutpostDirector", "residentSweep"}, {"OutpostHolderDiag", "boot"}
    }) do
        local owner, name = ProjectALife[pair[1]], pair[2]
        local fn = owner and owner[name]
        if type(fn) == "function" then
            owner[name] = function(...)
                local start = getTimestampMs()
                local function done(...)
                    local ms = getTimestampMs() - start
                    if ms >= 8 then print("PZRE-DETAIL " .. pair[1] .. "." .. name .. " " .. ms) end
                    return ...
                end
                return done(fn(...))
            end
        end
    end
    local original = builder.probeBuilding
    local square = __classmetatables.IsoGridSquare.__index
    local getBuilding = square.getBuilding
    local current
    square.getBuilding = function(...)
        local scan = current
        if not scan then return getBuilding(...) end
        local start = getTimestampMs()
        local result = getBuilding(...)
        scan.ms = scan.ms + (getTimestampMs() - start)
        scan.calls = scan.calls + 1
        return result
    end
    builder.probeBuilding = function(...)
        local previous = current
        local start = getTimestampMs()
        current = {ms=0, calls=0}
        local function done(...)
            local scan = current
            current = previous
            print("PZRE-BUILDING " .. (getTimestampMs() - start) ..
                  " getBuilding=" .. scan.ms .. "/" .. scan.calls)
            return ...
        end
        return done(original(...))
    end
end)

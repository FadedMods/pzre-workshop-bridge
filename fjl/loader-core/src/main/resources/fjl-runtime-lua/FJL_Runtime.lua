-- Loaded only when a mod acquires the optional runtime, or a recording is requested.
local R = FJLRuntimeInternal
local installed = {}
local callbacks = {}
local function tick() R.tick() end
local function reset() R.reset() end
local function clientCommand(module, command, player, args)
    if module == "FJLRuntime" and command == "packet" and type(args) == "table" and type(args.body) == "string" then
        R.receive(player, args.body)
    end
end
local function serverCommand(module, command, args)
    if module == "FJLRuntime" and command == "packet" and type(args) == "table" and type(args.body) == "string" then
        R.receive(nil, args.body)
    end
end
function R.configure(wantsTick, wantsNetwork, eventNames, active)
    local wanted = {}
    if wantsTick then wanted.OnTick = tick end
    if wantsNetwork then
        if isServer() then wanted.OnClientCommand = clientCommand
        elseif isClient() then wanted.OnServerCommand = serverCommand end
    end
    if active then
        wanted.OnMainMenuEnter = function() reset(); R.event("OnMainMenuEnter") end
        wanted.OnDisconnect = function() reset(); R.event("OnDisconnect") end
    end
    for name in string.gmatch(eventNames, "[^\n]+") do
        if not callbacks[name] then
            local eventName = name
            callbacks[name] = function(...) R.event(eventName, ...) end
        end
        if not wanted[name] then wanted[name] = callbacks[name] end
    end
    for name, callback in pairs(installed) do
        if not wanted[name] then Events[name].Remove(callback); installed[name] = nil end
    end
    for name, callback in pairs(wanted) do
        if not installed[name] then
            if not Events[name] then error("FJL event unavailable: " .. name) end
            Events[name].Add(callback); installed[name] = callback
        end
    end
end
function R.send(peer, envelope)
    if isServer() then sendServerCommand(peer, "FJLRuntime", "packet", { body = envelope })
    elseif isClient() then sendClientCommand("FJLRuntime", "packet", { body = envelope })
    else error("FJL channels require a multiplayer session") end
end

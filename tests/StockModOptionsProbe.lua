local options = assert(PZAPI and PZAPI.ModOptions, "stock options unavailable before the first client script")
require "PZAPI/ModOptions"
assert(PZAPI.ModOptions == options, "requiring stock options reset the registry")
assert(type(luautils.split) == "function")

local existing = getFileReader("ModOptions.ini", false)
local reopening = existing ~= nil
if existing then existing:close() end

local core = getCore()
assert(core:getOptionSidebarSize() == 6)
core:setOptionSidebarSize(3)
core:setOptionSidebarSize(7)
assert(core:getOptionSidebarSize() == 3)

assert(isCtrlKeyDown() == (isKeyDown(Keyboard.KEY_LCONTROL) or isKeyDown(Keyboard.KEY_RCONTROL)))
assert(isShiftKeyDown() == (isKeyDown(Keyboard.KEY_LSHIFT) or isKeyDown(Keyboard.KEY_RSHIFT)))
assert(isAltKeyDown() == (isKeyDown(Keyboard.KEY_LMENU) or isKeyDown(Keyboard.KEY_RMENU)))
assert(isMetaKeyDown() == (isKeyDown(Keyboard.KEY_LMETA) or isKeyDown(Keyboard.KEY_RMETA)))

local loaded, toggle, key
local originalLoad = options.load
function options:load()
    assert(toggle and key, "options loaded before the game boot registrations")
    originalLoad(self)
    loaded = true
end

local function register()
    local page = options:create("WorkshopOptionsProbe", "Workshop Options Probe")
    toggle = page:addTickBox("enabled", "Enabled", false)
    key = page:addKeyBind("open", "Open", Keyboard.KEY_F2)
end
Events.OnGameBoot.Add(register)

local function verifyFiles()
    local name = "test/ui/prefs.txt"
    local absent = assert(getFileReader("missing/empty.ini", true))
    assert(absent:readLine() == nil)
    absent:close()
    assert(getFileReader("missing/empty.ini", false) == nil)
    assert(getFileWriter("../profile.tsv", true, false) == nil)
    assert(getFileWriter("D:bad.ini", true, false) == nil)

    local writer = assert(getFileWriter(name, false, false))
    writer:write("first\rsecond\n")
    writer:writeln("")
    writer:close()
    writer = assert(getFileWriter(name, true, true))
    writer:writeln("caf\195\169")
    writer:close()

    local reader = assert(getFileReader(name, false))
    assert(reader:readLine() == "first")
    assert(reader:readLine() == "second")
    assert(reader:readLine() == "")
    assert(reader:readLine() == "caf\195\169")
    assert(reader:readLine() == nil)
    reader:close()
end

local function verifyOptions()
    assert(loaded, "saved options unavailable at world initialization")
    if reopening then
        assert(toggle:getValue() == true and key:getValue() == Keyboard.KEY_F5)
        local report = assert(getFileWriter("round-trip.txt", true, false))
        report:writeln("stock options restored from a previous process")
        report:close()
    else
        assert(toggle:getValue() == false and key:getValue() == Keyboard.KEY_F2)
        toggle:setValue(true)
        key:setValue(Keyboard.KEY_F5)
        options:save()
        verifyFiles()
    end
end
Events.OnInitWorld.Add(verifyOptions)

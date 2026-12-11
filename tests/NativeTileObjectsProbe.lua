local tileVerified
local paneName = "fixtures_windows_wood_27"

local function findSprite(square, name)
    local list = square:getObjects()
    for i = 0, list:size() - 1 do
        local object = list:get(i)
        local sprite = object:getSprite()
        if sprite and sprite:getName() == name then return object end
    end
end

Events.OnInitGlobalModData.Add(function()
    tileVerified = false
end)

Events.OnTick.Add(function()
    if tileVerified then return end
    local cell = getCell()
    local windowSquare = cell and cell:getGridSquare(8494, 11561, 0)
    local tubSquare = cell and cell:getGridSquare(8493, 11554, 0)
    local fixtureSquare = cell and cell:getGridSquare(8492, 11554, 0)
    if not windowSquare or not tubSquare or not fixtureSquare then return end
    tileVerified = true

    local list = windowSquare:getObjects()
    assert(list == windowSquare:getObjects() and not list:isEmpty())
    local names = {}
    for i = 0, list:size() - 1 do
        local object = list:get(i)
        assert(instanceof(object, "IsoObject") and object:getSquare() == windowSquare)
        assert(object:getObjectIndex() == i and list:contains(object))
        names[#names + 1] = assert(object:getSprite():getName())
    end
    local pane = assert(findSprite(windowSquare, paneName))
    assert(pane == list:get(pane:getObjectIndex()))
    assert(pane:getContainer() == nil)
    local sprite = pane:getSprite()
    assert(sprite:hasProperty("WindowLocked") and sprite:getProperty("CustomName") == "Window")
    assert(pane:getProperties() == sprite:getProperties() and pane:getProperties():has("WindowLocked"))
    assert(pane:getX() == 8494 and pane:getY() == 11561 and pane:getZ() == 0)
    assert(not tubSquare:getObjects():contains(pane))

    local chunk = assert(windowSquare:getChunk())
    assert(instanceof(chunk, "IsoChunk"))
    assert(chunk.wx == math.floor(8494 / 8) and chunk.wy == math.floor(11561 / 8))
    assert(chunk == cell:getChunk(chunk.wx, chunk.wy))
    assert(chunk:getGridSquare(8494 % 8, 11561 % 8, 0) == windowSquare)
    assert(chunk:getGridSquare(8, 0, 0) == nil and cell:getChunk(-1, -1) == nil)
    local player = assert(getPlayer())
    assert(math.abs(player:DistToSquared(player:getX() + 3, player:getY() + 4) - 25) < 0.001)
    print("Tile objects probe matched native chunk and player distance")

    if withCSR then
        local bath = require "CSR_BathWater"
        local tub = assert(findSprite(tubSquare, "fixtures_bathroom_01_27"))
        local faucet = assert(findSprite(fixtureSquare, "fixtures_bathroom_01_26"))
        assert(bath.getPair(tub) == faucet and bath.getPair(faucet) == tub)
        assert(bath.getFixture(tub) == faucet)
        if phase == "create" then assert(bath.applyLocal(tub, 37) == 37) end
        assert(bath.getAmount(tub) == 37 and bath.getAmount(faucet) == 37)
        print("Tile objects probe Common Sense found both bathtub pieces and read 37 water")
    end

    local data = pane:getModData()
    if phase == "create" then data.bridgeObjectProbe = paneName end
    assert(data.bridgeObjectProbe == paneName)
    print("Tile objects probe " .. phase .. " sprites " .. table.concat(names, " "))
end)

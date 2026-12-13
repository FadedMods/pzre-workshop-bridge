local checked = false
local pending = {}

local function note(stage, detail)
    if not pending[stage] then
        pending[stage] = true
        print("8e26 grid probe " .. stage .. ": " .. detail)
    end
end

Events.OnTick.Add(function()
    if checked then return end
    local player = getPlayer()
    if not player then
        note("waiting for player", "getPlayer() returned nil")
        return
    end
    if math.floor(player:getX()) ~= 8494 or math.floor(player:getY()) ~= 11560 then
        note("waiting for warp", string.format("player %.2f, %.2f, %.2f", player:getX(), player:getY(), player:getZ()))
        return
    end
    local cell = getCell()
    local livingRoom = cell and cell:getGridSquare(8494, 11560, 0)
    local window = cell and cell:getGridSquare(8494, 11561, 0)
    local lawn = cell and cell:getGridSquare(8496, 11562, 0)
    if not livingRoom or not window or not lawn then
        note("waiting for loaded squares", string.format("cell=%s livingRoom=%s window=%s lawn=%s",
            tostring(cell ~= nil), tostring(livingRoom ~= nil), tostring(window ~= nil), tostring(lawn ~= nil)))
        return
    end

    assert(livingRoom:getX() == 8494 and livingRoom:getY() == 11560 and livingRoom:getZ() == 0)
    assert(livingRoom:isSolidFloor() and livingRoom:TreatAsSolidFloor())
    assert(player:getSquare() == livingRoom)
    assert(not livingRoom:isFree(true) and not livingRoom:isOutside())
    assert(lawn:isFree(false) and not lawn:isWaterSquare() and lawn:isOutside())
    assert(not lawn:isSolid() and not lawn:isSolidTrans() and lawn:getRoomDef() == nil)
    assert(not livingRoom:HasStairs() and livingRoom:getApparentZ(0.5, 0.5) == 0)
    assert(cell:getGridSquare(-1, 11560, 0) == nil and cell:getGridSquare(8494, 11560, 32) == nil)
    local chunk = assert(livingRoom:getChunk())
    assert(chunk.wx == 1061 and chunk.wy == 1445)
    assert(cell:getChunkForGridSquare(8494, 11560, 0) == chunk)
    assert(chunk:getGridSquare(6, 0, 0) == livingRoom)
    assert(chunk:getGridSquare(8, 0, 0) == nil)

    local room = assert(livingRoom:getRoom())
    assert(room:getName() == "livingroom", room:getName())
    assert(lawn:getRoom() == nil)
    local building = assert(livingRoom:getBuilding())
    local definition = assert(building:getDef())
    assert(definition == livingRoom:getBuildingDef())
    assert(definition:getX() == 8492 and definition:getY() == 11549)
    assert(definition:getW() == 9 and definition:getH() == 12)
    assert(definition:getX2() == 8501 and definition:getY2() == 11561)
    assert(definition:getRooms():size() == 5)
    local grid, rooms, buildings = getWorld():getMetaGrid(), ArrayList.new(), ArrayList.new()
    grid:getRoomsIntersecting(8494, 11560, 1, 1, rooms)
    grid:getBuildingsIntersecting(8494, 11560, 1, 1, buildings)
    local roomDef = room:getRoomDef()
    assert(livingRoom:getRoomDef() == roomDef)
    assert(roomDef:getX2() == roomDef:getX() + roomDef:getW())
    assert(roomDef:getY2() == roomDef:getY() + roomDef:getH())
    assert(rooms:contains(roomDef) and buildings:contains(definition))
    assert(roomDef:getZ() == 0 and roomDef:getRects():size() > 0)
    assert(roomDef:getX() <= 8494 and roomDef:getX() + roomDef:getW() > 8494)
    assert(roomDef:getY() <= 11560 and roomDef:getY() + roomDef:getH() > 11560)
    local open = assert(cell:getFreeTile(room))
    assert(open:getRoom() == room and open:getMovingObjects():isEmpty())
    print("PZRE-META room and building queries passed")

    local objects = window:getObjects()
    local pane = nil
    for i = 0, objects:size() - 1 do
        local object = objects:get(i)
        local sprite = object:getSprite()
        if sprite and sprite:getName() == "fixtures_windows_wood_27" then
            pane = object
            assert(sprite == getSprite(sprite:getName()))
            break
        end
    end
    assert(pane and pane:getSquare() == window)
    checked = true
    print("8e26 grid probe passed: native square, floor, chunk, room, building and window sprite")
end)

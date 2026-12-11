local checkedPottery, checkedHouse

local function checkBuilding(square, roomName, x, y, w, h)
    local room = assert(square:getRoom())
    local building = assert(square:getBuilding())
    local def = building:getDef()
    local roomDef = room:getRoomDef()
    assert(room:getName() == roomName, room:getName())
    assert(roomDef:getName() == roomName)
    assert(room == square:getRoom() and building == room:getBuilding())
    assert(def == roomDef:getBuilding() and def == square:getBuildingDef())
    assert(def:getX() == x and def:getY() == y and def:getW() == w and def:getH() == h,
        string.format("unexpected bounds %s,%s %sx%s", def:getX(), def:getY(), def:getW(), def:getH()))

    local rooms = def:getRooms()
    assert(not rooms:isEmpty() and rooms == def:getRooms())
    assert(rooms:get(-1) == nil and rooms:get(rooms:size()) == nil)
    local found = false
    for i = 0, rooms:size() - 1 do
        local other = assert(rooms:get(i))
        assert(other:getBuilding() == def and other:getName():lower() ~= "emptyoutside")
        found = found or other == roomDef
    end
    assert(found)
    return rooms:size()
end

Events.OnTick.Add(function()
    local cell = getCell()
    local pottery = not checkedPottery and cell:getGridSquare(8120, 11628, 0)
    if pottery then
        checkedPottery = true
        local count = checkBuilding(pottery, "potteryworkshop", 8115, 11589, 28, 57)
        print("Room probe matched pottery workshop and building bounds, rooms=" .. count)
    end

    local livingRoom = not checkedHouse and cell:getGridSquare(8494, 11560, 0)
    local lawn = livingRoom and cell:getGridSquare(8496, 11562, 0)
    if lawn then
        checkedHouse = true
        local count = checkBuilding(livingRoom, "livingroom", 8492, 11549, 9, 12)
        assert(count == 5, "Unexpected house room count " .. count)
        assert(lawn:getRoom() == nil and lawn:getBuilding() == nil and lawn:getBuildingDef() == nil)
        print("Room probe matched house and exterior, rooms=" .. count)
    end
end)

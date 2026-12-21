-- Run in a disposable world with tools/LuaSweep.py. Read static map definitions
-- in the same order as the Project A-Life outpost town scan.
local checked = false
Events.OnSave.Add(function()
    if checked then return end
    checked = true
    local grid = getWorld():getMetaGrid()
    for pass=1,2 do
        local start = getTimestampMs()
        local buildings = ArrayList.new()
        grid:getBuildingsIntersecting(7900, 11300, 800, 800, buildings)
        local indexed = getTimestampMs()
        local total, checksum = 0, 0
        for i=0,buildings:size()-1 do
            local def = buildings:get(i)
            local x,y,x2,y2 = def:getX(),def:getY(),def:getX2(),def:getY2()
            assert(x2-x == def:getW() and y2-y == def:getH())
            local rooms = def:getRooms()
            local count = rooms:size()
            assert(rooms:isEmpty() == (count == 0))
            assert(rooms:get(-1) == nil and rooms:get(count) == nil)
            total = total + count
            for j=0,count-1 do
                local room = assert(rooms:get(j))
                local name,z = room:getName(),room:getZ()
                local left,top,right,bottom = room:getX(),room:getY(),room:getX2(),room:getY2()
                assert(left >= x and top >= y and right <= x2 and bottom <= y2)
                assert(string.lower(name) ~= "emptyoutside")
                checksum = checksum + (left + top + right + bottom + z + #name) * (j+1)
            end
        end
        assert(buildings:size() > 0 and total > 0)
        print(string.format("PZRE-TOWN pass=%d buildings=%d rooms=%d checksum=%d index_ms=%d read_ms=%d",
            pass, buildings:size(), total, checksum, indexed-start, getTimestampMs()-indexed))
    end
end)

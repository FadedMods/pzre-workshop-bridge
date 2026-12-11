local verified

Events.OnTick.Add(function()
    if verified then return end
    local player = getPlayer()
    if not player or player:DistToSquared(8120.5, 11627.5) > 1 then return end
    local cell = getCell()
    for y = 11626, 11628 do
        for x = 8119, 8121 do
            local square = cell:getGridSquare(x, y, 0)
            local objects = square and square:getObjects()
            for index = 0, (objects and objects:size() or 0) - 1 do
                local object = objects:get(index)
                local container = object:getContainer()
                if container and not container:isEmpty() then
                    assert(instanceof(container, "ItemContainer") and object:getContainer() == container)
                    local items = container:getItems()
                    local ids = {}
                    for i = 0, items:size() - 1 do
                        local item = items:get(i)
                        assert(item:getContainer() == container)
                        ids[#ids + 1] = item:getID()
                    end
                    assert(container:getCapacity() > 0)
                    print(string.format("Town container probe %s %d %d 0 %d %s", phase, x, y,
                        #ids, table.concat(ids, ",")))
                    verified = true
                end
            end
        end
    end
end)

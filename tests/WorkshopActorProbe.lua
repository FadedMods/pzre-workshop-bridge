-- Disposable single-player worlds. Run at the grid probe's house, then reload it.
-- This exercises a persistent script actor independently of any NPC mod's parking logic.
local tick, actor, restored, start, done, distantChecked = 0, nil, nil, nil, false, false
local function find(id)
    local list = getCell():getZombieList()
    for i = 0, list:size()-1 do
        local z = list:get(i)
        if z:getOnlineID() == id then return z end
    end
end
Events.OnTick.Add(function()
    if done then return end
    local player = getPlayer()
    if not player then return end
    if math.floor(player:getX()) == 8066 and not distantChecked then
        local data = ModData.getOrCreate("PZRE.WorkshopActorProbe")
        if data.id and not getCell():getGridSquare(math.floor(data.x), math.floor(data.y), 0) then
            local distant = assert(find(data.id), "Controlled actor disappeared outside the loaded area")
            local square = assert(distant:getCurrentSquare(), "Controlled actor lost its square")
            assert(square:getX() == math.floor(data.x) and square:getY() == math.floor(data.y))
            assert(square:getMovingObjects():contains(distant) and distant:isUseless())
            distantChecked = true
            print("PZRE-ACTOR retained square and occupancy beyond loaded terrain")
        end
    end
    if math.floor(player:getX()) ~= 8494 then return end
    tick = tick + 1
    if tick < 10 then return end
    local data = ModData.getOrCreate("PZRE.WorkshopActorProbe")
    if not actor then
        if data.id then
            actor = assert(find(data.id), "Persistent actor missing")
            assert(actor:getModData().probe == "saved" and actor:isUseless())
            assert(math.abs(actor:getHealth() - 12.5) < 0.01)
            assert(math.abs(actor:getX() - data.x) < 0.15 and math.abs(actor:getY() - data.y) < 0.15)
            restored = true
        else
            assert(not createZombie(-1, 0, 0, nil, 0, IsoDirections.S))
            local temp = assert(createZombie(8496.5, 11562.5, 0, nil, 0, IsoDirections.N))
            actor = assert(createZombie(8496.5, 11562.5, 0, nil, 0, IsoDirections.E))
            local id = temp:getOnlineID()
            temp:removeFromWorld()
            temp:removeFromSquare()
            assert(not temp:isExistInTheWorld() and not temp:getSquare() and not find(id))
            assert(actor == find(actor:getOnlineID()) and actor:getSquare():getMovingObjects():contains(actor))
            assert(actor:getBuilding() == actor:getSquare():getBuilding())
            local bag = assert(actor:getInventory():AddItem("Base.Bag_Schoolbag"))
            local worn = actor:getWornItems()
            actor:setWornItem("Back", bag)
            assert(worn:size() == 1 and worn:get(0):getItem() == bag and worn:get(0):getLocation() == "Back")
            assert(actor:getClothingItem_Back() == bag and actor:isEquipped(bag))
            assert(actor:getInventory():Remove(bag) and worn:isEmpty() and not actor:isEquipped(bag))
            actor:setUseless(true)
            actor:setHealth(12.5)
            actor:getModData().probe = "saved"
            actor:setTargetAndCurrentDirection(0, 1)
            assert(actor:getForwardDirection():getY() > 0.99)
            local path = actor:getPathFindBehavior2()
            path:pathToLocationF(8496.5, 11564.5, 0)
            assert(not path:getIsCancelled() and path:getTargetY() == 11564.5)
            assert(actor:getVariableBoolean("bPathfind"))
            print("PZRE-ACTOR created and swapped")
        end
        start = tick
    end
    if tick - start < 130 then return end
    assert(actor:isUseless() and actor:isExistInTheWorld() and not actor:getTarget())
    assert(not actor:getVariableBoolean("bAttack") and actor:getSquare():getMovingObjects():contains(actor))
    assert(math.abs(actor:getY() - 11564.5) < 0.15, "Did not reach requested square")
    if restored then
        print("PZRE-ACTOR restored identity, control, health, position and ModData")
    else
        data.id, data.x, data.y = actor:getOnlineID(), actor:getX(), actor:getY()
        print("PZRE-ACTOR moved and held")
    end
    done = true
end)

-- Exercise the local player in a disposable world. A hammer is added to check
-- that native inventory changes invalidate the UI after a clean acknowledgement.
local done = false
local reopening = false
Events.OnInitGlobalModData.Add(function(newGame)
    reopening = not newGame
end)
Events.OnTick.Add(function()
    if done then return end
    local player = getPlayer()
    if not player then return end
    done = true
    if reopening then
        assert(player:hasReadMap(instanceItem("Base.LouisvilleMap1")))
        assert(player:isPrintMediaRead("ProbeStash"))
        assert(not player:hasReadMap(instanceItem("Base.LouisvilleMap2")))
        print("PZRE-PLAYER-QUERIES restored")
        return
    end
    assert(type(player:isGhostMode()) == "boolean", "isGhostMode")
    assert(player:isInvisible() == player:isGhostMode(), "isInvisible")
    local square = player:getSquare()
    assert(player:getBuilding() == (square and square:getBuilding()), "getBuilding")
    assert(player:isZombie() == false and player:isReanimatedForGrappleOnly() == false)
    assert(player:isOnKillDone() == false)
    player:setOnKillDone(true)
    assert(player:isOnKillDone())
    player:setOnKillDone(false)
    assert(math.abs(player:getHealth() - player:getBodyDamage():getHealth()/100) < 0.0001)
    assert(player:isSittingOnFurniture() == false, "isSittingOnFurniture")
    player:setSittingOnFurniture(true)
    assert(player:isSittingOnFurniture())
    player:setSittingOnFurniture(false)
    assert(not player:isSittingOnFurniture())
    player:setInvPageDirty(true)
    assert(player:isInvPageDirty() == true, "isInvPageDirty")
    player:setInvPageDirty(false)
    assert(player:isInvPageDirty() == false)
    local inventory = player:getInventory()
    local hammer = assert(inventory:AddItem("Base.Hammer"))
    assert(player:isInvPageDirty(), "inventory mutation")
    player:setInvPageDirty(false)
    assert(not player:isInvPageDirty())
    assert(not player:isKnownPoison(hammer) and not player:hasReadMap(hammer))
    assert(hammer:getItemHeat()==1 and hammer:getInvHeat()==0)
    hammer:setItemHeat(4)
    assert(hammer:getItemHeat()==3 and hammer:getInvHeat()==-2)
    hammer:setItemHeat(1)
    assert(hammer:getMeltingTime()==0)
    assert(not player:isKnownPoison(nil) and not player:hasReadMap(nil))
    assert(player:isKnownPoison(assert(instanceItem("Base.RatPoison"))), "visible poison")
    local apple = assert(instanceItem("Base.Apple"))
    assert(not player:isKnownPoison(apple))
    apple:setPoisonPower(5)
    apple:setPoisonDetectionLevel(-1)
    assert(not player:isKnownPoison(apple), "hidden poison")
    apple:setPoisonDetectionLevel(10)
    assert(player:isKnownPoison(apple), "detectable poison")
    apple:setPoisonDetectionLevel(-1)
    apple:getModData().addedPoisonBy = player:getFullName()
    assert(player:isKnownPoison(apple), "own poison")
    assert(not player:isKnownPoison(instanceItem("Base.Apple")))
    local berry = assert(instanceItem("Base.BerryGeneric1"))
    if berry:getHerbalistType()=="Berry" and berry:getPoisonPower()>0 then
        assert(player:isKnownPoison(berry)==player:isRecipeActuallyKnown("Herbalist"))
        player:learnRecipe("Herbalist")
        assert(player:isKnownPoison(berry) and player:isKnownPoison(berry:getScriptItem()))
    end
    local map = assert(inventory:AddItem("Base.LouisvilleMap1"))
    local copy = assert(instanceItem("Base.LouisvilleMap1"))
    assert(not player:hasReadMap(map) and map:getMediaId()==copy:getMediaId())
    player:addReadMap(map)
    assert(player:hasReadMap(copy) and not player:hasReadMap(instanceItem("Base.LouisvilleMap2")))
    copy:setStashMap("ProbeStash")
    assert(not player:hasReadMap(copy))
    player:addReadMap(copy)
    assert(player:isPrintMediaRead("ProbeStash"))
    print("PZRE-INVENTORY map="..map:getMapID().." berry="..berry:getPoisonPower())
    print("PZRE-PLAYER-QUERIES passed building=" .. tostring(player:getBuilding() ~= nil))
end)

-- Optional graphical route. Warp into the house and then onto its front lawn.
local indoors, outdoors = false, false
Events.OnTick.Add(function()
    if outdoors then return end
    local p = getPlayer()
    local sq = p and p:getSquare()
    if not sq then return end
    if not indoors and sq:getX() == 8494 and sq:getY() == 11560 then
        local building = assert(p:getBuilding())
        assert(building == sq:getBuilding() and building:getDef():getX() == 8492)
        indoors = true
        print("PZRE-PLAYER-QUERIES inside")
    elseif indoors and sq:getX() == 8496 and sq:getY() == 11562 then
        assert(p:getBuilding() == nil and sq:getBuilding() == nil)
        outdoors = true
        print("PZRE-PLAYER-QUERIES outside")
    end
end)

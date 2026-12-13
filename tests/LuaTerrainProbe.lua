-- Run only with a disposable graphical fixture. Check both orientations
-- against native tile flags without mutating the map.
local done=false
-- Nearby health changes can be caused by scripts without any local attack.
-- Keep the body visible in successive snapshots so the change is observed.
local body,frames,incorrect=nil,0,0
-- In a reopened world the conversation probe can already have a waiting
-- NPC and car. Finish observing this body before it creates a second one.
PZREIdleProbePending=true
local function swing(player,held)
    if body and (not held or not player:isAttacking()) then incorrect=incorrect+1 end
end
Events.OnWeaponSwing.Add(swing)
Events.OnWeaponSwingHitPoint.Add(swing)
Events.OnWeaponHitCharacter.Add(function(_,target)
    if body and target==body then incorrect=incorrect+1 end
end)
Events.OnHitZombie.Add(function(target)
    if body and target==body then incorrect=incorrect+1 end
end)
Events.OnTick.Add(function()
    if not done or frames<0 then return end
    frames=frames+1
    local ok,reason=pcall(function()
        local p=getPlayer()
        assert(not p:isAttacking() and not p:isAttackStarted(),"player not idle")
        if frames==3 then
            body=assert(createZombie(p:getX()-2,p:getY(),0,nil,0,IsoDirections.S))
            body:setUseless(true)
        elseif frames==8 then
            local hp=body:getHealth()
            body:setHealth(hp*0.75)
            assert(body:getHealth()<hp and not body:isDead(),"scripted health change")
        elseif frames==14 then
            assert(incorrect==0,"spurious local events "..incorrect)
            assert(body:isExistInTheWorld(),"observation body disappeared")
        end
    end)
    if not ok or frames==14 then
        if body then body:removeFromWorld() body=nil end
        PZREIdleProbePending=nil
        frames=-1
        print("PZRE-COVERAGE event attribution "..(ok and "ok idle player" or "fail "..tostring(reason)))
    end
end)
local function scan(x,y,z)
    local cell=getCell()
    local tiles,objects,doors,windows,fences,frames=0,0,0,0,0,0
    for i=x-12,x+12 do
        for j=y-12,y+12 do
            local square=cell:getGridSquare(i,j,z)
            if square then
                tiles=tiles+1
                local list=square:getObjects()
                for n=0,list:size()-1 do
                    local obj=list:get(n)
                    local props=obj:getProperties()
                    objects=objects+1
                    if props then
                        for _,axis in ipairs({"N","W"}) do
                            local function neighbor()
                                return assert(cell:getGridSquare(i-(axis=="W" and 1 or 0),
                                    j-(axis=="N" and 1 or 0),z),"unloaded neighbor")
                            end
                            if props:has("door"..axis) then
                                local b=neighbor()
                                assert(obj:isDoor() and square:getDoorTo(b) and b:isDoorTo(square),"door")
                                doors=doors+1
                            end
                            if props:has("window"..axis) then
                                local b=neighbor()
                                assert(obj:isWindow() and square:isWindowTo(b) and b:isWindowTo(square),"window")
                                windows=windows+1
                            end
                            if props:has("Window"..axis) or props:has("windowF"..axis) then
                                local b=neighbor()
                                assert(square:getWindowFrameTo(b) and b:getWindowFrameTo(square),"frame")
                                frames=frames+1
                            end
                            if props:has("Hoppable"..axis) or props:has("TallHoppable"..axis) then
                                local b=neighbor()
                                assert(obj:isHoppable() and square:isHoppableTo(b) and b:isHoppableTo(square),"fence")
                                fences=fences+1
                            end
                        end
                    end
                end
            end
        end
    end
    local stats=string.format("tiles=%d objects=%d doors=%d windows=%d frames=%d fences=%d",
        tiles,objects,doors,windows,frames,fences)
    assert(doors+windows+frames+fences>0,stats)
    return stats
end
Events.OnTick.Add(function()
    if done then return end
    local p=getPlayer()
    local sq=p and p:getSquare()
    if not sq or math.abs(sq:getX()-8150)>4 or math.abs(sq:getY()-11738)>4 then return end
    done=true
    local ok,detail=pcall(scan,sq:getX(),sq:getY(),sq:getZ())
    print("PZRE-COVERAGE terrain "..(ok and "ok " or "fail ")..tostring(detail))
    local saved,phase=pcall(function()
        local recipe,trait="WorkshopProbeRecipe","WorkshopProbeTrait"
        local known,traits=p:getKnownRecipes(),p:getTraits()
        if p:isRecipeActuallyKnown(recipe) then
            assert(p:HasTrait(trait) and known:remove(recipe) and traits:remove(trait))
            assert(not p:isRecipeActuallyKnown(recipe) and not p:HasTrait(trait))
            return "reopen"
        end
        assert(p:learnRecipe(recipe) and traits:add(trait))
        assert(known:contains(recipe) and p:HasTrait(trait))
        return "create"
    end)
    print("PZRE-COVERAGE grants "..(saved and phase.." ok" or "fail "..tostring(phase)))
end)

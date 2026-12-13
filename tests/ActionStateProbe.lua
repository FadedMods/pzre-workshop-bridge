-- Standalone disposable solo run. Keep the player and item handles alive
-- across native updates and check that changing one lock leaves the other intact.
local phase,first,second=0,nil,nil
local function step(p)
    if phase==0 then
        assert(not p:getIgnoreMovement() and not p:isBlockMovement(),"fixture player is busy")
        assert(not pcall(p.setBlockMovement,p,"true") and not pcall(p.setIgnoreMovement,p,1))
        local inv=p:getInventory()
        first=assert(inv:AddItem("Base.Hammer"))
        second=assert(inv:AddItem("Base.Hammer"))
        assert(first:getID()~=second:getID())
        first:setJobType("WorkshopAction")
        first:setJobDelta(0.75)
        first:setIsCraftingConsumed(true)
        p:setIgnoreMovement(true)
        phase=1
    elseif phase==1 then
        assert(p:getIgnoreMovement() and not p:isBlockMovement(),"input lock lost on next tick")
        local item=p:getInventory():getItemWithIDRecursiv(first:getID())
        assert(item==first and item:getJobType()=="WorkshopAction" and item:getJobDelta()==0.75)
        assert(item:getIsCraftingConsumed() and not second:getIsCraftingConsumed())
        assert(second:getJobType()==nil and second:getJobDelta()==0)
        assert(not pcall(first.setJobDelta,first,math.huge))
        assert(first:getJobDelta()==0.75)
        p:setBlockMovement(true)
        assert(p:isBlockMovement() and p:getIgnoreMovement())
        p:setIgnoreMovement(false)
        first:setJobType(nil)
        first:setJobDelta(0)
        first:setIsCraftingConsumed(false)
        phase=2
    elseif phase==2 then
        assert(not p:getIgnoreMovement() and p:isBlockMovement(),"movement lock lost on next tick")
        assert(first:getJobDelta()==0 and first:getJobType()==nil and not first:getIsCraftingConsumed())
        p:setBlockMovement(false)
        phase=3
    elseif phase==3 then
        assert(not p:getIgnoreMovement() and not p:isBlockMovement(),"player remained locked")
        phase=-1
        print("PZRE-COVERAGE action state ok independent locks, live item progress, labels and flags across ticks")
    end
end

Events.OnTick.Add(function()
    local p=getPlayer()
    if phase==-1 or not p then return end
    local ok,err=pcall(step,p)
    if not ok then
        if phase>0 then
            p:setBlockMovement(false)
            p:setIgnoreMovement(false)
        end
        phase=-1
        print("PZRE-COVERAGE action state fail "..tostring(err))
    end
end)

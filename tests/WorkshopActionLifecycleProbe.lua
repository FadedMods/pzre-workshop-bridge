-- A disposable profile with Horse and KalyndraVale. These calls exercise the
-- installed Lua methods and a live player, without requiring a native horse.
require "TimedActions/ISBaseTimedAction"
require "TimedActions/ISTimedActionQueue"

local ran=false
local function check(name,fn)
    local ok,detail=pcall(fn)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(detail))
end

Events.OnTick.Add(function()
    local p=getPlayer()
    if ran or not p then return end
    -- LuaActionProbe may already own the player on this tick. Stopping a
    -- potion resets the stock queue, so start only when it is idle.
    if p:hasTimedActions() or #ISTimedActionQueue.getTimedActionQueue(p).queue>0 then return end
    ran=true
    check("potion cancellation",function()
        local inv=p:getInventory()
        local first=assert(inv:AddItem("Base.Hammer"))
        local second=assert(inv:AddItem("Base.Hammer"))
        assert(first:getID()~=second:getID())
        local action=Kalyndra.PotionAction:new(p,first,false,0.05)
        action:create()
        assert(first:getJobDelta()==0 and not first:getIsCraftingConsumed())
        first:setJobDelta(0.5)
        first:setJobType("Fixture")
        first:setIsCraftingConsumed(true)
        local again=assert(inv:getItemWithIDRecursiv(first:getID()))
        assert(again:getJobDelta()==0.5 and again:getJobType()=="Fixture" and again:getIsCraftingConsumed())
        assert(second:getJobDelta()==0 and second:getJobType()==nil and not second:getIsCraftingConsumed())
        first:setIsCraftingConsumed(false)
        first:setJobType(nil)
        local valid,why=action:isValid()
        assert(not valid and why=="content_changed",tostring(why))
        action:start()
        assert(action._potionCancelled and action.potionResult.reason=="content_changed")
        action:stop()
        action:stop()
        action:perform()
        assert(first:getJobDelta()==0,"job progress survived cancellation")
        assert(not action._potionPerformed and action.request.cancelled,"cancelled request was reused")
        assert(inv:contains(first) and inv:contains(second))
        local removed=Kalyndra.PotionAction:new(p,second,false)
        local id=second:getID()
        inv:Remove(second)
        valid,why=removed:isValid()
        assert(not valid and why=="item_missing",tostring(why))
        assert(inv:getItemWithIDRecursiv(id)==nil and inv:getItemWithIDRecursiv(first:getID())==first)
        assert(not p:hasTimedActions() and #ISTimedActionQueue.getTimedActionQueue(p).queue==0)
        return "changed contents, repeated stop, no consumption and missing item by ID"
    end)
    check("horse unloaded",function()
        local mount=require("HorseMod/TimedActions/MountAction")
        local dismount=require("HorseMod/TimedActions/DismountAction")
        local events=require("HorseMod/definitions/AnimationEvent")
        -- A horse can disappear after an action is built. Drive the two
        -- callbacks without a body and check the mod's event routing separately.
        for _,def in ipairs({mount,dismount}) do
            local task=ISBaseTimedAction.new(def,p)
            task.maxTime=-1
            task:create()
            assert(task:isValid()==false)
            if def==mount then
                assert(task:waitToStart()==false)
            else
                task:update()
            end
            task:animEvent(events.JUMP_END)
            assert(not task.action:isForceComplete())
            task:animEvent(def==mount and events.MOUNTING_COMPLETE or events.DISMOUNTING_COMPLETE)
            assert(task.action:isForceComplete())
        end
        return "missing horse rejected, unrelated event ignored and completion events routed"
    end)
    check("horse jump",function()
        local jump=require("HorseMod/TimedActions/HorseJump")
        local vars=require("HorseMod/definitions/AnimationVariable")
        local events=require("HorseMod/definitions/AnimationEvent")
        local cooldowns,input,flags=0,{},{}
        -- Only the mod's controller is a fixture. Do not replace any player
        -- methods or the action class. There is no rendered jump in this test.
        local controller={
            movement={beginJumpCooldown=function() cooldowns=cooldowns+1 end},
            mount={
                inputManager={getCurrentInput=function() return input end},
                pair={setAnimationVariable=function(_,name,v) flags[name]=v end}
            }
        }
        assert(not p:getVariableBoolean(vars.RIDING_HORSE) and not p:getIgnoreMovement() and not p:isBlockMovement())
        p:setBlockMovement(true)
        assert(p:isBlockMovement() and not p:getIgnoreMovement())
        p:setBlockMovement(false)
        for i=1,2 do
            local task=jump:new(p,nil,controller)
            task:create()
            assert(task:isValid() and task:getDuration()==-1)
            task:start()
            local move=controller.movement
            assert(cooldowns==i and flags[vars.JUMP] and not move.doTurn and move.forcedInput==input)
            assert(p:getIgnoreMovement() and not p:isBlockMovement(),"movement not locked independently")
            if i==1 then
                task:animEvent(events.JUMP_END)
                assert(task.action:isForceComplete() and task:complete())
            else
                task:stop()
            end
            assert(not p:getIgnoreMovement() and flags[vars.JUMP]==false and move.doTurn and move.forcedInput==nil)
        end
        return "fixture controller, player movement lock and release on completion and interruption"
    end)
end)

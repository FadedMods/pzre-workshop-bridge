-- Isolated, windowless test. Use a real player as a live body for the local
-- validation path. A nil actor ID prevents the command from reaching a world.
require "TimedActions/ISBaseTimedAction"
require "TimedActions/ISTimedActionQueue"
require "Logs/ISLogSystem"
require "ProjectALife/Interface/ALifeInjuredMenu"
local ticks,phase,task,queue,sent=0,0,nil,nil,nil
-- The driver is an embedded Lua chunk. Forward through this file so a
-- successful return can be attributed to the installed mod's definition.
-- Instrument these two instances only, leaving the shared class untouched.
local function observe(instance)
    local counts={}
    for _,method in ipairs({"isValid","waitToStart","start","update","perform","stop"}) do
        local original=assert(instance[method])
        instance[method]=function(self,...)
            local result=table.pack(original(self,...))
            counts[method]=(counts[method] or 0)+1
            return table.unpack(result,1,result.n)
        end
    end
    return counts
end
local callbacks
local localCalls=0
local function run(p)
    ticks=ticks+1
    assert(ticks<45,"action did not finish at phase "..phase)
    local menu=ProjectALife.InjuredMenu
    local action=assert(menu.actionClass())
    if phase==0 then
        local invalid=action:new(p,nil,nil,"aid",1)
        assert(not invalid:isValid(),"missing body accepted")
        task=action:new(p,p,nil,"aid",1)
        assert(task:isValid() and task:getDuration()==1)
        callbacks=observe(task)
        sent=menu.metrics.sent
        queue=ISTimedActionQueue.getTimedActionQueue(p)
        assert(#queue.queue==0,"fixture player is busy")
        ISTimedActionQueue.add(task)
        assert(queue:indexOf(task)==1 and task.action and p:getCharacterActions():contains(task.action))
        phase=1
    elseif phase==1 and not p:getCharacterActions():contains(task.action) then
        assert(task.action:isStarted() and task.action:getJobDelta()==1,"action failed before completion")
        assert(queue:indexOf(task)==-1 and #queue.queue==0,"action still queued")
        assert(callbacks.isValid and callbacks.waitToStart and callbacks.start==1 and callbacks.update
               and callbacks.perform==1 and not callbacks.stop,"missing completion callbacks")
        assert(menu.metrics.sent==sent,"invalid actor ID reached command handler")
        task=action:new(p,p,nil,"aid",1)
        callbacks=observe(task)
        ISTimedActionQueue.add(task)
        assert(task.action and task.action:isStarted(),"second action not started")
        p:StopAllActionQueue()
        assert(callbacks.stop==1 and not callbacks.perform and #queue.queue==0 and not p:hasTimedActions(),
               "cancellation left a busy player")
        print("PZRE-COVERAGE alife action ok validation, queue, completion, cancellation and invalid ID rejection")
        phase=2
    elseif phase==2 then
        local localAction=assert(PARQueueActionsAction,"local ProximityAutoRead action was not loaded")
        task=localAction:new(p,function(character,a,b)
            assert(character==p and a=="fixture" and b==42)
            localCalls=localCalls+1
        end,"fixture",42)
        callbacks=observe(task)
        ISTimedActionQueue.add(task)
        phase=3
    elseif phase==3 and #queue.queue==0 and not p:hasTimedActions() then
        assert(callbacks.start==1 and localCalls==1 and callbacks.perform==1 and not callbacks.stop,
            "local queue action did not finish exactly once")
        phase=-1
        print("PZRE-COVERAGE local action ok ProximityAutoRead arguments, completion and cleanup")
    end
end
Events.OnTick.Add(function()
    local player=getPlayer()
    if phase<0 or not player then return end
    local ok,err=pcall(run,player)
    if not ok then
        print("PZRE-COVERAGE "..(phase>=2 and "local" or "alife").." action fail "..tostring(err))
        phase=-1
    end
end)

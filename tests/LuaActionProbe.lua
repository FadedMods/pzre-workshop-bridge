-- Disposable solo test. Exercise the real player and action driver over multiple ticks.
local phase,action,events,ticks=0,nil,{},0
local function log(name)
    events[#events+1]=name
end
local function begin(p,wait)
    events={}
    local task={Type="WorkshopTest",maxTime=2}
    function task:isValid() return true end
    function task:waitToStart()
        if wait then wait=false log("wait") return true end
        return false
    end
    function task:start() log("start") end
    function task:update()
        local delta=action:getJobDelta()
        assert(delta>0 and delta<=1)
        if events[#events]~="update" then log("update") end
    end
    function task:perform() log("perform") end
    function task:complete() log("complete") end
    function task:stop() log("stop") end
    action=LuaTimedActionNew.new(task,p)
    assert(action:getTable()==task and action:getMetaType()==task.Type)
    p:StartAction(action)
    assert(p:getCharacterActions():contains(action),"action was not scheduled")
end
local function expect(s)
    local actual=table.concat(events,",")
    assert(s==actual,"expected "..s.." got "..actual)
end
local function run(p)
    ticks=ticks+1
    assert(ticks<45,"timeout at "..phase.." "..table.concat(events,","))
    if phase==0 then
        assert(not p:hasTimedActions(),"player already busy")
        begin(p,true)
        phase=1
    elseif phase==1 and not p:getCharacterActions():contains(action) then
        expect("wait,start,update,perform,complete")
        assert(action:getJobDelta()==1 and not p:hasTimedActions())
        begin(p,false)
        phase=2
    elseif phase==2 and action:isStarted() then
        p:StopAllActionQueue()
        assert(not p:getCharacterActions():contains(action))
        assert(events[1]=="start" and events[#events]=="stop" and #events<=3)
        begin(p,false)
        phase=3
    elseif phase==3 and action:isStarted() then
        action:forceComplete()
        phase=4
    elseif phase==4 and not p:getCharacterActions():contains(action) then
        assert(events[1]=="start" and events[#events-1]=="perform" and events[#events]=="complete")
        assert(not p:hasTimedActions())
        print("PZRE-COVERAGE actions ok wait, update, completion, cancellation, forced completion and cleanup")
        phase=-1
    end
end
Events.OnTick.Add(function()
    local p=getPlayer()
    if phase<0 or not p then return end
    local ok,err=pcall(run,p)
    if not ok then
        phase=-1
        print("PZRE-COVERAGE actions fail "..tostring(err))
    end
end)

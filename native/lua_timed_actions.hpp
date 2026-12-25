#pragma once

namespace pzre {
inline constexpr char stockLuaTimedActions[] = R"lua(
local playerMethods, actionList, checkPlayer, nativeCount, setCount, canStart, takeClipEvents, handItems = ...
local floor, ceil, min, max = math.floor, math.ceil, math.min, math.max
local current
local driving = false
local retrigger, farming
local Action = { __metatable = "LuaTimedActionNew" }
Action.__index = Action

local function number(value)
    assert(type(value) == "number" and value == value and math.abs(value) < math.huge,
        "expected a finite timed action value")
    return value
end

local function duration(value)
    value = max(-2147483648, min(2147483647, number(value)))
    return value < 0 and ceil(value) or floor(value)
end

local function call(action, name, ...)
    local definition = action.definition
    local callback = definition[name]
    if callback then
        return callback(definition, ...)
    end
end

local function new(definition, character)
    checkPlayer(character)
    assert(type(definition) == "table", "expected a Lua timed action definition")
    return setmetatable({
        definition = definition, character = character, maxTime = duration(definition.maxTime),
        elapsed = -2, previous = -1, beforePrevious = 0, delta = 0,
        useProgressBar = definition.useProgressBar ~= false,
        stopOnWalk = definition.stopOnWalk ~= false, stopOnRun = definition.stopOnRun ~= false,
        stopOnAim = definition.stopOnAim == true, looped = definition.loopedAction == true,
        allowDragging = definition.allowedWhileDraggingCorpses == true,
    }, Action)
end

function Action:getTable() return self.definition end
function Action:getMetaType() return self.definition.Type end
function Action:isStarted() return self.started == true end
function Action:getCurrentTime() return self.elapsed end
function Action:getTime() return self.maxTime end
function Action:setTime(value) self.maxTime = duration(value) end
function Action:getJobDelta() return self.delta end
function Action:forceStop() self.cancelled = true end
function Action:forceComplete() self.forced = true end
function Action:isForceComplete() return self.forced == true end
function Action:setWaitForFinished(value) self.waitForFinish = value end
function Action:setUseProgressBar(value) self.useProgressBar = value end
function Action:setLoopedAction(value) self.looped = value end
function Action:setAllowedWhileDraggingCorpses(value) self.allowDragging = value end
function Action:isAllowedWhileDraggingCorpses() return self.allowDragging end

function Action:setCurrentTime(value)
    value = number(value)
    self.elapsed = value < 0 and 0 or min(value, self.maxTime)
end

function Action:setJobDelta(value)
    self.delta = number(value)
    self.elapsed = self.maxTime * self.delta
end

function Action:resetJobDelta()
    self.elapsed = 0
    self.delta = 0
end

function Action:reset()
    self.elapsed, self.forced, self.cancelled = 0, nil, nil
end

function Action:hasStalled()
    return self:isStarted() and (self.elapsed < 0 or
        (self.previous == self.elapsed and self.beforePrevious == self.elapsed))
end

function Action:finished()
    return not self.waitForFinish and self.maxTime ~= -1 and self.elapsed >= self.maxTime
end

function Action:valid()
    return call(self, "isValid") == true
end

function Action:setAnimVariable(key, value)
    self.character:setVariable(key, value)
    self.animationKeys = self.animationKeys or {}
    self.animationKeys[key] = true
end

function Action:setActionAnim(name)
    self:setAnimVariable("PerformingAction", name)
    self:setAnimVariable("IsPerformingAnAction", true)
end

-- Stock accepts an item and a named model in the same call. Only item
-- handles can be passed to the fork's equipment collector.
local function handModel(value)
    if type(value) == "string" then return nil, value end
    return value, nil
end

function Action:setOverrideHandModelsObject(primary, secondary)
    local p, pm = handModel(primary)
    local s, sm = handModel(secondary)
    if current == self then
        handItems(self.character, p, s)
    end
    self.primaryHandItem, self.secondaryHandItem = p, s
    self.primaryHandMdl, self.secondaryHandMdl = pm, sm
    self.overridesHands, self.overrideHandModels = true, true
end

Action.setOverrideHandModels = Action.setOverrideHandModelsObject

function Action:setOverrideHandModelsString(primary, secondary)
    assert((primary == nil or type(primary) == "string") and (secondary == nil or type(secondary) == "string"),
        "expected hand model names")
    self:setOverrideHandModelsObject(primary, secondary)
end

function Action:getPrimaryHandMdl() return self.primaryHandMdl end
function Action:getSecondaryHandMdl() return self.secondaryHandMdl end
function Action:getPrimaryHandItem() return self.primaryHandItem end
function Action:getSecondaryHandItem() return self.secondaryHandItem end

function Action:stopTimedActionAnim()
    if self.animationKeys then
        for key in pairs(self.animationKeys) do
            self.character:clearVariable(key)
        end
        self.animationKeys = nil
    end
    if self.overridesHands then
        if current == self then
            handItems(self.character)
        end
        self.overridesHands, self.overrideHandModels = false, false
        self.primaryHandItem, self.secondaryHandItem = nil, nil
        self.primaryHandMdl, self.secondaryHandMdl = nil, nil
    end
end

local function setCurrent(action)
    current = action
    setCount(action and 1 or 0, action)
end

local function interrupt(action)
    action:stopTimedActionAnim()
    if action.started then
        call(action, "stop")
    else
        call(action, "interruptWaitToStart")
    end
end

local function start(action)
    if action.overridesHands then
        handItems(action.character, action.primaryHandItem, action.secondaryHandItem)
    end
    action.elapsed = max(action.elapsed, 0)
    call(action, "start")
    action.started = true
end

local function advance(action, elapsed)
    if elapsed > 0 then
        local events = takeClipEvents()
        if action.started and not action.cancelled and events then
            for index = 1, #events, 2 do
                call(action, "animEvent", events[index], events[index + 1])
                if current ~= action or action.cancelled then
                    break
                end
            end
        end
    end
    if current ~= action then
        return
    end
    local valid = action:valid()
    if current ~= action then
        return
    end
    if elapsed == 0 then
        if valid and call(action, "waitToStart") ~= true and current == action then
            start(action)
        end
        return true
    end
    if action == retrigger then
        retrigger = nil
    end
    local character = action.character
    if action.started and ((action.stopOnWalk and character:isPlayerMoving()) or
        (action.stopOnRun and (character:isRunning() or character:isSprinting())) or
        (action.stopOnAim and character:isAiming())) then
        interrupt(action)
        return
    end
    if valid and not action.cancelled then
        if not action.started then
            if call(action, "waitToStart") ~= true and current == action then
                start(action)
            end
        elseif not action.forced and not action:finished() then
            action.beforePrevious, action.previous = action.previous, action.elapsed
            action.elapsed = max(0, action.elapsed + elapsed)
            if action.maxTime ~= -1 then
                action.delta = action.maxTime == 0 and 0 or min(1, action.elapsed / action.maxTime)
            elseif not action.looped then
                if action.elapsed >= 12 and not action.syntheticAnimSent then
                    -- Builds without native animation clip event hooks never emit attachConnect/detachConnect/Equip/Wear,
                    -- which would leave maxTime == -1 hotbar/equip actions permanently jamming ISTimedActionQueue.
                    action.syntheticAnimSent = true
                    for _, ev in ipairs({"attachConnect", "detachConnect", "Equip", "Unequip", "Wear"}) do
                        if current ~= action or action.forced or action.cancelled then break end
                        call(action, "animEvent", ev, nil)
                    end
                elseif action.elapsed >= 24 and current == action and not action.forced and not action.cancelled and not action:finished() then
                    -- Safety valve: never allow a non-looped maxTime == -1 action to jam ISTimedActionQueue forever.
                    action:forceComplete()
                end
            end
            call(action, "update")
        end
    end
    if current ~= action then
        return
    end
    if action.forced or action:finished() then
        action:stopTimedActionAnim()
        call(action, "perform")
        call(action, "complete")
        local keep = current == action and not action.cancelled and
            (action.looped or (not action.forced and not action:finished()))
        action.forced = nil
        return keep
    end
    if not valid or action.cancelled then
        if action.started then
            interrupt(action)
        end
        return
    end
    return true
end

local function drive(action, elapsed)
    driving = true
    local ok, keep = pcall(advance, action, elapsed)
    driving = false
    if current == action and (not ok or not keep) then
        setCurrent(nil)
    end
    if not ok then
        pcall(action.stopTimedActionAnim, action)
        error(keep, 0)
    end
end

function playerMethods:StartAction(action)
    checkPlayer(self)
    assert(getmetatable(action) == "LuaTimedActionNew" and action.character == self,
        "expected a Lua timed action for this character")
    if current == action or self:isDead() then
        return
    end
    local startImmediately = canStart(self) and not driving
    if current then
        current:stopTimedActionAnim()
    end
    setCurrent(action)
    if startImmediately then
        drive(action, 0)
    end
end

function playerMethods:StopAllActionQueue()
    checkPlayer(self)
    local action = current
    if not action then
        return
    end
    if driving then
        action:forceStop()
        return
    end
    driving = true
    local ok, failure = pcall(interrupt, action)
    setCurrent(nil)
    driving = false
    if not ok then
        error(failure, 0)
    end
end

function playerMethods:getTimedActionToRetrigger()
    checkPlayer(self)
    return retrigger
end

function playerMethods:setTimedActionToRetrigger(action)
    checkPlayer(self)
    assert(action == nil or (getmetatable(action) == "LuaTimedActionNew" and action.character == self),
        "expected a timed action for this character")
    retrigger = action
end

function playerMethods:setIsFarming(value)
    checkPlayer(self)
    farming = value == true
end

function playerMethods:isFarming()
    checkPlayer(self)
    return farming == true
end

function actionList:contains(value)
    nativeCount(self)
    return value ~= nil and value == current
end

function actionList:get(index)
    local size = nativeCount(self) + (current and 1 or 0)
    index = math.tointeger(index)
    assert(index and index >= 0 and index < size, "timed action index out of range")
    if index == 0 then
        return current
    end
end

LuaTimedActionNew = { new = new }

return function(elapsed, dead)
    if current then
        if dead then
            playerMethods.StopAllActionQueue(current.character)
        else
            drive(current, elapsed)
        end
    end
end, function(character)
    setCurrent(nil)
    retrigger, farming, driving = nil, nil, false
    local queue = rawget(_G, "ISTimedActionQueue")
    local queues = type(queue) == "table" and rawget(queue, "queues")
    if character and type(queues) == "table" then
        rawset(queues, character, nil)
    end
end
)lua";
}

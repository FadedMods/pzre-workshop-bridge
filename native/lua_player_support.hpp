#pragma once

namespace pzre {
// These stock Lua clients retain the objects across callbacks. Keep mutable
// script data on the player and executable methods out of the save.
inline constexpr char playerSupportApi[] = R"lua(
local player = __classmetatables.IsoPlayer.__index
local modelClips=__modelClips
__modelClips=nil
local viewer
local function openViewer()
    if not viewer then
        viewer={}
        function viewer:fromLua1(command,name)
            assert(self==viewer and command=="getClipNames","unsupported animation viewer command")
            return modelClips(name)
        end
        function viewer:fromLua0(command)
            assert(self==viewer and command=="exit","unsupported animation viewer command")
            viewer=nil
        end
    end
    return viewer
end
AnimationViewerState={checkInstance=openViewer}
getAnimationViewerState=openViewer
ISWorldMenuElements = ISWorldMenuElements or {}
ISInventoryMenuElements = ISInventoryMenuElements or {}
function player:getInventoryWeight() return self:getInventory():getContentsWeight() end
-- Read the native hotbar on each query. Lua clients often retain the collection
-- through equipment changes, so never retain item handles between frames.
local entry = {}
entry.__index = entry
function entry:getLocation() return self.location end
function entry:getItem() return self.item end
local attached = {}
function attached:size() return #getPlayer():__attachedItems() end
function attached:isEmpty() return self:size()==0 end
function attached:get(i)
    local value=getPlayer():__attachedItems()[i+1]
    if value then return setmetatable(value,entry) end
end
function attached:getItemByIndex(i)
    local value=self:get(i)
    return value and value.item
end
function attached:getItem(location) return getPlayer():getAttachedItem(location) end
function attached:getLocation(item)
    for _,value in ipairs(getPlayer():__attachedItems()) do
        if value.item==item then return value.location end
    end
end
function attached:contains(item) return self:getLocation(item)~=nil end
function player:getAttachedItems() return attached end
function player:getTimeSinceLastSmoke() return self:getStats():getTimeSinceLastSmoke() end
function player:setTimeSinceLastSmoke(time) return self:getStats():setTimeSinceLastSmoke(time) end
local descriptor = {}
function descriptor:getProfession()
    local p=getPlayer()
    return p and p:getProfessionId() or nil
end
function descriptor:getCharacterProfession()
    local id=self:getProfession()
    return id and CharacterProfession.get(ResourceLocation.of(id)) or nil
end
function descriptor:isCharacterProfession(profession)
    return profession~=nil and profession==self:getCharacterProfession()
end
function descriptor:getForename() return "Survivor" end
function descriptor:getSurname() return "" end
function descriptor:isFemale() return getPlayer():isFemale() end
function player:getDescriptor() return descriptor end

local fitness = {}
fitness.__index = fitness
function player:getFitness()
    local data = self:getModData()
    if not data._workshopFitness then
        data._workshopFitness = {regularity={}, stiffness={}, repetitions={}}
    end
    if not fitness.instance or fitness.instance.data ~= data._workshopFitness then
        fitness.instance=setmetatable({data=data._workshopFitness}, fitness)
    end
    return fitness.instance
end
function fitness:init()
    self.data.regularity=self.data.regularity or {}
    self.data.stiffness=self.data.stiffness or {}
    self.data.repetitions=self.data.repetitions or {}
end
function fitness:getRegularity(id) return self.data.regularity[id] or 0 end
function fitness:setCurrentExercise(id) self.exercise=id end
function fitness:getCurrentExe() return self.exercise end
function fitness:exerciseRepeat()
    local id=self.exercise
    if not id then return end
    local repetitions=self.data.repetitions
    repetitions[id]=(repetitions[id] or 0)+1
end
function fitness:removeStiffnessValue(part) self.data.stiffness[part]=nil end
function fitness:resetValues()
    self.exercise=nil
    self.data.regularity,self.data.stiffness,self.data.repetitions={},{},{}
end
)lua";
}

#pragma once
namespace pzre {
// B41 string-based collections coexist with B42 registries. Keep script-only
// grants in player ModData, never invent a native trait or recipe bit index.
inline constexpr char legacySkillApi[] = R"lua(
local player=__classmetatables.IsoPlayer.__index
local list={}
list.__index=list
local function collection(p,key,defaults)
    local data=p:getModData()
    if not data[key] then data[key]={} end
    local stock=ArrayList.new()
    for _,id in ipairs(defaults) do
        if not stock:contains(id) then stock:add(id) end
    end
    return setmetatable({stock=stock,extra=data[key]},list)
end
function list:size() return self.stock:size()+#self.extra end
function list:isEmpty() return self:size()==0 end
function list:get(i)
    local n=self.stock:size()
    if i>=0 and i<n then return self.stock:get(i) end
    return self.extra[i-n+1]
end
function list:indexOf(id)
    local i=self.stock:indexOf(id)
    if i>=0 then return i end
    for k,value in ipairs(self.extra) do
        if id==value then return self.stock:size()+k-1 end
    end
    return -1
end
function list:contains(id) return self:indexOf(id)>=0 end
function list:add(id)
    assert(type(id)=="string" and id~="","expected a name")
    if self:contains(id) then return false end
    self.extra[#self.extra+1]=id
    return true
end
function list:remove(id)
    local i=type(id)=="number" and id or self:indexOf(id)
    i=i-self.stock:size()+1
    if i<1 or i>#self.extra then return false end
    table.remove(self.extra,i)
    return true
end

function player:getKnownRecipes()
    local base={}
    for _,names in ipairs(self:__skillRecipes()) do
        for name in names:gmatch("[^;]+") do base[#base+1]=name end
    end
    return collection(self,"_workshopLearnedRecipes",base)
end
function player:learnRecipe(name) return self:getKnownRecipes():add(name) end
function player:isRecipeActuallyKnown(name) return self:getKnownRecipes():contains(name) end

local trait={}
trait.__index=trait
function trait:getType() return self.id end
function trait:getLabel() return self.label end
function trait:getCost() return self.cost end
function trait:getDescription() return self.description end
function trait:isFree() return self.free end
function trait:getMutuallyExclusiveTraits() return self.exclusive end
function trait:getFreeRecipes() return self.recipes end
local byId,registered={},ArrayList.new()
TraitFactory={}
function TraitFactory.addTrait(id,label,cost,description,free,disabledInMP)
    assert(type(id)=="string" and id~="" and type(cost)=="number","invalid trait definition")
    local t=byId[id]
    if not t then
        t=setmetatable({id=id,exclusive=ArrayList.new(),recipes=ArrayList.new()},trait)
        byId[id]=t
        registered:add(t)
    end
    t.label,t.cost,t.description,t.free,t.disabledInMP=label,cost,description,free,disabledInMP
    return t
end
function TraitFactory.getTrait(id)
    if byId[id] then return byId[id] end
    local key=CharacterTrait.get(ResourceLocation.of(id))
    return key and CharacterTraitDefinition.getCharacterTraitDefinition(key)
end
function TraitFactory.getTraits() return registered end
function TraitFactory.setMutualExclusive(a,b)
    local lhs,rhs=TraitFactory.getTrait(a),TraitFactory.getTrait(b)
    if not lhs or not rhs then return end
    local l,r=lhs:getMutuallyExclusiveTraits(),rhs:getMutuallyExclusiveTraits()
    if not l:contains(b) then l:add(b) end
    if not r:contains(a) then r:add(a) end
end
function player:getTraits()
    local base={}
    local current=self:getCharacterTraits():getKnownTraits()
    for i=0,current:size()-1 do base[#base+1]=current:get(i):getName() end
    return collection(self,"_workshopLegacyTraits",base)
end
function player:HasTrait(name)
    if type(name)~="string" then return self:hasTrait(name) end
    local key=CharacterTrait.get(ResourceLocation.of(name))
    if key and self:hasTrait(key) then return true end
    local extra=self:getModData()._workshopLegacyTraits
    if extra then
        for _,id in ipairs(extra) do if id==name then return true end end
    end
    return false
end
)lua";
}

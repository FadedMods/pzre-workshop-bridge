#pragma once
namespace pzre {
// TileZed's registration and query API. The renderer owns overlay drawing.
inline constexpr char tileOverlayApi[] = R"lua(
local readValues=__tilePropertyValues
__tilePropertyValues=nil
local values,seen={},{}
local map={}
function map:get(key)
    if not seen[key] then
        values[key]=readValues(key)
        seen[key]=true
    end
    return values[key]
end
function map:containsKey(key) return self:get(key)~=nil end
function map:put(key,value)
    local old=self:get(key)
    values[key]=value
    return old
end
IsoWorld=IsoWorld or {}
IsoWorld.instance=getWorld()
IsoWorld.PropertyValueMap=map

local function newRegistry(container)
local definitions,underlying={},{}
local overlays={}
function overlays:Reset() definitions,underlying={},{} end
function overlays:hasOverlays(object)
    local sprite=object and object:getSprite()
    return sprite~=nil and definitions[sprite:getName()]~=nil
end
function overlays:getUnderlyingSpriteNames(name) return underlying[name] end
local function index(sprite,group,remove)
    for _,record in ipairs(group) do
        for _,name in ipairs(record.tiles) do
            local list=underlying[name]
            if remove then
                if list then
                    list:remove(sprite)
                    if list:isEmpty() then underlying[name]=nil end
                end
            else
                if not list then list=ArrayList.new() underlying[name]=list end
                if not list:contains(sprite) then list:add(sprite) end
            end
        end
    end
end
function overlays:addOverlays(source)
    local version=source.VERSION or 0
    assert(version==0 or version==1,"unknown container overlay format")
    local pending={}
    for sprite,group in pairs(source) do
        if sprite~="VERSION" then
            local records={}
            for key,data in pairs(group) do
                local room,tiles=key,data
                if version==1 then room,tiles=data.name,data.tiles end
                assert(type(room)=="string" and type(tiles)=="table","invalid container overlay")
                local names={}
                for i=1,container and 2 or #tiles do
                    local name=tiles[i]
                    if type(name)=="string" and name:find("%S") and name:lower()~="none" then
                        names[#names+1]=name
                    end
                end
                records[#records+1]={name=room,tiles=names,chance=data.chance,usage=data.usage}
            end
            pending[sprite]=records
        end
    end
    for sprite,group in pairs(pending) do
        if definitions[sprite] then index(sprite,definitions[sprite],true) end
        definitions[sprite]=group
        index(sprite,group,false)
    end
end
return overlays
end
local containers,tiles=newRegistry(true),newRegistry(false)
function getContainerOverlays() return containers end
function getTileOverlays() return tiles end
)lua";
}

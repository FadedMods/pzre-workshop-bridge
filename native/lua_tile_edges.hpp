#pragma once
namespace pzre {
// Read-only Build 42 object queries. An edge belongs to the tile on its
// south or east side. Inspect only the requested side of a shared tile.
inline constexpr char tileEdgeApi[] = R"lua(
local square=__classmetatables.IsoGridSquare.__index
local object=__classmetatables.IsoObject.__index
local function edge(a,b)
    if not b or a:getZ()~=b:getZ() then return end
    local dx,dy=b:getX()-a:getX(),b:getY()-a:getY()
    if math.abs(dx)+math.abs(dy)~=1 then return end
    return (dx>0 or dy>0) and b or a, dx==0 and "N" or "W"
end
local function find(owner,axis,kind)
    if not owner then return end
    local list=owner:getObjects()
    if not list then return end
    for i=0,list:size()-1 do
        local o=list:get(i)
        local p=o and o:getProperties()
        if p then
            if kind=="door" and p:has("door"..axis) then return o end
            if kind=="frame" and (p:has("Window"..axis) or p:has("windowF"..axis)) then return o end
            if kind=="pane" or kind=="windowThumpable" then
                if p:has("window"..axis) and (kind=="windowThumpable")==p:has("IsThumpable") then return o end
            elseif kind=="fence" or kind=="wall" or kind=="fenceThumpable" then
                local flag=(kind=="wall" and "TallHoppable" or "Hoppable")..axis
                if p:has(flag) and (kind~="fenceThumpable" or p:has("IsThumpable")) then return o end
            end
        end
    end
end
local function between(a,b,kind)
    local owner,axis=edge(a,b)
    return find(owner,axis,kind) or nil
end
function square:getDoorTo(b) return between(self,b,"door") end
function square:getWindowTo(b) return between(self,b,"pane") end
function square:getWindowFrameTo(b) return between(self,b,"frame") end
function square:getWindowThumpableTo(b) return between(self,b,"windowThumpable") end
function square:getHoppableTo(b) return between(self,b,"fence") end
function square:getHoppableThumpableTo(b) return between(self,b,"fenceThumpable") end
function square:getWallHoppableTo(b) return between(self,b,"wall") end
function square:getHoppableWall(north) return find(self,north and "N" or "W","wall") or nil end
function square:isDoorTo(b) return self:getDoorTo(b)~=nil end
function square:isWindowTo(b)
    return (self:getWindowTo(b) or self:getWindowFrameTo(b) or self:getWindowThumpableTo(b))~=nil
end
function square:isHoppableTo(b) return self:getHoppableTo(b)~=nil or self:getWallHoppableTo(b)~=nil end
function square:isSomethingTo(b)
    return b~=nil and (self:isBlockedTo(b) or self:isWindowTo(b) or self:isDoorTo(b) or self:isHoppableTo(b))
end
local function has(o,n,w)
    local p=o:getProperties()
    return p~=nil and (p:has(n) or p:has(w))
end
function object:isWindow() return has(self,"windowN","windowW") end
function object:isDoor() return has(self,"doorN","doorW") end
function object:isHoppable() return has(self,"HoppableN","HoppableW") or has(self,"TallHoppableN","TallHoppableW") end
function object:getNorth()
    local p=self:getProperties()
    return p~=nil and (p:has("windowN") or p:has("doorN") or p:has("WindowN") or p:has("windowFN")
        or p:has("HoppableN") or p:has("TallHoppableN"))
end
object.isNorth=object.getNorth
)lua";
}

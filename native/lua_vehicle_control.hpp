#pragma once
namespace pzre {
// The engine's seat array contains player IDs only. Keep script passengers
// separate, and always give native occupants priority. The owning mod parks
// and rebinds its actors on save/load.
inline constexpr char vehicleControlApi[] = R"lua(
local car = pzreBridgeMetatable("pzre.BaseVehicle").__index
local part = pzreBridgeMetatable("pzre.VehiclePart").__index
local actor = pzreBridgeMetatable("pzre.IsoZombie").__index
local v3 = {__metatable="Vector3f"}
v3.__index = v3
function v3:x() return self[1] end
function v3:y() return self[2] end
function v3:z() return self[3] end
function v3:set(x,y,z)
    if type(x) == "table" then x,y,z = x:x(),x:y(),x:z() end
    self[1],self[2],self[3] = x or 0, y or 0, z or 0
    return self
end
function v3:length() return math.sqrt(self[1]^2 + self[2]^2 + self[3]^2) end
function v3.new(...) return setmetatable({},v3):set(...) end
Vector3f = v3
local place=pzrePlaceVehicle
pzrePlaceVehicle=nil
function addVehicleDebug(script,dir,skin,square)
    if not square or type(script)~="string" then return nil end
    local index=type(dir)=="number" and dir or (dir or IsoDirections.N):ordinal()
    return place(script,square:getX()+0.5,square:getY()+0.5,square:getZ(),(180+index*45)%360,skin or -1)
end
function car:getForwardVector(out)
    local c,s = self:_workshopBasis()
    if c then return (out or v3.new()):set(s,0,c) end
end
function car:getWorldPos(x,y,z,out)
    if type(x)=="table" then x,y,z,out=x:x(),x:y(),x:z(),y end
    local c,s = self:_workshopBasis()
    if c then return (out or v3.new()):set(self:getX()+c*x+s*z, self:getY()-s*x+c*z, self:getZ()+y) end
end
function car:getLocalPos(x,y,z,out)
    if type(x)=="table" then x,y,z,out=x:x(),x:y(),x:z(),y end
    local c,s = self:_workshopBasis()
    if not c then return end
    x,y = x-self:getX(),y-self:getY()
    return (out or v3.new()):set(c*x-s*y,z-self:getZ(),s*x+c*y)
end
-- The physics transform has Y up. World positions returned to Lua have Z up.
local transform={}
transform.__index=transform
function transform.new() return setmetatable({origin=v3.new()},transform) end
function transform:getOrigin() return self.origin end
function transform:setOrigin(o) self.origin:set(o) return self end
Transform=transform
function car:getWorldTransform(out)
    local c,s=self:_workshopBasis()
    if not c then return end
    out=out or transform.new()
    out.origin:set(self:getX(),self:getZ(),self:getY())
    out.yaw=math.atan2(s,c)
    return out
end
function car:setAngles(pitch,yaw,roll)
    if pitch~=0 or roll~=0 then return false end
    return self:_workshopPose(self:getX(),self:getY(),math.rad(yaw))
end
function car:setWorldTransform(pose)
    local p=pose:getOrigin()
    -- The fork keeps the floor, while the transform includes suspension
    -- height in metres (one floor is about 2.45 m).
    if math.abs(p:y()-self:getZ())>1.225 then return false end
    return self:_workshopPose(p:x(),p:z(),pose.yaw)
end
local position = {}
function position:getOffset() return self.offset end
function car:getPassengerPosition(i,which)
    local x,y,z,ox,oy,oz = self:_workshopSeat(i)
    if not x or (which~="inside" and which~="outside") then return nil end
    local offset = which=="inside" and v3.new(x,y,z) or v3.new(ox,oy,oz)
    return setmetatable({offset=offset},{__index=position})
end
function car:getPassengerPositionWorldPos(pos,out)
    local offset=pos:getOffset()
    return self:getWorldPos(offset:x(),offset:y(),offset:z(),out)
end
function car:getPassengerDoor(i)
    local _,_,_,_,_,_,id = self:_workshopSeat(i)
    if id and id~="-" and id~="" then return self:getPartById(id) end
end
function car:areaPositionWorld4PlayerInteract(area)
    local p=self:getWorldPos(area.x,0,area.y)
    if p then return Vector2.new(p:x(),p:y()) end
end
function car:isSeatInstalled(i)
    if i < 0 or i >= self:getMaxPassengers() then return false end
    for k=0,self:getPartCount()-1 do
        local p=self:getPartByIndex(k)
        if p and p:isSeat() and p:getContainerSeatNumber()==i then return not p:isInventoryItemUninstalled() end
    end
    return false
end
local function installed(v,id)
    local p=v:getPartById(id)
    if p and not p:isInventoryItemUninstalled() then return p end
end
function car:getBattery() return self:getPartById("Battery") end
function car:getBatteryCharge()
    local battery=installed(self,"Battery")
    return battery and battery:getContainerContentAmount() or 0
end
function car:isEngineWorking()
    local motor,tank=self:getPartById("Engine"),installed(self,"GasTank")
    return motor~=nil and motor:getCondition()>0 and tank~=nil and tank:getContainerContentAmount()>0
end
function car:repair()
    for i=0,self:getPartCount()-1 do
        local p=self:getPartByIndex(i)
        if p then p:repair() end
    end
end
local access = {}
access.__index=access
function access:isOpen() return self.part:_isOpen() end
function access:setOpen(b) return self.part:_setOpen(b) end
function access:isLocked() return self.part:_isLocked() end
function access:setLocked(b) return self.part:_setLocked(b) end
function access:isDestroyed() return self.part:getCondition()==0 end
function access:getPart() return self.part end
function part:getDoor()
    if self:getId():find("Door") then return setmetatable({part=self}, access) end
end
function part:getWindow()
    if self:getId():find("Window") or self:getId():find("Windshield") then return setmetatable({part=self}, access) end
end
local current, passengers = {}, {}
local nativeOccupant,nativeSeat,nativeDriver = car.getCharacter,car.getSeat,car.isDriver
local function release(npc)
    local r = current[npc]
    if not r then return false end
    local seats = passengers[r.car]
    seats[r.i] = nil
    current[npc] = nil
    if next(seats)==nil then passengers[r.car]=nil end
    return true
end
local function attached(npc)
    local r=current[npc]
    if not r then return end
    if not npc:isAlive() or not npc:isUseless() or r.car:isRemovedFromWorld() then release(npc) return end
    local _,_,_,_,_,_,_,taken=r.car:_workshopSeat(r.i)
    if taken~=false then release(npc) return end
    return r
end
function actor:getVehicle()
    local r=attached(self)
    return r and r.car
end
function actor:setVehicle(v)
    if v==nil then return release(self) end
    return self:getVehicle()==v
end
function car:getCharacter(i)
    local native=nativeOccupant(self,i)
    if native then return native end
    local npc = passengers[self] and passengers[self][i]
    if npc and attached(npc) then return npc end
end
function car:getSeat(person)
    local r=attached(person)
    if r and r.car==self then return r.i end
    return nativeSeat(self,person)
end
function car:getDriver() return self:getCharacter(0) end
function car:isDriver(person)
    return nativeDriver(self,person) or (person~=nil and self:getDriver()==person)
end
function car:isSeatOccupied(i)
    local _,_,_,_,_,_,_,taken=self:_workshopSeat(i)
    return taken~=false or self:getCharacter(i)~=nil
end
local function align(npc,r)
    local p=r.car:getPassengerPositionWorldPos(r.pos)
    if not p then return false end
    npc:setX(p:x())
    npc:setY(p:y())
    npc:setZ(r.car:getZ())
    local c,s=r.car:_workshopBasis()
    npc:setTargetAndCurrentDirection(s,c)
    return true
end
function car:enterRSync(i,npc)
    if not npc or not instanceof(npc,"IsoZombie") or not npc:isAlive() or not npc:isUseless() then return false end
    local old=attached(npc)
    if old then return old.car==self and old.i==i end
    if not self:isSeatInstalled(i) or self:isSeatOccupied(i) then return false end
    local r={car=self,i=i,pos=self:getPassengerPosition(i,"inside")}
    if not r.pos then return false end
    npc:getPathFindBehavior2():cancel()
    if not align(npc,r) then return false end
    current[npc]=r
    passengers[self]=passengers[self] or {}
    passengers[self][i]=npc
    return true
end
function car:clearPassenger(i)
    local npc=passengers[self] and passengers[self][i]
    return npc~=nil and release(npc)
end
function car:setCharacterPosition(npc,i,which)
    if not npc or not instanceof(npc,"IsoZombie") or not npc:isAlive() or not npc:isUseless() then return false end
    local pos=self:getPassengerPosition(i,which)
    if not pos then return false end
    return align(npc,{car=self,i=i,pos=pos})
end
function car:permanentlyRemove()
    if passengers[self] then return false end
    return self:_workshopRemove()
end
function car:exitRSync(npc)
    local r=attached(npc)
    if not r or r.car~=self then return false end
    local p=self:getPassengerPositionWorldPos(self:getPassengerPosition(r.i,"outside"))
    if not p or not release(npc) then return false end
    npc:setX(p:x())
    npc:setY(p:y())
    return true
end
Events.OnTick.Add(function()
    for npc in pairs(current) do
        local r=attached(npc)
        if r then align(npc,r) end
    end
end)
local function clear() current, passengers = {}, {} end
Events.OnInitWorld.Add(clear)
Events.OnGameStart.Add(clear)
)lua";
}

#pragma once

namespace pzre {
inline constexpr char namedOutfitApi[] = R"lua(
-- These templates have no clothing of their own. Their owner builds an
-- ItemVisuals list after spawning. Leave native outfit indices untouched.
local templates, contacts = ...
local methods = __classmetatables.IsoZombie.__index
local player = __classmetatables.IsoPlayer.__index
local nativeID = methods.getPersistentOutfitID
local named = setmetatable({}, {__mode="k"})
local function binding(actor)
    local row = named[actor]
    if row == nil then
        row = actor:hasModData() and actor:getModData()["pzre.outfit"]
        if type(row) ~= "table" or not templates[row.name] or type(row.id) ~= "number" then row = false end
        named[actor] = row
    end
    return row
end
function methods:getPersistentOutfitID()
    local row = binding(self)
    return row and row.id or nativeID(self)
end
function methods:getOutfitName()
    local row = binding(self)
    if row then return row.name end
end
local function allowed(template, female)
    return template and (template.sex == 3 or template.sex == (female and 2 or 1))
end
local function assign(actor, name, template, female)
    -- The lower fifteen bits encode a variant. The next bit is the hat flag.
    -- Use a separate ordinal range below bit 30 (reserved by virtual actors).
    local base = (female and -2147483648 or 0) + template.ordinal * 65536
    local used = {}
    local actors = getCell():getZombieList()
    for i = 0,actors:size()-1 do
        local row = binding(actors:get(i))
        if row then used[row.id] = true end
    end
    local variant = 1 + ZombRand(32767)
    for attempt = 1,32767 do
        local id = base + variant
        if not used[id] then
            local row = {name=name, id=id}
            actor:getModData()["pzre.outfit"] = row
            named[actor] = row
            return true
        end
        variant = variant % 32767 + 1
    end
    return false
end
function methods:dressInPersistentOutfit(name)
    local template, female = templates[name], self:isFemale()
    if self:isAlive() and allowed(template, female) and assign(self, name, template, female) then
        self:getWornItems():clear()
        self:getItemVisuals():clear()
        self:resetModelNextFrame()
    end
end
methods.resetModel = methods.resetModelNextFrame
function addZombiesInOutfit(x,y,z,count,name,chance,crawl,front,fake,down,immune,sitting,health)
    local result = ArrayList.new()
    local template = templates[name]
    if not template or not count or count < 1 or count > 512 or count % 1 ~= 0 then return result end
    if front or fake or down or immune or sitting then return result end
    if health and (health <= 0 or health ~= health or health == math.huge) then return result end
    for i = 1,count do
        local female = ZombRand(100) < (chance or 50)
        if allowed(template, female) then
            local actor = createZombie(math.floor(x)+0.5, math.floor(y)+0.5, z)
            if not actor then break end
            actor:setFemaleEtc(female)
            if health then actor:setHealth(health) end
            if crawl then actor:setCrawler(true) end
            if actor:isFemale() == female and assign(actor, name, template, female) then
                result:add(actor)
            else
                actor:removeFromWorld()
            end
        end
    end
    return result
end
local function direction(self)
    return math.deg(math.atan(self:getForwardDirectionY(), self:getForwardDirectionX()))
end
local function behind(self, other)
    if not other then return false end
    return (self:getX()-other:getX()) * other:getForwardDirectionX() +
           (self:getY()-other:getY()) * other:getForwardDirectionY() < 0
end
methods.getDirectionAngle, player.getDirectionAngle = direction, direction
methods.isBehind, player.isBehind = behind, behind
function methods:setWalkType(value) self:setVariable("WalkType", value) end
function methods:getWalkType() return self:getVariableString("WalkType") end
function methods:isPrimaryEquipped(what)
    local hand = self:getPrimaryHandItem()
    if not hand or not what then return false end
    return hand == what or hand:getFullType() == what or hand:getType() == what
end
-- The fork has no custom XML animation graph. Advance its hit marker and
-- finish flags on the simulation clock. The mod still decides targets,
-- reach, damage and whether an interrupted action can land a hit.
local bumps = {}
local function advanceBumps()
    local dt = getGameTime():getTimeDelta()
    for actor, state in pairs(bumps) do
        if not actor:isExistInTheWorld() or actor:isDead() or actor:getVariableString("BumpType") ~= state.name then
            bumps[actor] = nil
        else
            state.elapsed = state.elapsed + dt
            if state.hit and state.elapsed >= state.hit then
                actor:setVariable("BanditHit", true)
                state.hit = nil
            elseif state.elapsed >= 1 then
                actor:setVariable("BumpAnimFinished", true)
                actor:setVariable("BumpType", "")
                actor:setVariable("BanditHit", false)
                bumps[actor] = nil
            end
        end
    end
    if not next(bumps) then Events.OnTick.Remove(advanceBumps) end
end
function methods:setBumpType(value)
    self:setVariable("BumpType", value or "")
    if not binding(self) then return end
    self:setVariable("BanditHit", false)
    self:setVariable("BumpAnimFinished", false)
    if value and value ~= "" then
        if not next(bumps) then Events.OnTick.Add(advanceBumps) end
        bumps[self] = {name=value, elapsed=0, hit=contacts[value] and contacts[value]/100}
    end
end
function methods:getBumpType() return self:getVariableString("BumpType") end
function player:setBumpType(value) self:setVariable("BumpType", value or "") end
player.getBumpType = methods.getBumpType
player.setHitFromBehind = methods.setHitFromBehind
player.isHitFromBehind = methods.isHitFromBehind
for _, class in ipairs({methods, player}) do
    function class:setBumpFallType(value) self:setVariable("BumpFallType", value or "") end
end
local attackers = setmetatable({}, {__mode="k"})
function methods:setAttackedBy(actor) attackers[self] = actor end
function methods:getAttackedBy() return attackers[self] end
player.setAttackedBy, player.getAttackedBy = methods.setAttackedBy, methods.getAttackedBy
function methods:setInvulnerable(value) self:setVariable("Invulnerable", value) end
function methods:Hit(item, attacker, amount, shove, multiplier)
    if shove or not self:isAlive() or self:getVariableBoolean("Invulnerable") then return 0 end
    local damage = amount * (multiplier or 1)
    if not (damage > 0 and damage < math.huge) then return 0 end
    if attacker and type(attacker) == "userdata" then self:setAttackedBy(attacker) end
    local health = self:getHealth()
    self:setHealth(math.max(0, health-damage))
    return math.min(health, damage)
end
function methods:pathToCharacter(other)
    if other then self:pathToLocationF(other:getX(), other:getY(), math.floor(other:getZ())) end
end
function methods:isFacingObject(other, threshold)
    if not other then return false end
    local x, y = other:getX()-self:getX(), other:getY()-self:getY()
    local distance = math.sqrt(x*x + y*y)
    return x*self:getForwardDirectionX() + y*self:getForwardDirectionY() >= (tonumber(threshold) or 0.8) * distance
end
methods.getDirectionAngleRadians = methods.getLookAngleRadians
function player:isProne() return self:isOnFloor() or self:isKnockedDown() end
function player:getActionStateName()
    if self:isDead() then return "dead" end
    if self:isGettingUp() then return "getup" end
    if self:isProne() then return "onground" end
    if self:isAttacking() then return "attack" end
    if self:isMoving() then return "movement" end
    return "idle"
end

local palette = ArrayList.new()
for _, packed in ipairs({
    0x201a18, 0x34271e, 0x52392a, 0x694937, 0x7c5338, 0x855637, 0x966642, 0xc08b50,
    0xcfad79, 0xe0cb98, 0xc5713c, 0x8b442b, 0xa25633, 0x463832, 0x524e49, 0x706862,
    0x89817a, 0xa4a09a, 0xc9c3b7, 0xdddcd6
}) do
    palette:add(ImmutableColor.new(math.floor(packed / 65536) / 255, math.floor(packed / 256) % 256 / 255, packed % 256 / 255))
end
local descriptor = {}
descriptor.__index = descriptor
function descriptor:getCommonHairColor() return palette end
function descriptor:getVoicePrefix() return self.voice end
function descriptor:setVoicePrefix(prefix) self.voice = prefix end
function descriptor:isFemale() return self.female end
SurvivorType = {Neutral="Neutral", Friendly="Friendly", Aggressive="Aggressive"}
SurvivorFactory = {}
function SurvivorFactory.CreateSurvivor(kind, female)
    return setmetatable({kind=kind, female=female, voice=female and "Female" or "Male"}, descriptor)
end
local descriptors = setmetatable({}, {__mode="k"})
function methods:getDescriptor()
    local desc = descriptors[self]
    if not desc then
        desc = SurvivorFactory.CreateSurvivor(SurvivorType.Neutral, self:isFemale())
        descriptors[self] = desc
    end
    return desc
end
function methods:setNoTeeth(value)
    self:setVariable("NoTeeth", value)
    if value then self:setUseless(true) end
end
-- Match the manager on layouts without a mapped positional sound backend.
local emitter = {}
emitter.__index = emitter
function emitter:playSound(name)
    if not name or name == "" then return 0 end
    local handle = getSoundManager():playUISound(name)
    if handle and handle > 0 then self.playing[handle] = name end
    return handle or 0
end
function emitter:isPlaying(key)
    for handle, name in pairs(self.playing) do
        if not getSoundManager():isPlayingUISound(handle) then self.playing[handle] = nil
        elseif handle == key or name == key then return true end
    end
    return false
end
function emitter:stopSound(key)
    for handle, name in pairs(self.playing) do
        if not key or handle == key or name == key then
            getSoundManager():stopUISound(handle)
            self.playing[handle] = nil
        end
    end
end
emitter.stopSoundByName = emitter.stopSound
function emitter:stopAll() self:stopSound(nil) end
function emitter:setVolume(id, volume) self.volume = volume end
function emitter:setParameterValueByName(id, key, value) self.params[key] = value end
local emitters = setmetatable({}, {__mode="k"})
function methods:getEmitter()
    local sound = emitters[self]
    if not sound then
        sound = setmetatable({playing={}, params={}}, emitter)
        emitters[self] = sound
    end
    return sound
end
function methods:playSound(name) return self:getEmitter():playSound(name) end
if not rawget(player, "getEmitter") then player.getEmitter = methods.getEmitter end
if not rawget(player, "playSound") then player.playSound = methods.playSound end

local view = getWorld()
function view:getFreeEmitter(x,y,z)
    return setmetatable({playing={}, params={}, x=x, y=y, z=z}, emitter)
end
local falls = setmetatable({}, {__mode="k"})
function methods:setBumpFall(value)
    self:setVariable("BumpFall", value)
    falls[self] = value and getTimestampMs()+1000 or nil
end
function methods:isBumpFall()
    if falls[self] and getTimestampMs() >= falls[self] then self:setBumpFall(false) end
    return self:getVariableBoolean("BumpFall")
end
player.setBumpFall, player.isBumpFall = methods.setBumpFall, methods.isBumpFall
-- Use the mod's existing flash sprites and the bridge UI line primitive.
-- The fork rasterizer only supports axis-aligned texture rectangles.
methods.isBanditMuzzleFlashPatch = true
function methods:startMuzzleFlash()
    if BanditMuzzleFlash and BanditMuzzleFlash.Add then
        BanditMuzzleFlash.Add(self:getX(),self:getY(),self:getZ(),self:getDirectionAngle())
    end
end
local renderer = SpriteRenderer.instance
function renderer:renderline(texture,x1,y1,x2,y2,r,g,b,a)
    local list = pzre.drawList
    if not list or #list>=2000 then return end
    list[#list+1] = {k="line",x=x1,y=y1,w=x2-x1,h=y2-y1,r=r,g=g,b=b,a=a}
end
function renderer:renderPoly(texture,x1,y1,x2,y2,x3,y3,x4,y4,r,g,b,a)
    local list = pzre.drawList
    if not texture or not list or #list>=2000 then return end
    local x,y = math.min(x1,x2,x3,x4),math.min(y1,y2,y3,y4)
    list[#list+1] = {k="tex",texture=texture,path=texture:getName(),x=x,y=y,
        w=math.max(x1,x2,x3,x4)-x,h=math.max(y1,y2,y3,y4)-y,r=r,g=g,b=b,a=a}
end
function getRenderer() return renderer end
function player:getBodyPartClothingDefense(index, bite, bullet)
    local part = BloodBodyPartType.FromIndex(index)
    local items, defense = self:getWornItems(), 0
    for i=0,items:size()-1 do
        local item=items:getItemByIndex(i)
        if item and item:getCoveredParts():contains(part) then
            defense = defense + item:getDefForPart(part, bite, bullet)
        end
    end
    return math.min(100,defense)
end
function player:addHole(part, all)
    local items = self:getWornItems()
    for i=items:size()-1,0,-1 do
        local item = items:getItemByIndex(i)
        if item and item:getCoveredParts():contains(part) and item:getCanHaveHoles() then
            local visual = item:getVisual()
            if visual and visual:getHole(part) == 0 then
                visual:setHole(part)
                if not all then return end
            end
        end
    end
end

)lua";
}

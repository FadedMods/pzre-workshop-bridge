#pragma once
namespace pzre {
// Keep Kahlua subclass method patches local to each subclass. Both transient script
// instances and live inventory handles use the same methods and item definitions.
inline constexpr char weaponItemApi[] = R"lua(
local classes = __classmetatables
local live = pzreBridgeMetatable("pzre.InventoryItem")
local detached = pzreBridgeMetatable("pzre.DetachedInventoryItem")
local function subclass(name)
    local holder = rawget(_G, name)
    if type(holder) ~= "table" then holder = {}; rawset(_G, name, holder) end
    if not rawget(holder, "class") then rawset(holder, "class", name) end
    local methods = setmetatable({}, {__index=classes.InventoryItem.__index})
    rawset(classes, holder.class, {__index=methods})
    return methods
end
local weapons, parts = subclass("HandWeapon"), subclass("WeaponPart")
-- Fully qualified Kahlua names must address the same patchable classes.
zombie = zombie or {}
zombie.inventory = zombie.inventory or {}
zombie.inventory.InventoryItem = InventoryItem
zombie.inventory.ItemContainer = ItemContainer
zombie.inventory.types = zombie.inventory.types or {}
zombie.inventory.types.HandWeapon = HandWeapon
zombie.inventory.types.WeaponPart = WeaponPart
local shared = {}
if detached and not rawget(detached, "hasModData") then
    rawset(detached, "hasModData", function(self) return next(self:getModData()) ~= nil end)
end
local function wrap(mt)
    if not mt then return end
    local original = rawget(mt, "__index")
    rawset(mt, "__index", function(self, key)
        local fn = rawget(weapons, key)
        if fn and instanceof(self, "HandWeapon") then return fn end
        fn = rawget(parts, key)
        if fn and instanceof(self, "WeaponPart") then return fn end
        if shared[key] then return shared[key] end
        if type(original) == "table" then return original[key] end
        return original(self, key)
    end)
end
wrap(live)
wrap(detached)
local function read(self, key)
    if self.hasModData and not self:hasModData() then return nil end
    return self:getModData()["pzre.weapon."..key]
end
local function write(self, key, value)
    self:getModData()["pzre.weapon."..key] = value
end
function shared:getAmmoType()
    local id = read(self, "ammo")
    if id == false then return nil end
    if id then return AmmoType.get(ResourceLocation.of(id)) end
    local script = self:getScriptItem()
    if script then return script:getAmmoType() end
end
function shared:setAmmoType(value)
    local item = value and value:getItemKey() or nil
    write(self, "ammo", value and tostring(value) or false)
    write(self, "ammoItem", item)
end
function shared:getMaxAmmo()
    local n = read(self, "max")
    if n then return n end
    local script = self:getScriptItem()
    return script and script:getMaxAmmo() or 0
end
function shared:setMaxAmmo(n) write(self, "max", n) end
function shared:getCurrentAmmoCount() return read(self, "count") or 0 end
function shared:setCurrentAmmoCount(n) write(self, "count", n) end
-- Script values are the defaults, each individual item holds its own changes.
-- These accessors are Lua-facing. Native ballistics still use the fork's definitions.
local scriptMt = pzreBridgeMetatable("pzre.Item")
local field = rawget(scriptMt, "__weaponField")
rawset(scriptMt, "__weaponField", nil)
-- Script-created clothing has no live inventory handle. Use the same baked
-- coverage mask as LuaInventory when a mod inspects an NPC's garments.
if detached then
    function detached:getCoveredParts()
        local wear = field(self:getScriptItem(), "wear") or ""
        local mask, index = 0, 0
        for value in wear:gmatch("[^;]+") do
            index = index + 1
            if index == 8 then mask = tonumber(value) or 0 break end
        end
        local result = ArrayList.new()
        for i=0,17 do
            if mask & (1 << i) ~= 0 then result:add(BloodBodyPartType.FromIndex(i)) end
        end
        return result
    end
end
-- Baked defaults are shared. Keep overrides on the particular instance,
-- without allocating ModData for a read-only query on a live item.
local function itemValue(self,key)
    if self:hasModData() then return self:getModData()[key] end
end
-- Stock inventory rendering compares these values even on tools and maps.
-- Defaults and clamp ranges follow InventoryItem. Lua writes stay per item.
function shared:getItemHeat() return itemValue(self,"pzre.item.heat") or 1 end
function shared:getInvHeat() return 1-self:getItemHeat() end
function shared:setItemHeat(value)
    self:getModData()["pzre.item.heat"]=math.max(0,math.min(3,assert(tonumber(value))))
end
function shared:getMeltingTime() return itemValue(self,"pzre.item.melting") or 0 end
function shared:setMeltingTime(value)
    self:getModData()["pzre.item.melting"]=math.max(0,math.min(100,assert(tonumber(value))))
end
for name,default in pairs({PoisonPower=0,PoisonDetectionLevel=-1}) do
    local key="pzre.item."..name
    local property=name:lower()
    local function get(script) return tonumber(field(script,property)) or default end
    rawset(scriptMt,"get"..name,get)
    shared["get"..name]=function(self) return itemValue(self,key) or get(self:getScriptItem()) end
    shared["set"..name]=function(self,value) self:getModData()[key]=assert(tonumber(value)) end
end
function scriptMt:getHerbalistType() return field(self,"herbalisttype") end
function shared:getHerbalistType() return self:getScriptItem():getHerbalistType() end
function shared:getMapID()
    return itemValue(self,"pzre.item.map") or field(self:getScriptItem(),"map") or self:getType()
end
function shared:setMapID(id) self:getModData()["pzre.item.map"]=id end
function shared:getStashMap() return itemValue(self,"pzre.item.stash") end
function shared:setStashMap(id) self:getModData()["pzre.item.stash"]=id end
function shared:getMediaId() return self:getStashMap() or self:getMapID() end
-- MaxCapacity is a separate script value (e.g. tires), not bag storage.
function shared:getMaxCapacity()
    local script = self:getScriptItem()
    if not script then return -1 end
    local value = field(script, "maxcapacity")
    return (value and tonumber(value)) or script:getCapacity() or -1
end
local methodNames = {CritDmgMultiplier="CriticalDamageMultiplier", RackAfterShot="RackAfterShoot",
                     IsAimedFirearm="AimedFirearm"}
local getterNames = {HaveChamber="haveChamber"}
local function accessors(names, kind)
    for name in names:gmatch("%S+") do
        local key = name:lower()
        local suffix = methodNames[name] or name
        local get = getterNames[name] or ((kind=="bool" and "is" or "get")..suffix)
        local function initial(script)
            local value = field(script, key)
            if kind=="number" then return tonumber(value) or 0 end
            if kind=="bool" then return value=="1" or (value or ""):lower()=="true" end
            return value
        end
        if not rawget(scriptMt, get) then rawset(scriptMt, get, initial) end
        weapons[get] = function(self)
            local current = read(self, key)
            if current ~= nil then return current end
            local script = self:getScriptItem()
            local value = script[get](script)
            if value == nil and kind == "number" then return initial(script) end
            return value
        end
        weapons["set"..suffix] = function(self, value)
            write(self, key, value)
        end
    end
end
accessors([[
AimingPerkCritModifier AimingPerkHitChanceModifier AimingPerkMinAngleModifier AimingPerkRangeModifier
AimingTime CritDmgMultiplier CriticalChance DoorDamage HitChance JamGunChance MaxDamage MaxHitCount
MaxRange MaxSightRange MinDamage MinRange MinSightRange ProjectileCount ProjectileSpread ProjectileWeightCenter
ReloadTime SoundRadius SoundVolume ToHitModifier SwingTime MinAngle KnockdownMod RecoilDelay SplatNumber
ConditionLowerChanceOneIn MaxAngle ClipSize MinRangeRanged BaseSpeed EnduranceMod SoundGain TreeDamage
SpentRoundCount AmmoPerShoot CyclicRateMultiplier ShellFallSoundRadius
]], "number")
accessors([[
PiercingBullets UseEndurance RackAfterShot AngleFalloff RangeFalloff KnockBackOnNoDeath SplatBloodOnNoDeath DamageMakeHole
MultipleHitConditionAffected RoundChambered ContainsClip SpentRoundChambered Jammed TwoHandWeapon
RequiresEquippedBothHands IsAimedFirearm HaveChamber InsertAmmoStartSoundPlay
]], "bool")
accessors([[
WeaponSprite MuzzleFlashModelKey SwingSound ClickSound RackSound ZombieHitSound HitSound EquipSound FireMode WeaponReloadType
InsertAmmoSound EjectAmmoSound BringToBearSound
]], "string")
local zombieHitSound = weapons.getZombieHitSound
function weapons:getZombieHitSound()
    return zombieHitSound(self) or self:getHitSound()
end
-- This property has a different name on Item and HandWeapon. Gunworks
-- dynamically selects the inventory getter when applying a round profile.
weapons.getConditionLowerChance = weapons.getConditionLowerChanceOneIn
function weapons:setConditionLowerChance(value)
    write(self, "conditionlowerchanceonein", (math.modf(value)))
end
)lua"
R"lua(
local reloadTypes = {}
for name in ("NONE BOLT_ACTION BOLT_ACTION_NO_MAG DOUBLE_BARREL_SHOTGUN DOUBLE_BARREL_SHOTGUN_SAWN HANDGUN LEVER_ACTION REVOLVER SHOTGUN"):gmatch("%S+") do
    reloadTypes[name] = (name:lower():gsub("_",""))
end
rawset(_G, "WeaponReloadType", reloadTypes)
function weapons:getFireModePossibilities()
    local list = ArrayList.new()
    local modes = read(self, "firemodes") or field(self:getScriptItem(), "firemodepossibilities")
    for mode in (modes or ""):gmatch("[^/;]+") do list:add(mode) end
    return list
end
-- ModelWeaponPart is a repeated four-field script declaration. Index order
-- is observable by the mod. Mutable copies are scoped to the current item.
local modelParts = setmetatable({}, {__mode="k"})
function weapons:getModelWeaponPart()
    local data = self:getModData()
    if modelParts[data] then return modelParts[data] end
    local list = ArrayList.new()
    for line in (field(self:getScriptItem(),"modelweaponpart") or ""):gmatch("[^;]+") do
        local part,mesh,origin,parent = line:match("^%s*(%S+)%s+(%S+)%s*(%S*)%s*(%S*)")
        if part then
            list:add({partType=part, modelName=mesh, attachmentNameSelf=origin~="" and origin or nil,
                      attachmentParent=parent~="" and parent or nil})
        end
    end
    modelParts[data]=list
    return list
end
function weapons:setModelWeaponPart(list) modelParts[self:getModData()] = list end
function weapons:setFireModePossibilities(list)
    local modes = {}
    if list then
        for i=0,list:size()-1 do modes[#modes+1]=list:get(i) end
    end
    write(self, "firemodes", table.concat(modes, "/"))
end
function weapons:cycleFireMode()
    local list = self:getFireModePossibilities()
    if list:size()==0 then return self:getFireMode() end
    local index = 0
    for i=0,list:size()-1 do
        if list:get(i)==self:getFireMode() then index=(i+1)%list:size(); break end
    end
    self:setFireMode(list:get(index))
    return list:get(index)
end
for _,key in ipairs({"MinSightRange","MaxSightRange"}) do
    parts["get"..key] = weapons["get"..key]
    parts["set"..key] = weapons["set"..key]
end
function weapons:getMagazineType()
    local id = read(self, "mag")
    if id == false then return nil end
    if id then return id end
    return self:getScriptItem():getMagazineType()
end
function weapons:setMagazineType(id) write(self, "mag", id or false) end
function weapons:usesExternalMagazine()
    local magazine = self:getMagazineType()
    return magazine ~= nil and magazine ~= ""
end
function weapons:isRanged() return self:getScriptItem():isRanged() end
function weapons:getAmmoBox() return self:getScriptItem():getAmmoBox() end
function parts:getPartType() return self:getScriptItem():getPartType() end
function parts:getMountOn()
    local list = ArrayList.new()
    for id in (self:getScriptItem():getMountOn() or ""):gmatch("[^;%s]+") do list:add(id) end
    return list
end
-- Never serialize an inventory handle into ModData. Recreate the detached part
-- from its type after reload. No container moves or native stat edits are implied.
local handles = setmetatable({}, {__mode="k"})
local function resolve(row)
    if not row then return nil end
    if handles[row] then return handles[row] end
    local part = instanceItem(row.fullType)
    if not part or not instanceof(part, "WeaponPart") then return nil end
    if row.data then
        local data = part:getModData()
        for k,v in pairs(row.data) do data[k]=v end
        row.data = data
    end
    handles[row] = part
    return part
end
function weapons:getWeaponPart(slot)
    if instanceof(slot, "WeaponPart") then slot=slot:getPartType() end
    local slots = read(self, "parts")
    return slots and resolve(slots[slot]) or nil
end
function weapons:getAllWeaponParts(list)
    list = list or ArrayList.new()
    local slots = read(self, "parts")
    if slots then
        for _,row in pairs(slots) do
            local part = resolve(row)
            if part then list:add(part) end
        end
    end
    return list
end
function weapons:attachWeaponPart(part, other)
    if instanceof(other, "WeaponPart") then part = other end
    if not instanceof(part, "WeaponPart") then return end
    local slot = part:getPartType()
    if not slot then return end
    local slots = read(self, "parts")
    if not slots then slots={}; write(self, "parts", slots) end
    local row = {fullType=part:getFullType(), data=part:getModData()}
    handles[row] = part
    slots[slot] = row
end
function weapons:detachWeaponPart(part, other)
    if instanceof(other, "WeaponPart") then part = other end
    if not instanceof(part, "WeaponPart") then return end
    local slots = read(self, "parts")
    local slot = part:getPartType()
    if slots and slots[slot] and resolve(slots[slot]) == part then
        slots[slot] = nil
        if read(self,"sight")==slot then write(self,"sight",nil) end
        if read(self,"light")==slot then write(self,"light",nil) end
    end
end
function weapons:getActiveSight()
    local slot = read(self,"sight")
    return slot and self:getWeaponPart(slot) or nil
end
function weapons:setActiveSight(part)
    if part and self:getWeaponPart(part) ~= part then return end
    write(self,"sight",part and part:getPartType() or nil)
end
function weapons:getActiveLight()
    local slot = read(self,"light")
    return slot and self:getWeaponPart(slot) or nil
end
function weapons:setActiveLight(part)
    if part and self:getWeaponPart(part) ~= part then return end
    write(self,"light",part and part:getPartType() or nil)
end
for _,methods in ipairs({weapons, parts}) do
    function methods:isActivated() return read(self,"activated")==true end
    function methods:setActivated(active) write(self,"activated",active) end
    function methods:setCanBeActivated(value) write(self,"activatable",value) end
    function methods:canBeActivated() return read(self,"activatable")==true end
    function methods:setTorchCone(value) write(self,"torchcone",value) end
    function methods:isTorchCone() return read(self,"torchcone")==true end
    for _,name in ipairs({"LightStrength", "LightDistance"}) do
        methods["get"..name]=function(self)
            local value=read(self,name)
            if value~=nil then return value end
            local script=self:getScriptItem()
            return script["get"..name](script) or 0
        end
        methods["set"..name]=function(self,value) write(self,name,value) end
    end
end
function weapons:clearAllWeaponParts()
    write(self,"sight",nil)
    write(self,"light",nil)
    write(self,"parts",nil)
end
weapons.detachAllWeaponParts = weapons.clearAllWeaponParts

-- Weapon constructors in B42 call a named Lua initializer. Only invoke it
-- for new objects, never for a container move or an existing save handle.
local function initialize(item)
    if not item or not instanceof(item,"HandWeapon") then return item end
    local path = field(item:getScriptItem(),"oncreate")
    if path and path~="" then
        local fn = _G
        for name in path:gmatch("[^%.]+") do
            if type(fn)~="table" then return item end
            fn = rawget(fn,name)
        end
        if type(fn)=="function" then fn(item) end
    end
    return item
end
local function wrapFactory(owner,key)
    local factory=owner and rawget(owner,key)
    if type(factory)=="function" then
        owner[key]=function(...) return initialize(factory(...)) end
    end
end
wrapFactory(_G,"instanceItem")
wrapFactory(rawget(_G,"InventoryItemFactory"),"CreateItem")
wrapFactory(scriptMt,"InstanceItem")
local container = pzreBridgeMetatable("pzre.ItemContainer")
if container then
    for _,name in ipairs({"AddItem","DoAddItemBlind"}) do
        local add = rawget(container,name)
        if add then
            container[name] = function(self,arg,...)
                local item = add(self,arg,...)
                if type(arg)=="string" then return initialize(item) end
                return item
            end
        end
    end
end
)lua";
} // namespace pzre

#pragma once

namespace pzre {
// A script actor has its own detached inventory. Keep the same InventoryItem
// userdata through inventory, hand and worn-item lookups. The script that owns
// an actor can capture the loadout before parking and reconstruct it on spawn.
inline constexpr char zombieGearApi[] = R"lua(
local methods = pzreBridgeMetatable("pzre.IsoZombie").__index
local player = __classmetatables.IsoPlayer.__index
local square = __classmetatables.IsoGridSquare.__index
LosUtil.TestResults = {Clear="Clear", Blocked="Blocked"}
local function sight(a, b)
    if not a or not b then return false end
    return LosUtil.lineClear(getCell(), a:getX(), a:getY(), a:getZ(),
        b:getX(), b:getY(), b:getZ(), false) == "Clear"
end
methods.CanSee, player.CanSee = sight, sight
function square:isCanSee(index) return sight(getSpecificPlayer(index or 0),self) end
square.isCouldSee = square.isCanSee
function methods:isAlive() return self:isExistInTheWorld() and not self:isDead() end
function player:isAlive() return not self:isDead() end
function methods:getLookAngleRadians() return math.atan2(self:getForwardDirectionY(), self:getForwardDirectionX()) end
function methods:isAttacking() return self:getVariableBoolean("bAttack") end
function methods:setHitTime(t) self:setVariable("HitTime",t) end
function methods:getHitTime() return self:getVariableFloat("HitTime",0) end
function methods:setHitReaction(value) self:setVariable("HitReaction",value or "") end
function methods:getHitReaction() return self:getVariableString("HitReaction") end
function methods:setHitFromBehind(value) self:setVariable("HitFromBehind",value) end
function methods:isHitFromBehind() return self:getVariableBoolean("HitFromBehind") end
local actors = setmetatable({}, {__mode = "k"})
local locations = setmetatable({}, {__mode = "k"})
local detached = pzreBridgeMetatable("pzre.DetachedInventoryItem")
function detached:getContainer() return locations[self] end
local entry = {__metatable = "WornItem"}
entry.__index = entry
function entry:getLocation() return self.slot end
function entry:getItem() return self.item end
local worn = {__metatable = "WornItems"}
worn.__index = worn
function worn:size() return #self end
function worn:isEmpty() return #self == 0 end
function worn:get(i) return self[i+1] end
function worn:getItemByIndex(i) return self[i+1] and self[i+1].item end
function worn:getItem(slot)
    for _, row in ipairs(self) do if row.slot == slot then return row.item end end
end
function worn:getLocation(item)
    for _, row in ipairs(self) do if row.item == item then return row.slot end end
end
function worn:contains(item) return self:getLocation(item) ~= nil end
function worn:remove(item)
    for i, row in ipairs(self) do
        if row.item == item then table.remove(self, i) return true end
    end
    return false
end
function worn:setItem(slot, item)
    if not slot then return end
    if item then self:remove(item) end
    local index = #self + 1
    for i, row in ipairs(self) do
        if row.slot == slot then index = i break end
    end
    if item then self[index] = setmetatable({slot = slot, item = item}, entry)
    elseif self[index] then table.remove(self, index) end
end
function worn:clear()
    for i = #self, 1, -1 do self[i] = nil end
end
local container = {__metatable = "ItemContainer"}
container.__index = container
function container:getParent() return self.owner end
function container:getItems() return self.items end
function container:getType() return "inventory" end
function container:isEmpty() return self.items:isEmpty() end
function container:AddItem(value)
    if type(value) == "string" then value = instanceItem(value) end
    if value and not self.items:contains(value) then
        if locations[value] then locations[value]:Remove(value) end
        self.items:add(value)
        locations[value] = self
    end
    return value
end
container.addItem = container.AddItem
container.DoAddItemBlind = container.AddItem
local function matches(item, value)
    return item == value or type(value) == "string" and
        (item:getFullType() == value or item:getType() == value)
end
function container:FindAndReturn(value)
    for i = 0, self.items:size() - 1 do
        local item = self.items:get(i)
        if matches(item, value) then return item end
    end
end
container.getFirstTypeRecurse = container.FindAndReturn
function container:contains(value) return self:FindAndReturn(value) ~= nil end
function container:Remove(value)
    local item = self:FindAndReturn(value)
    if not item then return false end
    self.items:remove(item)
    locations[item] = nil
    if self.primary == item then self.primary = nil end
    if self.secondary == item then self.secondary = nil end
    self.worn:remove(item)
    return true
end
container.removeItem = container.Remove
function container:haveThisKeyId(id) return pzreFindKey and pzreFindKey(self, id) end
-- A script actor's inventory has no weight limit or item filter. Answer as such rather than leave these to the
-- stock fallback, whose boolean default (false) would refuse every transfer that asks first.
function container:hasRoomFor() return true end
function container:isItemAllowed() return true end
function container:clear()
    for i = 0, self.items:size() - 1 do locations[self.items:get(i)] = nil end
    self.items:clear()
    self.primary, self.secondary = nil, nil
    self.worn:clear()
end
local function inventory(self)
    local state = actors[self]
    if not state then
        state = setmetatable({owner = self, items = ArrayList.new(), worn = setmetatable({}, worn)}, container)
        actors[self] = state
    end
    return state
end
methods.getInventory = inventory
function methods:Kill() self:setHealth(0) end
methods.isOnKillDone = methods.isDead
function methods:getPrimaryHandItem() return inventory(self).primary end
function methods:getSecondaryHandItem() return inventory(self).secondary end
function methods:setPrimaryHandItem(item) inventory(self).primary = item end
function methods:setSecondaryHandItem(item) inventory(self).secondary = item end
function methods:clearWornItems() inventory(self).worn:clear() end
function methods:getWornItems() return inventory(self).worn end
function methods:getWornItem(slot) return inventory(self).worn:getItem(slot) end
function methods:setWornItem(slot, item) inventory(self).worn:setItem(slot, item) end
function methods:getClothingItem_Back()
    for _, row in ipairs(inventory(self).worn) do
        local name = tostring(row.slot):lower()
        if name == "back" or name:match(":back$") then return row.item end
    end
end
methods.onWornItemsChanged = methods.resetModelNextFrame
function methods:getBuilding()
    local square = self:getSquare()
    return square and square:getBuilding()
end
function methods:isProne() return self:isOnFloor() or self:isCrawling() end
function methods:isEquipped(item)
    local state = inventory(self)
    if item == nil then return false end
    if state.primary == item or state.secondary == item then return true end
    return state.worn:contains(item)
end
function methods:faceLocationF(x, y)
    self:setTargetAndCurrentDirection(x - self:getX(), y - self:getY())
end
function methods:faceThisObject(target)
    self:faceLocationF(target:getX(), target:getY())
end
function methods:setForwardDirection(vector, y)
    if y then self:setTargetAndCurrentDirection(vector, y)
    else self:setTargetAndCurrentDirection(vector:getX(), vector:getY()) end
end
)lua";
}

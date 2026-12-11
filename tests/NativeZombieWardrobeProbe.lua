local checked = false

Events.OnZombieUpdate.Add(function(zombie)
    if checked or zombie:isDead() then return end
    local x, y, z = zombie:getX(), zombie:getY(), zombie:getZ()
    if math.abs(x - 8496.5) > 3 or math.abs(y - 11562.5) > 3 or z ~= 0 then return end
    if zombie:getPersistentOutfitID() == 0 then return end

    local human = zombie:getHumanVisual()
    local skin = human:getSkinTexture()
    local items = zombie:getItemVisuals()
    if not skin or items:isEmpty() then return end
    assert(type(skin) == "string" and skin ~= "")
    assert(human:getBodyVisuals():size() >= 0 and type(human:getHairModel()) == "string")
    local garment = items:get(0)
    local itemType = garment:getItemType()
    assert(type(itemType) == "string" and itemType ~= "")
    assert(garment:getClothingItem():isReady())
    assert(type(zombie:isOnFloor()) == "boolean" and type(zombie:isUsingWornItems()) == "boolean")

    items:remove(0)
    zombie:resetModelNextFrame()
    checked = true
    print(string.format("8e26 wardrobe probe: native skin %s, garment %s, and redress request", skin, itemType))
end)

local checked = false

Events.OnTick.Add(function()
    if checked then return end
    local player = getPlayer()
    if not player then return end
    checked = true

    local inventory = assert(player:getInventory())
    local marker = player:getModData()
    local belt, hammer
    local reopened = marker.NativeHotbarProbeHammer ~= nil
    if reopened then
        belt = assert(inventory:getItemFromType("Base.Belt2"))
        hammer = assert(inventory:getItemFromType("Base.Hammer"))
        assert(hammer:getID() == marker.NativeHotbarProbeHammer)
    else
        belt = assert(inventory:AddItem("Base.Belt2"))
        hammer = assert(inventory:AddItem("Base.Hammer"))
    end

    local provided = belt:getAttachmentsProvided()
    assert(provided:size() == 2 and provided:get(0) == "SmallBeltLeft" and provided:get(1) == "SmallBeltRight")
    assert(hammer:getAttachmentType() == "Hammer" and hammer:IsWeapon())
    if not reopened then player:setWornItem("Belt", belt) end
    local worn = player:getWornItems()
    local hasBelt = false
    for i = 0, worn:size() - 1 do
        if worn:getItemByIndex(i) == belt then hasBelt = true end
    end
    assert(hasBelt, "native belt missing from the worn items")

    if reopened then
        assert(player:getAttachedItem("Belt Left") == hammer)
        assert(hammer:getAttachedSlot() > 0 and hammer:getAttachedSlotType() == "SmallBeltLeft")
        assert(hammer:getAttachedToModel() == "Belt Left")
        print("8e26 native hotbar reopened hammer " .. hammer:getID())
        return
    end

    player:setPrimaryHandItem(hammer)
    assert(player:getPrimaryHandItem() == hammer)
    player:setAttachedItem("Belt Left", hammer)
    assert(player:getPrimaryHandItem() == nil and player:getAttachedItem("Belt Left") == hammer)
    assert(hammer:getAttachedSlot() > 0 and hammer:getAttachedSlotType() == "SmallBeltLeft")
    assert(hammer:getAttachedToModel() == "Belt Left")
    assert(not pcall(player.setAttachedItem, player, "Holster Left", hammer))
    assert(player:getAttachedItem("Belt Left") == hammer)

    player:removeAttachedItem(hammer)
    hammer:setAttachedSlot(-1)
    hammer:setAttachedSlotType(nil)
    hammer:setAttachedToModel(nil)
    assert(player:getAttachedItem("Belt Left") == nil and hammer:getAttachedSlot() == -1)
    player:setAttachedItem("Belt Left", hammer)
    hammer:setAttachedSlot(3)
    hammer:setAttachedSlotType("SmallBeltLeft")
    hammer:setAttachedToModel("Belt Left")
    assert(hammer:getAttachedSlot() == 3 and player:getAttachedItem("Belt Left") == hammer)

    marker.NativeHotbarProbeHammer = hammer:getID()
    print("8e26 native hotbar attached, rejected invalid move, and reattached hammer " .. hammer:getID())
end)

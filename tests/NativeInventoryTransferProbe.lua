local checked = false

Events.OnTick.Add(function()
    if checked then return end
    local player = getPlayer()
    local square = player and player:getSquare()
    if not square or not square:isSolidFloor() then return end
    checked = true

    local inventory = assert(player:getInventory())
    assert(inventory:getType() == "inventory" and inventory:getCapacity() > 0)
    local bag = inventory:getItemFromType("Base.Bag_Schoolbag")
    local contents = bag and bag:getInventory()
    local hammer = contents and contents:getItemFromType("Base.Hammer")
    if hammer and hammer:getCondition() == 4 then
        assert(hammer:getContainer() == contents and contents:getContainingItem() == bag)
        print("8e26 inventory probe reopened saved bag and native hammer " .. hammer:getID())
        return
    end

    local initialWeight = inventory:getContentsWeight()
    bag = assert(inventory:AddItem("Base.Bag_Schoolbag"))
    contents = assert(bag:getInventory())
    hammer = assert(inventory:AddItem("Base.Hammer"))
    local identity = hammer:getID()
    assert(contents:getContainingItem() == bag and contents:isEmpty())
    assert(hammer:getFullType() == "Base.Hammer" and hammer:getWeight() > 0)
    assert(inventory:getContentsWeight() > initialWeight)
    assert(hammer:getConditionMax() >= 4)
    hammer:setCondition(4)
    assert(hammer:getCondition() == 4)
    hammer:setFavorite(true)
    assert(hammer:isFavorite())
    hammer:setFavorite(false)
    assert(not hammer:isFavorite())

    local transfer = assert(ISTransferAction)
    assert(transfer:transferItem(player, hammer, inventory, contents) == hammer)
    assert(hammer:getContainer() == contents and contents:getItemFromType("Base.Hammer") == hammer)
    assert(contents:getContentsWeight() == hammer:getWeight() and inventory:getItemFromType("Base.Hammer") ~= hammer)
    assert(contents:AddItem(bag) == nil and bag:getContainer() == inventory)

    local floor = ItemContainer.new("floor")
    assert(transfer:transferItem(player, hammer, contents, floor, square) == hammer)
    local dropped = assert(hammer:getWorldItem())
    assert(dropped:getItem() == hammer and dropped:getSquare() == square)
    assert(square:getWorldObjects():contains(dropped) and contents:isEmpty())
    assert(transfer:transferItem(player, hammer, floor, contents) == hammer)
    assert(hammer:getID() == identity and hammer:getWorldItem() == nil and hammer:getCondition() == 4)
    assert(contents:getItemFromType("Base.Hammer") == hammer and not square:getWorldObjects():contains(dropped))
    print("8e26 inventory probe passed native item creation, bag/floor transfers and unchanged hammer " .. identity)
end)

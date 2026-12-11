local verified

Events.OnGameStart.Add(function()
    verified = false
end)

Events.OnTick.Add(function()
    if verified then return end
    local player = getPlayer()
    if not player then return end
    local inventory = player:getInventory()
    local hammer = inventory:getItemFromType("Hammer")
    local bag = inventory:getItemFromType("Bag_Schoolbag")
    if not hammer or not bag then return end
    verified = true

    local list = ArrayList.new(4)
    assert(instanceof(list, "ArrayList") and instanceof(list, "List") and instanceof(list, "Collection"))
    assert(list:isEmpty() and list:add(hammer) and list:add(nil))
    list:add(1, bag)
    assert(list:size() == 3 and list:get(0) == hammer and list:get(1) == bag and list:get(2) == nil)
    assert(list:indexOf(bag) == 1 and list:contains(nil) and not pcall(list.get, list, 3))
    local cursor = list:iterator()
    assert(cursor:hasNext() and cursor:next() == hammer)
    assert(list:set(1, hammer) == bag and cursor:next() == hammer)
    assert(list:remove(1) == hammer and not pcall(cursor.next, cursor))
    assert(list:remove(nil) and list:size() == 1 and list:toArray()[1] == hammer)
    assert(list:addAll(list) and list:size() == 2)
    list:clear()
    assert(list:isEmpty())

    local source = inventory:getItems()
    local copy = ArrayList.new(source)
    assert(copy:size() == source:size() and copy:contains(hammer) and copy:contains(bag))
    list:add("existing")
    local matched = inventory:getAllEvalRecurse(function(item)
        return instanceof(item, "InventoryContainer")
    end, list)
    assert(matched == list and list:size() == 2 and list:get(0) == "existing" and list:get(1) == bag)
    local hammers = inventory:getAllTypeEval("Base.Hammer", function(item) return item == hammer end)
    assert(hammers:size() == 1 and hammers:get(0) == hammer)
    local saved = ModData.getOrCreate("PZRE.ArrayListProbe")
    if saved.hammer then
        assert(saved.hammer == hammer:getID() and saved.bag == bag:getID())
        print("ArrayList probe reopened native item identities and repeated list queries")
    else
        saved.hammer, saved.bag = hammer:getID(), bag:getID()
        print("ArrayList probe checked ordering, object identity and native inventory queries")
    end
end)

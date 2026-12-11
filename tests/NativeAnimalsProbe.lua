local animal, tested, startedAt
local ranchTested
local key = "WorkshopBridge.AnimalsProbe"
local startX, targetX, tileY = 8066, 8068, 11711
local withChocobo = false
for _, id in ipairs(expectedMods or {}) do
    if id == "ChocoboGo" then withChocobo = true end
end

Events.OnInitGlobalModData.Add(function()
    animal, tested, startedAt, ranchTested = nil, nil, nil, nil
end)

Events.OnTick.Add(function()
    if ranchTested then return end
    local player = getPlayer()
    if not player or player:DistToSquared(8365, 11538.5) > 16 then return end
    local list = getCell():getAnimals()
    local ids = {}
    for i = 0, list:size() - 1 do
        local entry = list:get(i)
        if entry:getX() >= 8357 and entry:getX() < 8373 and entry:getY() >= 11530 and entry:getY() < 11547 then
            assert(AnimalDefinitions.getDef(entry:getAnimalType()) and entry:getBreed():getName() ~= "")
            ids[#ids + 1] = entry:getAnimalID()
        end
    end
    if #ids == 0 then return end
    local saved = ModData.getOrCreate(key)
    local herd = table.concat(ids, ",")
    if phase == "create" then saved.ranch = herd else assert(saved.ranch == herd) end
    ranchTested = true
    print("Animal probe " .. phase .. " native poultry ranch " .. herd)
end)

local function find(list, id)
    for i = 0, list:size() - 1 do
        local entry = list:get(i)
        if entry:getAnimalID() == id then return entry end
    end
end

Events.OnTick.Add(function()
    if tested then return end
    local player = getPlayer()
    if not player or player:DistToSquared(startX + 0.5, tileY + 0.5) > 16 then return end
    local cell = getCell()
    if not cell or not cell:getGridSquare(targetX, tileY, 0) then return end
    local list = cell:getAnimals()
    assert(list == cell:getAnimals())
    local saved = ModData.getOrCreate(key)
    if phase == "create" then
        if not animal then
            require "Definitions/animal/ChickenDefinitions"
            local definition = assert(AnimalDefinitions.getDef("hen"))
            local breed = assert(definition:getBreedByName("rhodeisland"))
            animal = addAnimal(cell, startX, tileY, 0, "hen", breed, false)
            assert(instanceof(animal, "IsoAnimal") and instanceof(animal, "IsoMovingObject"))
            assert(not list:contains(animal) and animal:getSquare() == cell:getGridSquare(startX, tileY, 0))
            animal:setWild(false)
            animal:setCustomName("Bridge hen")
            animal:setHealth(87)
            animal:addToWorld()
            assert(list:contains(animal) and find(list, animal:getAnimalID()) == animal)
            animal:getModData().bridgeAnimal = true
            startedAt = animal:getX()
            saved.startHour = getGameTime():getWorldAgeHours()
            animal:pathToLocation(targetX, tileY, 0)
            print(string.format("Animal probe spawned hen %d at %.2f %.2f", animal:getAnimalID(), startedAt, animal:getY()))

            local removed = IsoAnimal.new(cell, startX, tileY, 0, "hen", "rhodeisland")
            removed:addToWorld()
            local removedId = removed:getAnimalID()
            removeAnimal(removedId)
            assert(not list:contains(removed) and not find(list, removedId))

            if withChocobo then
                local mod = require "ChocoboGo/CG_Animals"
                local species = assert(AnimalDefinitions.getDef("cgchocobohen"))
                local companion = addAnimal(cell, startX, tileY, 0, species:getAnimalType(),
                    assert(species:getBreedByName("golden")))
                companion:setWild(false)
                companion:addToWorld()
                assert(mod.isChocobo(companion))
                saved.companion = companion:getAnimalID()
                print("Animal probe ChocoboGo recognized its own registered animal")
            end
        end
        if animal:isMoving() or math.abs(animal:getX() - targetX - 0.5) > 0.001 then return end
        assert(animal:getX() > startedAt + 1.9 and not animal:isMoving())
        assert(animal:getSquare() == cell:getGridSquare(targetX, tileY, 0))
        saved.id, saved.x, saved.y = animal:getAnimalID(), animal:getX(), animal:getY()
        print(string.format("Animal probe arrived %d at %.2f %.2f", saved.id, saved.x, saved.y))
    else
        if not saved.id then return end
        animal = find(list, saved.id)
        if not animal then return end
        assert(animal:getX() == saved.x and animal:getY() == saved.y)
        assert(animal:getAnimalType() == "hen" and animal:getBreed():getName() == "rhodeisland")
        assert(animal:getCustomName() == "Bridge hen" and animal:getHealth() == 87 and not animal:isWild())
        assert(animal:getModData().bridgeAnimal == true and not animal:isDead())
        if withChocobo then
            local mod = require "ChocoboGo/CG_Animals"
            local companion = assert(find(list, saved.companion))
            assert(mod.isChocobo(companion))
            print("Animal probe ChocoboGo recognized its own registered animal")
        end
        print(string.format("Animal probe restored %d at %.2f %.2f", saved.id, saved.x, saved.y))
    end
    tested = true
end)

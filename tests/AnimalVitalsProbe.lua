local verified
local key = "WorkshopBridge.AnimalsProbe"

Events.OnInitGlobalModData.Add(function() verified = false end)

Events.OnTick.Add(function()
    if verified then return end
    local player = getPlayer()
    local cell = getCell()
    if not player or not cell or player:DistToSquared(8066.5, 11711.5) > 0.75 then return end
    local saved = ModData.getOrCreate(key)
    if not saved.id then return end
    local animals = cell:getAnimals()
    for i = 0, animals:size() - 1 do
        local animal = animals:get(i)
        if animal:getAnimalID() == saved.id then
            local stats = animal:getStats()
            local data = animal:getData()
            assert(stats == animal:getStats() and data == animal:getData())
            assert(animal:isExistInTheWorld() and animal:canBePet())
            assert(getGameTime():getRealworldSecondsSinceLastUpdate() > 0)
            if phase == "create" then
                local elapsed = getGameTime():getWorldAgeHours() - saved.startHour
                if elapsed > 0.00001 then
                    assert(animal:getHunger() > 0 and animal:getThirst() > 0)
                    print("Animal vitals probe needs advanced with the fork clock")
                else
                    assert(animal:getHunger() == 0 and animal:getThirst() == 0)
                    print("Animal vitals probe needs stayed steady during the fixed-clock fixture")
                end
                assert(stats:set(CharacterStat.HUNGER, 0.45))
                assert(stats:remove(CharacterStat.HUNGER, 0.15))
                assert(stats:set(CharacterStat.THIRST, 0.5))
                assert(stats:remove(CharacterStat.THIRST, 0.25))
                data:setWeight(2.75)
                animal:setInvincible(true)
                animal:changeStress(25)
                require "TimedActions/Animals/ISPetAnimal"
                assert(ISPetAnimal.complete({ animal = animal, character = player }))
                saved.acceptance = animal:getAcceptanceLevel(player)
                assert(saved.acceptance >= 2 and animal:getStress() < 25 and not animal:petTimerDone())
            end
            assert(math.abs(animal:getHunger() - 0.3) < 0.001 and math.abs(animal:getThirst() - 0.25) < 0.001)
            assert(data:getWeight() == 2.75 and animal:isInvincible())
            assert(animal:getAcceptanceLevel(player) == saved.acceptance and not animal:petTimerDone())
            verified = true
            print("Animal vitals probe " .. phase .. " matched needs, weight and stock petting state")
            return
        end
    end
end)

-- Run only in a disposable world. Check same-update writes, then time a mix
-- of stock hits and registered traits with no native definition.
local missing = CharacterTrait.register("lookup_probe:missing")
local strong = assert(CharacterTrait.STRONG)
local shape = assert(CharacterTrait.OUT_OF_SHAPE)
local weight = assert(CharacterTrait.VERY_UNDERWEIGHT)
local updates = 0
Events.OnPlayerUpdate.Add(function(player)
    local traits = player:getCharacterTraits()
    if updates == 0 then
        assert(CharacterTraitDefinition.getCharacterTraitDefinition(shape):getCost() == -6)
        assert(CharacterTraitDefinition.getCharacterTraitDefinition(weight))
        assert(not CharacterTraitDefinition.getCharacterTraitDefinition(missing))
        assert(not traits:get(missing))
        traits:add(missing)
        assert(not player:hasTrait(missing))
        assert(not player:hasTrait(strong), "use a fresh default player")
        traits:add(strong)
        assert(player:hasTrait(strong) and traits:get(strong))
        assert(traits:getKnownTraits():contains(strong))
    end
    for i = 1, 32 do
        assert(player:hasTrait(strong))
        assert(not traits:get(missing))
        assert(player:hasTrait(shape) == traits:get(shape))
    end
    updates = updates + 1
    if updates == 2 then print("PZRE-TRAITS passed 128 lookups per update") end
end)

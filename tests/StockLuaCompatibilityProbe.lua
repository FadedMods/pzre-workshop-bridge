local base = { validate = function(self) return self.value end, falseValue = false }
local derived = setmetatable({ __index = function(_, key) return "index:" .. key end }, base)
local object = setmetatable({ value = 37 }, derived)
assert(object:validate() == 37 and rawget(object, "validate") == base.validate)
assert(object.falseValue == false and object.unknown == "index:unknown")
assert(rawget(object, "unknown") == nil and rawget(object, "__index") == derived.__index)
object.falseValue = true
assert(object.falseValue == true)
print("Stock Lua probe matched Kahlua metatable lookup")

assert(Metabolics.valueOf("Fitness") == Metabolics.Fitness)
assert(Metabolics.Fitness:getMet() == 6 and Metabolics.FitnessHeavy:getMet() == 9)
assert(Metabolics.Fitness:getWm2() == 348 and Metabolics.Fitness:getBtuHr() == 2136)
assert(Metabolics.Fitness ~= Metabolics.HeavyWork)
local activityValues = Metabolics.values()
assert(#activityValues == 24 and activityValues[Metabolics.Fitness:ordinal() + 1] == Metabolics.Fitness)
activityValues[1] = nil
assert(Metabolics.values()[1] == Metabolics.Sleeping)

for _, id in ipairs(expectedMods or {}) do
    if id == "FadedsClearViewUI" then
        Events.OnGameStart.Add(function()
            local builder = require "Notloc/EasyOptions/EasyOptionsBuilder"
            local definition = builder.defineCheckbox("bridgeMetatableProbe", false, "IGUI_WorkshopBridge")
            assert(definition:validate(nil) == true)
            print("Stock Lua probe validated a FadedsClearViewUI option with its original Lua builder")
        end)
        break
    end
end

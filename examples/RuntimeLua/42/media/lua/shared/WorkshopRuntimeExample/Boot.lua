local settings = require "WorkshopRuntimeExample/Settings"

Events.OnGameBoot.Add(function()
    local hammer = assert(getScriptManager():FindItem("Base.Hammer"))
    local before = hammer:getActualWeight()
    hammer:setActualWeight(before * settings.weightMultiplier)
    print(string.format("RuntimeLua example: %.2f -> %.2f", before, hammer:getActualWeight()))
end)

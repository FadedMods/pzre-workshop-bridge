#include "lua.h"
#include "lauxlib.h"
#include <stdexcept>

namespace pzre {
void exposeStockValues(lua_State* l, const char* language)
{
    // Value types used without a native world or UI object.
    static constexpr char code[] = R"lua(
function table.newarray(...)
    local count = select("#", ...)
    local source = select(1, ...)
    if count == 1 and type(source) == "table" then
        local result = {}
        for i = 1, rawlen(source) do result[i] = rawget(source, i) end
        return result
    end
    return {...}
end
function table.isempty(value) return next(value) == nil end

do
    local selected = ...
    local available = {}
    local function locale(code, name)
        local value = {}
        function value:name() return code end
        function value:text() return name end
        function value:base() return nil end
        function value:isAzerty() return false end
        value.toString = value.name
        available[code] = setmetatable(value, {__tostring=value.name})
    end
    locale("EN", "English")
    locale("RU", "Russian")
    locale("PL", "Polski")
    locale("CN", "Chinese (Simplified)")
    locale("DE", "Deutsch")
    locale("ES", "Español (España)")
    Translator = {}
    function Translator.getLanguage() return available[selected] or available.EN end
    function Translator.getDefaultLanguage() return available.EN end
    function Translator.getAvailableLanguage()
        local list = ArrayList.new()
        for _, id in ipairs({"EN","RU","PL","CN","DE","ES"}) do list:add(available[id]) end
        return list
    end
    function Translator.getRecipeName(id) return getTextOrNull("Recipe_" .. id) or id end
    function Translator.getMoveableDisplayName(id) return getTextOrNull("Moveable_" .. id) or id end
    function Translator.getText(...) return getText(...) end
    function Translator.getTextOrNull(...) return getTextOrNull(...) end
end
function table.wipe(value)
    for key in next, value do rawset(value, key, nil) end
end
function table.pairs(value)
    local key
    return function()
        local entry
        key, entry = next(value, key)
        return key, entry
    end
end
table.ipairs = ipairs

local function clampRange(value, lower, upper)
    if value < lower then return lower end
    if value > upper then return upper end
    return value
end
local function lerp(first, last, amount) return first + (last - first) * amount end
PZMath = {
    clamp = clampRange,
    clampFloat = clampRange,
    clamp_01 = function(value) return clampRange(value, 0, 1) end,
    lerp = lerp,
    radToDeg = math.deg,
}

local vec = {}
vec.__index = vec
Vector2 = {}
function Vector2.new(x, y)
    if type(x) == "table" then x, y = x.x, x.y end
    return setmetatable({x = x or 0, y = y or 0}, vec)
end
function vec:getX() return self.x end
function vec:getY() return self.y end
function vec:getDirection() return math.atan(self.y, self.x) end
function vec:setX(x) self.x = x end
function vec:setY(y) self.y = y end
function vec:set(x, y)
    if type(x) == "table" then x, y = x.x, x.y end
    self.x, self.y = x, y
    return self
end
function vec:getLength() return math.sqrt(self.x * self.x + self.y * self.y) end
function vec:normalize()
    local length = self:getLength()
    if length > 0 then self.x, self.y = self.x / length, self.y / length end
    return length
end
function vec:dot(x, y)
    if type(x) == "table" then x, y = x.x, x.y end
    return self.x * x + self.y * y
end
function vec:add(other)
    return self:set(self.x + other.x, self.y + other.y)
end

local directions = {}
local direction = {}
direction.__index = direction
direction.__tostring = function(self) return self.label end
IsoDirections = {}
local labels = {"N", "NW", "W", "SW", "S", "SE", "E", "NE"}
local xs = {0, -1, -1, -1, 0, 1, 1, 1}
local ys = {-1, -1, 0, 1, 1, 1, 0, -1}
for index, label in ipairs(labels) do
    local value = setmetatable({index = index - 1, label = label, x = xs[index], y = ys[index]}, direction)
    directions[index], IsoDirections[label] = value, value
end
function IsoDirections.fromIndex(index) return directions[(index & 7) + 1] end
function IsoDirections.fromString(name)
    local value = IsoDirections[name:match("^%s*(.-)%s*$"):upper()]
    if getmetatable(value) ~= direction then error("Unknown IsoDirections value " .. name, 2) end
    return value
end
local function angle(x, y)
    if type(x) == "table" then x, y = x.x, x.y end
    if y ~= nil then return math.atan(y, x) end
    if x >= -math.pi and x <= math.pi then return x end
    return (x + math.pi) % (2 * math.pi) - math.pi
end
function IsoDirections.fromAngle(x, y)
    return IsoDirections.fromIndex(6 - math.floor(8.5 + 4 / math.pi * angle(x, y)))
end
function IsoDirections.cardinalFromAngle(x, y)
    return IsoDirections.fromIndex(2 * (3 - math.floor(4.5 + 2 / math.pi * angle(x, y))))
end
function IsoDirections.getRandom() return directions[math.random(8)] end
function direction:ordinal() return self.index end
function direction:name() return self.label end
function direction:dx() return self.x end
function direction:dy() return self.y end
function direction:isCardinal() return self.x == 0 or self.y == 0 end
function direction:isDiagonal() return self.x ~= 0 and self.y ~= 0 end
function direction:RotLeft(times) return IsoDirections.fromIndex(self.index + (times or 1)) end
function direction:RotRight(times) return IsoDirections.fromIndex(self.index - (times or 1)) end
function direction:Rot180() return IsoDirections.fromIndex(self.index + 4) end
function direction:toAngle() return self.index * math.pi / 4 end
function direction:toAngleDegrees() return self.index * 45 end
function direction:ToVector(result)
    result = result or Vector2.new()
    local scale = self:isDiagonal() and math.sqrt(0.5) or 1
    return result:set(self.x * scale, self.y * scale)
end
function direction:addToVector(addTo, result)
    return result:set(addTo.x + self.x, addTo.y + self.y)
end

-- zombie.characters.BodyDamage.Metabolics from the stock Build 42 class.
Metabolics = {}
function Metabolics.MetToWm2(met) return 58 * met end
function Metabolics.MetToW(met) return Metabolics.MetToWm2(met) * 1.8 end
function Metabolics.MetToBtuHr(met) return 356 * met end
local activity = {}
activity.__index = activity
activity.__tostring = function(self) return self.label end
function activity:name() return self.label end
function activity:ordinal() return self.index end
function activity:getMet() return self.met end
function activity:getWm2() return Metabolics.MetToWm2(self.met) end
function activity:getW() return Metabolics.MetToW(self.met) end
function activity:getBtuHr() return Metabolics.MetToBtuHr(self.met) end
local activityValues = {}
for index, definition in ipairs({
    {"Sleeping", 0.8}, {"SeatedResting", 1}, {"StandingAtRest", 1.1}, {"SedentaryActivity", 1.2},
    {"Default", 1.5}, {"DrivingCar", 1.4}, {"LightDomestic", 1.6}, {"HeavyDomestic", 2},
    {"DefaultExercise", 3}, {"UsingTools", 2.5}, {"LightWork", 3.2}, {"MediumWork", 3.9},
    {"DiggingSpade", 5.5}, {"HeavyWork", 6}, {"ForestryAxe", 8}, {"Walking2kmh", 1.9},
    {"Walking5kmh", 3.1}, {"Running10kmh", 6.9}, {"Running15kmh", 9.5}, {"JumpFence", 4},
    {"ClimbRope", 8}, {"Fitness", 6}, {"FitnessHeavy", 9}, {"MAX", 10.3},
}) do
    local label, met = definition[1], definition[2]
    local value = setmetatable({label = label, index = index - 1, met = met}, activity)
    Metabolics[label], activityValues[index] = value, value
end
function Metabolics.values() return table.newarray(activityValues) end
function Metabolics.valueOf(name)
    local value = Metabolics[name]
    if getmetatable(value) ~= activity then error("Unknown Metabolics value " .. tostring(name), 2) end
    return value
end

local colorInfo = {}
colorInfo.__index = colorInfo
ColorInfo = {}
function ColorInfo.new(r, g, b, a)
    return setmetatable({r = r or 1, g = g or 1, b = b or 1, a = a or 1}, colorInfo)
end
function colorInfo:set(r, g, b, a)
    if type(r) == "table" then r, g, b, a = r.r, r.g, r.b, r.a end
    self.r, self.g, self.b, self.a = r, g, b, a
    return self
end
function colorInfo:setRGB(r, g, b) return self:set(r, g or r, b or r, self.a) end
function colorInfo:getR() return self.r end
function colorInfo:getG() return self.g end
function colorInfo:getB() return self.b end
function colorInfo:getA() return self.a end
local function colorComponent(color, name, getter)
    if type(color) ~= "table" then return nil end
    local value = color[name]
    if value == nil and type(color[getter]) == "function" then value = color[getter](color) end
    return value
end
function colorInfo:equals(other)
    return colorComponent(other, "r", "getR") == self.r
        and colorComponent(other, "g", "getG") == self.g
        and colorComponent(other, "b", "getB") == self.b
        and colorComponent(other, "a", "getA") == self.a
end
local function lerpColor(first, last, amount)
    return lerp(first.r, last.r, amount), lerp(first.g, last.g, amount),
        lerp(first.b, last.b, amount), lerp(first.a, last.a, amount)
end
function colorInfo:interp(other, delta, result)
    result:set(lerpColor(self, other, delta))
end

local color = {}
color.__index = color
Color = {}
local function clamp(component) return math.max(0, math.min(1, component)) end
function Color.new(r, g, b, a)
    if type(r) == "table" then r, g, b, a = r.r, r.g, r.b, r.a end
    if a ~= nil then r, g, b, a = clamp(r), clamp(g), clamp(b), clamp(a) end
    return setmetatable({r = r or 0, g = g or 0, b = b or 0, a = a or 1}, color)
end
local colors = {
    transparent = {0, 0, 0, 0}, black = {0, 0, 0}, white = {1, 1, 1}, red = {1, 0, 0},
    green = {0, 1, 0}, blue = {0, 0, 1}, yellow = {1, 1, 0}, cyan = {0, 1, 1},
    purple = {196, 0, 171}, gray = {0.5, 0.5, 0.5}, darkGray = {0.3, 0.3, 0.3},
    lightGray = {0.7, 0.7, 0.7}, pink = {1, 175/255, 175/255}, orange = {1, 200/255, 0},
    magenta = {1, 0, 1}, darkGreen = {22/255, 113/255, 20/255}, lightGreen = {55/255, 148/255, 53/255}
}
for name, value in pairs(colors) do Color[name] = Color.new(table.unpack(value)) end
function color:getRedFloat() return self.r end
function color:getGreenFloat() return self.g end
function color:getBlueFloat() return self.b end
function color:getAlphaFloat() return self.a end
function color:interp(other, delta, result)
    result.r, result.g, result.b, result.a = lerpColor(self, other, delta)
end
color.getR, color.getG, color.getB, color.getA =
    color.getRedFloat, color.getGreenFloat, color.getBlueFloat, color.getAlphaFloat
function colorInfo:toColor() return Color.new(self.r, self.g, self.b, self.a) end

local immutableColor = setmetatable({}, { __mode = "k" })
local immutableColorType = {
    __index = function(self, key) return immutableColor[self][key] or color[key] end,
    __newindex = function() error("ImmutableColor is read-only", 2) end,
    __metatable = "ImmutableColor",
}
ImmutableColor = {
    new = function(r, g, b, a)
        if type(r) == "table" then r, g, b, a = r.r, r.g, r.b, r.a end
        local self = setmetatable({}, immutableColorType)
        immutableColor[self] = {r = clamp(r), g = clamp(g), b = clamp(b), a = clamp(a or 1)}
        return self
    end,
}
ImmutableColor.white = ImmutableColor.new(1, 1, 1)

local random = math.random
local function whole(n) return math.modf(n) end
function ZombRand(low, high)
    low = whole(low)
    if high == nil then
        if low == 0 then return 0 end
        local roll = random(0, math.abs(low) - 1)
        return low < 0 and -roll or roll
    end
    high = whole(high)
    if low > high then low, high = high, low end
    if low == high then return low end
    return random(low, high - 1)
end
ZombRandBetween = ZombRand
function ZombRandFloat(low, high)
    if low > high then low, high = high, low end
    return low + random() * (high - low)
end
)lua";
    if (luaL_loadbufferx(l, code, sizeof code - 1, "=PZ: RE stock value API", "t") != LUA_OK)
        throw std::runtime_error(lua_tostring(l, -1));
    lua_pushstring(l, language);
    if (lua_pcall(l, 1, 0, 0) != LUA_OK)
        throw std::runtime_error(lua_tostring(l, -1));
}
}

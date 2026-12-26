#include "lua_vitals.hpp"
#include "actor_status.hpp"
#include "lua_registries.hpp"
#include "runtime.hpp"
#include "survivor_state.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <string_view>

namespace pzre {
namespace {
constexpr char statsClass[] = "pzre.Stats";
constexpr char statClass[] = "pzre.CharacterStat";
constexpr char moodlesClass[] = "pzre.Moodles";
constexpr char nutritionClass[] = "pzre.Nutrition";
char bindingKey;
char statsKey;
char moodlesKey;
char nutritionKey;

// Indexed like NativeCharacterVitals.Stat. Ranges follow the stock CharacterStat API.
constexpr struct Stat {
    const char* field;
    float minimum;
    float maximum;
} stats[]{
    {"ENDURANCE", 0, 1}, {"HUNGER", 0, 1}, {"THIRST", 0, 1}, {"FATIGUE", 0, 1},
    {"BOREDOM", 0, 100}, {"UNHAPPINESS", 0, 100}, {"PANIC", 0, 100}, {"STRESS", 0, 1},
    {"IDLENESS", 0, 1}, {"POISON", 0, 100}, {"INTOXICATION", 0, 100}, {"NICOTINE_WITHDRAWAL", 0, 0.51f},
    {"FOOD_SICKNESS", 0, 100}, {"PAIN", 0, 100}, {"WETNESS", 0, 100}, {"ZOMBIE_INFECTION", 0, 100},
    {"TEMPERATURE", 20, 40}, {"SICKNESS", 0, 1},
};

constexpr struct {
    const char* getter;
    const char* setter;
} nutritionMethods[]{
    {"getCalories", "setCalories"}, {"getCarbohydrates", "setCarbohydrates"}, {"getProteins", "setProteins"},
    {"getLipids", "setLipids"}, {"getWeight", "setWeight"}, {"isIncWeight", "setIncWeight"},
    {"isIncWeightLot", "setIncWeightLot"}, {"isDecWeight", "setDecWeight"}
};
static_assert(std::size(nutritionMethods) == static_cast<size_t>(NutritionField::Count));

void createType(lua_State* l, const char* type, const char* name, const luaL_Reg* methods)
{
    luaL_newmetatable(l, type);
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    luaL_setfuncs(l, methods, 0);
    lua_pop(l, 1);
}

void pushHandle(lua_State* l, const char* type, const void* key, int64_t generation)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, key);
    const auto* cached = static_cast<const int64_t*>(lua_touserdata(l, -1));
    if (cached && *cached == generation)
        return;
    lua_pop(l, 1);
    *static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 0)) = generation;
    luaL_setmetatable(l, type);
    lua_pushvalue(l, -1);
    lua_rawsetp(l, LUA_REGISTRYINDEX, key);
}
}

void LuaVitals::expose(lua_State* l)
{
    lua_pushlightuserdata(l, this);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &bindingKey);

    const luaL_Reg moodlesMethods[] = {
        {"getMoodleLevel", moodleLevel}, {"isMaxMoodleLevel", moodleIsMax}, {"getGoodBadNeutral", moodlePolarity},
        {nullptr, nullptr}
    };
    createType(l, moodlesClass, "Moodles", moodlesMethods);
    luaL_getmetatable(l, moodlesClass);
    for (const bool description : {false, true}) {
        lua_pushboolean(l, description);
        lua_pushcclosure(l, moodleText, 1);
        lua_setfield(l, -2, description ? "getMoodleDescriptionString" : "getMoodleDisplayString");
    }
    lua_pop(l, 1);

    const luaL_Reg statsMethods[] = {{"get", statGet}, {"set", statSet}, {nullptr, nullptr}};
    const luaL_Reg statMethods[] = {
        {"getMinimumValue", [](lua_State* current) {
            const auto field = *static_cast<const int*>(luaL_checkudata(current, 1, statClass));
            lua_pushnumber(current, stats[field].minimum);
            return 1;
        }},
        {"getMaximumValue", [](lua_State* current) {
            const auto field = *static_cast<const int*>(luaL_checkudata(current, 1, statClass));
            lua_pushnumber(current, stats[field].maximum);
            return 1;
        }},
        {nullptr, nullptr}
    };
    createType(l, statsClass, "Stats", statsMethods);
    createType(l, statClass, "CharacterStat", statMethods);
    luaL_getmetatable(l, statsClass);
    // Legacy Lua callers and B42 CharacterStat callers share both the native
    // field and the frame/write checks. Capture the actual stat, not its name.
    constexpr const char* aliases[] = {"Endurance", "Hunger", "Thirst", "Fatigue", "Boredom", "Unhappyness",
        "Panic", "Stress", "Idleness", "Poison", "Drunkenness", "NicotineStress"};
    lua_createtable(l, 0, static_cast<int>(std::size(stats)));
    for (int field = 0; field < static_cast<int>(std::size(stats)); ++field) {
        *static_cast<int*>(lua_newuserdatauv(l, sizeof(int), 0)) = field;
        luaL_setmetatable(l, statClass);
        if (eightELayout() && field < static_cast<int>(std::size(aliases))) {
            for (const bool setter : {false, true}) {
                const auto name = std::string(setter ? "set" : "get") + aliases[field];
                lua_pushvalue(l, -1);
                lua_pushboolean(l, setter);
                lua_pushcclosure(l, [](lua_State* state) {
                    luaL_checkudata(state, 1, statsClass);
                    lua_pushvalue(state, lua_upvalueindex(1));
                    lua_insert(state, 2);
                    return lua_toboolean(state, lua_upvalueindex(2)) ? statSet(state) : statGet(state);
                }, 2);
                lua_setfield(l, -4, name.c_str());
            }
        }
        lua_setfield(l, -2, stats[field].field);
    }
    lua_setglobal(l, "CharacterStat");
    if (eightELayout()) {
        lua_pushcfunction(l, [](lua_State* state) {
            const auto value = nativeSmokeTime(checked(state, statsClass).actor);
            if (!std::isfinite(value)) return luaL_error(state, "Smoke timer is unavailable");
            lua_pushnumber(state, value);
            return 1;
        });
        lua_setfield(l, -2, "getTimeSinceLastSmoke");
        lua_pushcfunction(l, [](lua_State* state) {
            const auto& binding = checked(state, statsClass);
            const auto value = luaL_checknumber(state, 2);
            lua_pushboolean(state, binding.writable && setNativeSmokeTime(binding.actor, static_cast<float>(value)));
            return 1;
        });
        lua_setfield(l, -2, "setTimeSinceLastSmoke");
    }
    lua_pop(l, 1);

    const luaL_Reg emptyMethods[] = {{nullptr, nullptr}};
    createType(l, nutritionClass, "Nutrition", emptyMethods);
    luaL_getmetatable(l, nutritionClass);
    for (size_t index = 0; index < std::size(nutritionMethods); ++index) {
        lua_pushinteger(l, static_cast<lua_Integer>(index));
        lua_pushcclosure(l, nutritionGet, 1);
        lua_setfield(l, -2, nutritionMethods[index].getter);
        lua_pushinteger(l, static_cast<lua_Integer>(index));
        lua_pushcclosure(l, nutritionSet, 1);
        lua_setfield(l, -2, nutritionMethods[index].setter);
    }
    lua_pop(l, 1);
}

void LuaVitals::beginFrame(const unsigned char* imageBase, void* gameContext,
    int64_t currentGeneration, bool allowChanges) noexcept
{
    image = imageBase;
    context = gameContext;
    const auto player = eightELayout() ? familyPlayerRva.current() : f95Layout() ? f95PlayerRva : fiveAcLayout() ? fiveAcPlayerRva :
        deb8Layout() ? deb8PlayerRva : ef4PlayerRva;
    actor = image && context ? const_cast<unsigned char*>(image + player) : nullptr;
    generation = currentGeneration;
    writable = allowChanges;
}

const LuaVitals& LuaVitals::checked(lua_State* l, const char* type)
{
    const auto captured = *static_cast<const int64_t*>(luaL_checkudata(l, 1, type));
    lua_rawgetp(l, LUA_REGISTRYINDEX, &bindingKey);
    const auto* binding = static_cast<const LuaVitals*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    if (!binding || !binding->actor || binding->generation != captured)
        luaL_error(l, "Vitals handle belongs to a different native player or world frame");
    return *binding;
}

int LuaVitals::pushStats(lua_State* l) const
{
    pushHandle(l, statsClass, &statsKey, generation);
    return 1;
}

int LuaVitals::pushMoodles(lua_State* l) const
{
    pushHandle(l, moodlesClass, &moodlesKey, generation);
    return 1;
}

int LuaVitals::pushNutrition(lua_State* l) const
{
    pushHandle(l, nutritionClass, &nutritionKey, generation);
    return 1;
}

int LuaVitals::level(int index) const noexcept
{
    return readNativeMoodleLevel(image, actor, context, index);
}

int LuaVitals::moodleLevel(lua_State* l)
{
    lua_pushinteger(l, checked(l, moodlesClass).level(checkNativeMoodle(l, 2)));
    return 1;
}

int LuaVitals::moodleIsMax(lua_State* l)
{
    lua_pushboolean(l, checked(l, moodlesClass).level(checkNativeMoodle(l, 2)) == 4);
    return 1;
}

int LuaVitals::moodlePolarity(lua_State* l)
{
    checked(l, moodlesClass);
    lua_pushinteger(l, isFoodMoodle(l, 2) ? 1 : 2);
    return 1;
}

int LuaVitals::moodleText(lua_State* l)
{
    const auto& binding = checked(l, moodlesClass);
    const int value = binding.level(checkNativeMoodle(l, 2));
    if (value == 0) {
        lua_pushliteral(l, "Invalid Moodle Level");
        return 1;
    }
    std::string key("Moodles_");
    key.append(moodleTranslationName(l, 2));
    key += lua_toboolean(l, lua_upvalueindex(1)) ? "_desc_lvl" : "_lvl";
    key += std::to_string(value);
    lua_getglobal(l, "getText");
    lua_pushlstring(l, key.data(), key.size());
    lua_call(l, 1, 1);
    return 1;
}

int LuaVitals::statGet(lua_State* l)
{
    const auto& binding = checked(l, statsClass);
    const auto* fieldPtr = static_cast<const int*>(luaL_testudata(l, 2, statClass));
    if (!fieldPtr) {
        lua_pushnumber(l, 0);
        return 1;
    }
    const int field = *fieldPtr;
    if (std::string_view(stats[field].field) == "SICKNESS") {
        lua_pushnumber(l, 0);
        return 1;
    }
    const float value = readNativeCharacterStat(binding.actor, field);
    if (!std::isfinite(value))
        return luaL_error(l, "Native character stat is unavailable");
    lua_pushnumber(l, value);
    return 1;
}

int LuaVitals::statSet(lua_State* l)
{
    const auto& binding = checked(l, statsClass);
    const auto* fieldPtr = static_cast<const int*>(luaL_testudata(l, 2, statClass));
    if (!fieldPtr) {
        lua_pushboolean(l, 0);
        return 1;
    }
    const int field = *fieldPtr;
    if (std::string_view(stats[field].field) == "SICKNESS") {
        lua_pushboolean(l, 0);
        return 1;
    }
    const auto value = luaL_checknumber(l, 3);
    const auto& range = stats[field];
    const auto amount = static_cast<float>(std::clamp(value,
        static_cast<lua_Number>(range.minimum), static_cast<lua_Number>(range.maximum)));
    lua_pushboolean(l, binding.writable && std::isfinite(value) &&
        readNativeCharacterStat(binding.actor, field) != amount && writeNativeCharacterStat(binding.actor, field, amount));
    return 1;
}

int LuaVitals::nutritionGet(lua_State* l)
{
    const auto& binding = checked(l, nutritionClass);
    const auto field = static_cast<NutritionField>(lua_tointeger(l, lua_upvalueindex(1)));
    const double value = readNativeNutrition(binding.actor, field);
    if (!std::isfinite(value))
        return luaL_error(l, "Native nutrition is unavailable");
    if (field >= NutritionField::Gain)
        lua_pushboolean(l, value != 0.0);
    else
        lua_pushnumber(l, value);
    return 1;
}

int LuaVitals::nutritionSet(lua_State* l)
{
    const auto& binding = checked(l, nutritionClass);
    const auto field = static_cast<NutritionField>(lua_tointeger(l, lua_upvalueindex(1)));
    double value;
    if (field >= NutritionField::Gain) {
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        value = lua_toboolean(l, 2);
    } else {
        value = luaL_checknumber(l, 2);
    }
    if (!binding.writable || !writeNativeNutrition(binding.actor, field, value))
        return luaL_error(l, "The fork cannot change nutrition for this player frame");
    return 0;
}
}

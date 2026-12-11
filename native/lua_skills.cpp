#include "lua_skills.hpp"
#include "actor_status.hpp"
#include "lua_array_list.hpp"
#include "runtime.hpp"
#include "survivor_state.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>

namespace pzre {
namespace {
constexpr char perkClass[] = "pzre.Perk";
constexpr char xpClass[] = "pzre.PlayerXP";
constexpr uintptr_t xpOffset = 0xa8c0;
constexpr uintptr_t levelOffset = 0xaa78;
constexpr uintptr_t deb8XpOffset = 0xa8b8;
constexpr uintptr_t deb8LevelOffset = 0xaa70;
constexpr lua_Integer legacyMaxLevel = 10;
constexpr size_t skillStride = 0xe8;
constexpr size_t parentOffset = 0xa0;
constexpr size_t passiveOffset = 0xa1;

struct SkillDetails {
    uintptr_t definitions;
    uintptr_t studyBonus;
    uintptr_t perkBonus;
};

constexpr SkillDetails ef4Skills{0x2c387e0, 0xaab0, 0x539aa0};
constexpr SkillDetails deb8Skills{0x2c51f10, 0xaaa8, 0x3c3ce0};
constexpr SkillDetails fiveAcSkills{0xf3fe28, 0xaaa8, 0x147f10};
constexpr SkillDetails f95Skills{0x11a5600, 0xaab0, 0x7045e0};
constexpr SkillDetails eightESkills{0x2f59b58, 0xaaa8, 0x713070};

const SkillDetails& skillDetails() noexcept
{
    if (eightELayout())
        return eightESkills;
    if (f95Layout())
        return f95Skills;
    if (fiveAcLayout())
        return fiveAcSkills;
    return deb8Layout() ? deb8Skills : ef4Skills;
}

uintptr_t playerOffset() noexcept
{
    if (eightELayout())
        return eightEPlayerRva;
    if (f95Layout())
        return f95PlayerRva;
    if (fiveAcLayout())
        return fiveAcPlayerRva;
    if (deb8Layout())
        return deb8PlayerRva;
    return ef4Layout() ? 0xba1910 : 0xb797a8;
}

struct Perk {
    const char* id;
    uint8_t native;
    const char* text = nullptr;
};

// Vanilla B42.22.2 constructor order mapped to PZ: RE's Skill enum.
constexpr Perk perks[] = {
    {"None", 0}, {"Agility", 34}, {"Cooking", 15}, {"Melee", 1}, {"Crafting", 12},
    {"Fitness", 32}, {"Strength", 33}, {"Blunt", 3}, {"Axe", 2}, {"Lightfoot", 35, "Lightfooted"}, {"Nimble", 36},
    {"Sprinting", 37}, {"Sneak", 38, "Sneaking"}, {"Woodwork", 13, "Carpentry"}, {"Aiming", 10},
    {"Reloading", 11}, {"Farming", 40}, {"Survivalist", 26}, {"Fishing", 27}, {"Trapping", 30},
    {"Passiv", 31}, {"Firearm", 9, "CombatFirearms"}, {"PlantScavenging", 28, "Foraging"},
    {"Doctor", 17}, {"Electricity", 16}, {"Blacksmith", 21}, {"MetalWelding", 25},
    {"Melting", 0}, {"Mechanics", 22}, {"Spear", 7}, {"Maintenance", 8}, {"SmallBlade", 6},
    {"LongBlade", 5}, {"SmallBlunt", 4}, {"Combat", 1, "CombatMelee"}, {"Tailoring", 24}, {"Tracking", 29}, {"Husbandry", 41},
    {"FlintKnapping", 19}, {"Masonry", 20}, {"Pottery", 23}, {"Carving", 14}, {"Butchering", 42}, {"Glassmaking", 18},
    {"FarmingCategory", 39}, {"PhysicalCategory", 31}, {"MAX", 0},
};
constexpr lua_Integer maxIndex = static_cast<lua_Integer>(std::size(perks) - 1);
constexpr int xpUserValue = 2;

// The fork registers the stock skills first, in PerkFactory's insertion order.
// The later canonical entries take precedence over legacy aliases such as Melee.
constexpr auto registeredPerks = [] {
    std::array<const Perk*, 43> result{};
    for (const auto& perk : perks)
        if (perk.native)
            result[perk.native] = &perk;
    return result;
}();

bool hasSkillDetails() noexcept
{
    return ef4Layout() || bridgeLayout() || f95Layout() || eightELayout();
}

const unsigned char* skillDefinition(uint8_t id) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image + skillDetails().definitions + id * skillStride;
}

const Perk& checkedPerk(lua_State* l, int index)
{
    return **static_cast<const Perk* const*>(luaL_checkudata(l, index, perkClass));
}

int perkId(lua_State* l)
{
    lua_pushstring(l, checkedPerk(l, 1).id);
    return 1;
}

int perkName(lua_State* l)
{
    const auto& perk = checkedPerk(l, 1);
    lua_getglobal(l, "getTextOrNull");
    const auto key = std::string("IGUI_perks_") + (perk.text ? perk.text : perk.id);
    lua_pushlstring(l, key.data(), key.size());
    lua_call(l, 1, 1);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_pushstring(l, perk.id);
    }
    return 1;
}

int perkType(lua_State* l)
{
    checkedPerk(l, 1);
    lua_settop(l, 1);
    return 1;
}

int perkParent(lua_State* l)
{
    const auto id = checkedPerk(l, 1).native;
    const auto parent = id ? skillDefinition(id)[parentOffset] : 0;
    const auto* perk = static_cast<size_t>(parent) < registeredPerks.size() ? registeredPerks[parent] : nullptr;
    lua_getglobal(l, "Perks");
    lua_getfield(l, -1, perk ? perk->id : "None");
    return 1;
}

int perkPassive(lua_State* l)
{
    const auto id = checkedPerk(l, 1).native;
    lua_pushboolean(l, id && skillDefinition(id)[passiveOffset]);
    return 1;
}

int64_t levelCost(uint8_t id, lua_Integer level) noexcept
{
    if (level < 1 || level > legacyMaxLevel)
        return -1;
    int64_t cost = 0;
    if (id)
        std::memcpy(&cost, skillDefinition(id) + (level - 1) * sizeof cost, sizeof cost);
    return cost;
}

int perkLevelCost(lua_State* l)
{
    const auto id = checkedPerk(l, 1).native;
    const auto level = lua_isinteger(l, lua_upvalueindex(1)) ? lua_tointeger(l, lua_upvalueindex(1)) : luaL_checkinteger(l, 2);
    lua_pushinteger(l, levelCost(id, level));
    return 1;
}

int perkTotalCost(lua_State* l)
{
    const auto id = checkedPerk(l, 1).native;
    const auto level = std::min(legacyMaxLevel, luaL_checkinteger(l, 2));
    int64_t total = 0;
    for (lua_Integer i = 1; i <= level; ++i)
        total += levelCost(id, i);
    lua_pushinteger(l, total);
    return 1;
}

int perkIndex(lua_State* l)
{
    lua_pushinteger(l, &checkedPerk(l, 1) - perks);
    return 1;
}

int perkFromIndex(lua_State* l)
{
    const auto index = luaL_checkinteger(l, 1);
    lua_rawgeti(l, lua_upvalueindex(1), index);
    return 1;
}

int perkFromString(lua_State* l)
{
    luaL_checkstring(l, 1);
    lua_pushvalue(l, 1);
    lua_rawget(l, lua_upvalueindex(1));
    if (lua_type(l, -1) != LUA_TUSERDATA) {
        lua_pop(l, 1);
        lua_getfield(l, lua_upvalueindex(1), "MAX");
    }
    return 1;
}

void method(lua_State* l, const char* name, lua_CFunction fn)
{
    lua_pushcfunction(l, fn);
    lua_setfield(l, -2, name);
}

}

uint8_t nativeSkillId(std::string_view id) noexcept
{
    for (const auto& perk : perks)
        if (id == perk.id)
            return perk.native;
    return 0;
}

uint8_t checkNativePerk(lua_State* l, int index)
{
    return checkedPerk(l, index).native;
}

void pushNativePerk(lua_State* l, uint8_t id)
{
    if (id) {
        lua_getglobal(l, "Perks");
        if (lua_istable(l, -1)) {
            for (const auto& perk : perks) {
                if (perk.native == id) {
                    lua_getfield(l, -1, perk.id);
                    lua_remove(l, -2);
                    return;
                }
            }
        }
        lua_pop(l, 1);
    }
    lua_pushnil(l);
}

void LuaSkills::expose(lua_State* l)
{
    luaL_newmetatable(l, perkClass);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "Perk");
    lua_setfield(l, -2, "__metatable");
    method(l, "getId", perkId);
    method(l, "index", perkIndex);
    method(l, "getName", perkName);
    method(l, "getType", perkType);
    method(l, "__tostring", perkId);
    if (hasSkillDetails()) {
        method(l, "getParent", perkParent);
        method(l, "isPassiv", perkPassive);
        method(l, "getXpForLevel", perkLevelCost);
        method(l, "getTotalXpForLevel", perkTotalCost);
        for (lua_Integer i = 1; i <= legacyMaxLevel; ++i) {
            char name[12];
            std::snprintf(name, sizeof name, "getXp%d", static_cast<int>(i));
            lua_pushinteger(l, i);
            lua_pushcclosure(l, perkLevelCost, 1);
            lua_setfield(l, -2, name);
        }
    }
    lua_pop(l, 1);

    lua_newtable(l);
    lua_newtable(l);
    for (size_t i = 0; i < std::size(perks); ++i) {
        auto** entry = static_cast<const Perk**>(lua_newuserdatauv(l, sizeof(const Perk*), 0));
        *entry = &perks[i];
        luaL_setmetatable(l, perkClass);
        lua_pushvalue(l, -1);
        lua_setfield(l, -4, perks[i].id);
        lua_rawseti(l, -2, static_cast<lua_Integer>(i));
    }
    lua_pushcclosure(l, perkFromIndex, 1);
    lua_setfield(l, -2, "fromIndex");
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, perkFromString, 1);
    lua_setfield(l, -2, "FromString");
    method(l, "getMaxIndex", [](lua_State* state) { lua_pushinteger(state, maxIndex); return 1; });
    lua_setglobal(l, "Perks");

    lua_newtable(l);
    method(l, "getPerkName", perkName);
    method(l, "getPerk", perkType);
    if (hasSkillDetails()) {
        lua_getglobal(l, "Perks");
        const int byName = lua_gettop(l);
        pushArrayList(l);
        const int list = lua_gettop(l);
        for (const auto* perk : registeredPerks) {
            if (!perk)
                continue;
            lua_getfield(l, byName, perk->id);
            appendArrayList(l, list, -1);
            lua_pop(l, 1);
        }
        lua_remove(l, byName);
        lua_setfield(l, -2, "PerkList");
    }
    lua_setglobal(l, "PerkFactory");

    luaL_newmetatable(l, xpClass);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "XP");
    lua_setfield(l, -2, "__metatable");
    const auto bind = [l, this](const char* name, lua_CFunction fn) {
        lua_pushlightuserdata(l, this);
        lua_pushcclosure(l, fn, 1);
        lua_setfield(l, -2, name);
    };
    bind("getXP", getXp);
    bind("AddXP", addXp);
    bind("AddXPNoMultiplier", addXpNoMultiplier);
    if (hasSkillDetails()) {
        bind("getPerkBoost", getPerkBoost);
        bind("getMultiplier", getMultiplier);
    }
    lua_pop(l, 1);
}

void LuaSkills::beginFrame(const unsigned char* base, void* nativeContext, int64_t playerGeneration) noexcept
{
    image = base;
    context = nativeContext;
    generation = playerGeneration;
}

void LuaSkills::endFrame() noexcept
{
    image = nullptr;
    context = nullptr;
}

int LuaSkills::pushLevel(lua_State* l)
{
    const auto id = checkedPerk(l, 2).native;
    const auto offset = bridgeLayout() ? deb8LevelOffset : levelOffset;
    const int level = !image || !id ? 0 : eightELayout() ?
        readEightESkillLevel(image + eightEPlayerRva, id).value_or(0) : image[playerOffset() + offset + id];
    lua_pushinteger(l, std::min(level, 10));
    return 1;
}

int LuaSkills::pushXp(lua_State* l)
{
    if (lua_getiuservalue(l, 1, xpUserValue) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    auto* stamp = static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 0));
    *stamp = generation;
    luaL_setmetatable(l, xpClass);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, xpUserValue);
    return 1;
}

LuaSkills& LuaSkills::checkedXp(lua_State* l)
{
    auto& skills = *static_cast<LuaSkills*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& stamp = *static_cast<const int64_t*>(luaL_checkudata(l, 1, xpClass));
    if (!skills.image || !skills.context || stamp != skills.generation)
        luaL_error(l, "XP handle requires the active player");
    return skills;
}

int LuaSkills::getXp(lua_State* l)
{
    auto& skills = checkedXp(l);
    const auto id = checkedPerk(l, 2).native;
    int64_t xp = 0;
    if (id && eightELayout())
        xp = readEightESkillXp(skills.image + eightEPlayerRva, id).value_or(0);
    else if (id)
        std::memcpy(&xp, skills.image + playerOffset() + (bridgeLayout() ? deb8XpOffset : xpOffset) + id * sizeof xp, sizeof xp);
    lua_pushnumber(l, static_cast<lua_Number>(xp));
    return 1;
}

int LuaSkills::getPerkBoost(lua_State* l)
{
    const auto& skills = checkedXp(l);
    const auto id = checkedPerk(l, 2).native;
    using Bonus = int64_t (*)(const unsigned char*, unsigned, void*);
    const auto bonus = reinterpret_cast<Bonus>(skills.image + skillDetails().perkBonus);
    const auto percent = id ? bonus(skills.image + playerOffset(), 0x100u | id, skills.context) : 0;
    // Express the fork's exact bonus in the three tiers understood by the legacy HUD.
    lua_pushinteger(l, percent >= 125 ? 3 : percent >= 100 ? 2 : percent > 0 ? 1 : 0);
    return 1;
}

int LuaSkills::getMultiplier(lua_State* l)
{
    const auto& skills = checkedXp(l);
    const auto id = checkedPerk(l, 2).native;
    float multiplier = 0.f;
    if (id)
        std::memcpy(&multiplier, skills.image + playerOffset() + skillDetails().studyBonus + id * 8, sizeof multiplier);
    lua_pushnumber(l, multiplier);
    return 1;
}

int LuaSkills::award(lua_State* l, bool multiplier)
{
    const auto amount = luaL_checknumber(l, 3);
    if (!std::isfinite(amount) || std::abs(amount) > std::numeric_limits<int>::max())
        return luaL_argerror(l, 3, "XP amount is outside the supported range");
    if (networkRole() != NetworkRole::Standalone)
        return luaL_error(l, "XP edits require a single-player world");
    const auto id = checkedPerk(l, 2).native;
    if (!id)
        return luaL_argerror(l, 2, "perk has no skill in this fork");
    if (eightELayout()) {
        if (!awardEightESkillXp(image, const_cast<unsigned char*>(image + eightEPlayerRva), context,
                id, static_cast<float>(amount), multiplier))
            return luaL_error(l, "the native player could not gain XP in this frame");
        return 0;
    }
    using Award = void (*)(unsigned char*, unsigned, float, bool, void*);
    const uintptr_t awardSkillXp = f95Layout() ? 0x708370 : fiveAcLayout() ? 0x14e310 :
        deb8Layout() ? 0x3c8fe0 : ef4Layout() ? 0x53d830 : 0x6d7ef0;
    reinterpret_cast<Award>(image + awardSkillXp)(const_cast<unsigned char*>(image) + playerOffset(),
        0x100u | id, static_cast<float>(amount), multiplier, context);
    return 0;
}

int LuaSkills::addXp(lua_State* l)
{
    const bool multiplier = lua_gettop(l) >= 5 ? lua_toboolean(l, 5) != 0 : !lua_toboolean(l, 4);
    return checkedXp(l).award(l, multiplier);
}

int LuaSkills::addXpNoMultiplier(lua_State* l)
{
    return checkedXp(l).award(l, false);
}
}

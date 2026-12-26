#include "lua_craft_recipes.hpp"
#include "craft_outcomes.hpp"
#include "craft_recipes.hpp"
#include "lua_array_list.hpp"
#include "lua_inventory.hpp"
#include "lua_script_item.hpp"
#include "lua_skills.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <type_traits>

namespace pzre {
namespace {
constexpr char recipeClass[] = "pzre.CraftRecipe";
constexpr char rulesClass[] = "pzre.CraftRecipeRules";
constexpr char skillClass[] = "pzre.CraftRecipeRequiredSkill";
constexpr char inputClass[] = "pzre.CraftInputScript";
constexpr char outputClass[] = "pzre.CraftOutputScript";
constexpr char mapperClass[] = "pzre.CraftOutputMapper";
constexpr char craftRecipeDataClass[] = "pzre.CraftRecipeData";

struct RuleKey {
    size_t index;
    CraftRecipeSide side;
};

std::string_view argument(lua_State* l, int index)
{
    size_t length = 0;
    const auto* value = luaL_checklstring(l, index, &length);
    return {value, length};
}

std::string_view storedName(lua_State* l)
{
    lua_getiuservalue(l, 1, 1);
    const auto name = argument(l, -1);
    lua_pop(l, 1);
    return name;
}

std::string_view recipeName(lua_State* l)
{
    luaL_checkudata(l, 1, recipeClass);
    return storedName(l);
}

void pushRecipe(lua_State* l, std::string_view name)
{
    luaL_getsubtable(l, LUA_REGISTRYINDEX, "pzre.CraftRecipes");
    lua_pushlstring(l, name.data(), name.size());
    lua_rawget(l, -2);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_newuserdatauv(l, 0, 3);
        luaL_setmetatable(l, recipeClass);
        lua_pushlstring(l, name.data(), name.size());
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, -3, 1);
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    lua_remove(l, -2);
}

template<int Slot> int craftRecipeDataProperty(lua_State* l)
{
    luaL_checkudata(l, 1, craftRecipeDataClass);
    lua_getiuservalue(l, 1, Slot);
    return 1;
}

bool pushRecipeCallbackPath(lua_State* l, std::string_view path)
{
    lua_pushglobaltable(l);
    while (!path.empty() && lua_istable(l, -1)) {
        const auto separator = path.find('.');
        const auto part = path.substr(0, separator);
        lua_pushlstring(l, part.data(), part.size());
        lua_rawget(l, -2);
        lua_remove(l, -2);
        path = separator == std::string_view::npos ? std::string_view{} : path.substr(separator + 1);
    }
    return path.empty() && lua_isfunction(l, -1);
}

bool pushRecipeCallback(lua_State* l, std::string_view group, std::string_view name)
{
    if (name.find('.') != std::string_view::npos)
        return pushRecipeCallbackPath(l, name);
    const auto top = lua_gettop(l);
    const auto suffix = std::string(group) + "." + std::string(name);
    // The native baker stores a short callback name from these stock Build 42 tables.
    if (pushRecipeCallbackPath(l, "RecipeCode" + suffix))
        return true;
    lua_settop(l, top);
    return pushRecipeCallbackPath(l, "Recipe." + suffix);
}

std::string recipeCallbackSource(lua_State* l, const std::string& fallback)
{
    lua_Debug info{};
    lua_pushvalue(l, -1);
    lua_getinfo(l, ">S", &info);
    return info.source && info.source[0] == '@' ? info.source + 1 : fallback;
}

bool pushCompletedRecipeData(lua_State* l, LuaInventory& inventory, std::string_view recipe,
    const std::vector<NativeInventoryItemSnapshot>& consumed, const std::vector<uint32_t>& created)
{
    lua_newuserdatauv(l, 0, 3);
    luaL_setmetatable(l, craftRecipeDataClass);
    pushRecipe(l, recipe);
    lua_setiuservalue(l, -2, 1);
    pushArrayList(l);
    for (const auto& snapshot : consumed) {
        inventory.pushItemSnapshot(l, snapshot);
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    lua_setiuservalue(l, -2, 2);
    pushArrayList(l);
    for (const auto id : created) {
        inventory.pushItemById(l, id);
        if (!lua_isnil(l, -1))
            appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    if (arrayListSize(l, -1) != created.size())
        return false;
    lua_setiuservalue(l, -2, 3);
    return true;
}

template<auto Member> int recipeProperty(lua_State* l)
{
    const auto name = recipeName(l);
    auto* recipes = activeCraftRecipes();
    const auto recipe = recipes ? recipes->find(name) : std::nullopt;
    if (!recipe) {
        lua_pushnil(l);
    } else {
        const auto& value = (*recipe).*Member;
        if constexpr (std::is_same_v<std::decay_t<decltype(value)>, std::string>)
            lua_pushlstring(l, value.data(), value.size());
        else
            lua_pushinteger(l, value);
    }
    return 1;
}

int findRecipe(lua_State* l)
{
    const auto name = argument(l, 2);
    auto* recipes = activeCraftRecipes();
    const auto recipe = recipes ? recipes->find(name) : std::nullopt;
    if (recipe)
        pushRecipe(l, recipe->name);
    else
        lua_pushnil(l);
    return 1;
}

int allRecipes(lua_State* l)
{
    pushArrayList(l);
    if (auto* recipes = activeCraftRecipes()) {
        for (const auto& name : recipes->names()) {
            pushRecipe(l, name);
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
    }
    return 1;
}

void pushCraftOutcome(lua_State* l, const CraftOutcome& row)
{
    lua_createtable(l, 0, 3);
    lua_pushinteger(l, static_cast<lua_Integer>(row.sequence));
    lua_setfield(l, -2, "sequence");
    lua_pushlstring(l, row.recipe.data(), row.recipe.size());
    lua_setfield(l, -2, "recipe");
    lua_pushstring(l, craftOutcomeStatusName(row.status));
    lua_setfield(l, -2, "status");
}

int craftOutcomes(lua_State* l)
{
    const auto after = luaL_optinteger(l, 2, 0);
    luaL_argcheck(l, after >= 0, 2, "craft outcome sequence must be nonnegative");
    const auto outcomes = craftOutcomesAfter(worldSaveState().revision, static_cast<uint64_t>(after));
    pushArrayList(l);
    for (const auto& row : outcomes) {
        pushCraftOutcome(l, row);
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    return 1;
}

int craftOutcomeForTicket(lua_State* l)
{
    const auto ticket = luaL_checkinteger(l, 2);
    const auto outcome = ticket > 0 && ticket <= std::numeric_limits<uint32_t>::max() ?
        pzre::craftOutcomeForTicket(worldSaveState().revision, static_cast<uint32_t>(ticket)) : std::nullopt;
    if (outcome)
        pushCraftOutcome(l, *outcome);
    else
        lua_pushnil(l);
    return 1;
}

int craftOutcomeItems(lua_State* l)
{
    const auto sequence = luaL_checkinteger(l, 2);
    luaL_argcheck(l, sequence >= 0, 2, "craft outcome sequence must be nonnegative");
    const auto items = craftItemsForOutcome(worldSaveState().revision, static_cast<uint64_t>(sequence));
    if (!items) {
        lua_pushnil(l);
        return 1;
    }

    lua_createtable(l, 0, 2);
    pushArrayList(l);
    for (const auto& input : items->matchedInputs) {
        pushArrayList(l);
        for (const auto id : input) {
            lua_pushinteger(l, id);
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    lua_setfield(l, -2, "matchedInputIds");
    pushArrayList(l);
    for (const auto& item : items->createdItems) {
        lua_createtable(l, 0, 2);
        lua_pushinteger(l, item.id);
        lua_setfield(l, -2, "id");
        lua_pushinteger(l, item.container);
        lua_setfield(l, -2, "container");
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    lua_setfield(l, -2, "createdItems");
    return 1;
}

template<bool Queue> int craftRequest(lua_State* l)
{
    const auto name = recipeName(l);
    lua_pushboolean(l, NativeCraftActionFrame::request(worldSaveState().revision, name, Queue));
    return 1;
}

int maxCrafts(lua_State* l)
{
    lua_pushinteger(l, NativeCraftActionFrame::maxCrafts(worldSaveState().revision, recipeName(l)));
    return 1;
}

int queueCrafts(lua_State* l)
{
    const auto name = recipeName(l);
    const auto count = luaL_checkinteger(l, 2);
    const auto queued = count >= 1 && count <= NativeCraftActionFrame::batchLimit ?
        NativeCraftActionFrame::queueCrafts(worldSaveState().revision, name, static_cast<int>(count)) : 0;
    lua_pushinteger(l, queued);
    return 1;
}

int queueCraftForItem(lua_State* l)
{
    const auto name = recipeName(l);
    const auto item = luaL_checkinteger(l, 2);
    // InventoryItem.getID exposes Java's signed int while the native key uses all 32 bits.
    const bool queued = item != 0 && item >= std::numeric_limits<int32_t>::min() &&
        item <= std::numeric_limits<uint32_t>::max() &&
        NativeCraftActionFrame::queueCraftForItem(worldSaveState().revision, name, static_cast<uint32_t>(item));
    lua_pushboolean(l, queued);
    return 1;
}

int queueTrackedCrafts(lua_State* l)
{
    const auto name = recipeName(l);
    const auto count = luaL_optinteger(l, 2, 1);
    const auto tickets = count >= 1 && count <= NativeCraftActionFrame::batchLimit ?
        NativeCraftActionFrame::queueTrackedCrafts(worldSaveState().revision, name, static_cast<int>(count)) :
        std::vector<uint32_t>{};
    pushArrayList(l);
    for (const auto ticket : tickets) {
        lua_pushinteger(l, ticket);
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    return 1;
}

int previewInputs(lua_State* l)
{
    const auto selection = NativeCraftActionFrame::previewInputs(worldSaveState().revision, recipeName(l));
    if (!selection) {
        lua_pushnil(l);
        return 1;
    }
    const auto& inventory = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    pushArrayList(l);
    for (const auto& input : *selection) {
        pushArrayList(l);
        for (const auto id : input) {
            inventory.pushItemById(l, id);
            if (lua_isnil(l, -1))
                return 1;
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    return 1;
}

int loadRecipe(lua_State* l)
{
    const auto name = recipeName(l);
    const auto supplied = argument(l, 2);
    luaL_argcheck(l, localCraftRecipeName(supplied) == name, 2, "recipe name must match the loaded recipe");
    auto* recipes = activeCraftRecipes();
    const auto source = argument(l, 3);
    if (!recipes)
        return luaL_error(l, "Craft recipe registry is unavailable");
    bool hasUnsupportedAmounts = false;
    if (const auto failure = recipes->loadPatch(name, source, &hasUnsupportedAmounts)) {
        if (fiveAcLayout() || eightELayout()) {
            const std::string label(name);
            const char* caller = label.c_str();
            lua_Debug frame{};
            for (int level = 1; lua_getstack(l, level, &frame); ++level) {
                if (lua_getinfo(l, "S", &frame) && frame.source && frame.source[0] == '@') {
                    caller = frame.source + 1;
                    break;
                }
            }
            const std::string detail = "Could not apply " + label + ". " + failure;
            const std::string tag = "CraftRecipe:Load(" + label + ")";
            noteLoad("api-fallback", tag.c_str(), true, failure);
            log("Unapplied Lua craft edit", detail.c_str());
            return 0;
        }
        return luaL_error(l, "%s", failure);
    }
    return 0;
}

int addRequiredSkill(lua_State* l)
{
    const auto name = recipeName(l);
    const auto id = checkNativePerk(l, 2);
    luaL_argcheck(l, id != 0, 2, "perk has no native skill");
    const auto level = luaL_checkinteger(l, 3);
    luaL_argcheck(l, level >= 0 && level <= std::numeric_limits<int>::max(), 3, "invalid skill level");
    auto* recipes = activeCraftRecipes();
    if (!recipes || !recipes->addSkill(name, id, static_cast<int>(level)))
        return luaL_error(l, "Could not apply the craft recipe skill requirement");
    return 0;
}

std::vector<CraftSkillRequirement> requiredSkills(lua_State* l)
{
    const auto name = recipeName(l);
    auto* recipes = activeCraftRecipes();
    return recipes ? recipes->skills(name) : std::vector<CraftSkillRequirement>{};
}

int requiredSkillCount(lua_State* l)
{
    lua_pushinteger(l, static_cast<lua_Integer>(requiredSkills(l).size()));
    return 1;
}

int requiredSkill(lua_State* l)
{
    const auto index = luaL_checkinteger(l, 2);
    const auto skills = requiredSkills(l);
    if (index < 0 || static_cast<uint64_t>(index) >= skills.size()) {
        lua_pushnil(l);
    } else {
        new (lua_newuserdatauv(l, sizeof(CraftSkillRequirement), 0)) CraftSkillRequirement(skills[static_cast<size_t>(index)]);
        luaL_setmetatable(l, skillClass);
    }
    return 1;
}

const CraftSkillRequirement& checkedSkill(lua_State* l)
{
    return *static_cast<const CraftSkillRequirement*>(luaL_checkudata(l, 1, skillClass));
}

int requiredPerk(lua_State* l)
{
    pushNativePerk(l, checkedSkill(l).skill);
    return 1;
}

int requiredLevel(lua_State* l)
{
    const double level = checkedSkill(l).level;
    const int limit = std::numeric_limits<int>::max();
    const int value = std::isfinite(level) && level > 0 ? (level >= limit ? limit : static_cast<int>(level)) : 0;
    lua_pushinteger(l, value);
    return 1;
}

CraftRecipeSide ruleSide(lua_State* l)
{
    return *static_cast<const CraftRecipeSide*>(luaL_checkudata(l, 1, rulesClass));
}

int clearRules(lua_State* l)
{
    const auto side = ruleSide(l);
    auto* recipes = activeCraftRecipes();
    if (!recipes || !recipes->clearRules(storedName(l), side))
        return luaL_error(l, "Craft recipe rules can only be cleared before the native registry loads");
    return 0;
}

template<bool Empty> int ruleCount(lua_State* l)
{
    const auto side = ruleSide(l);
    auto* recipes = activeCraftRecipes();
    const auto recipe = recipes ? recipes->find(storedName(l)) : std::nullopt;
    if (!recipe)
        return luaL_error(l, "Craft recipe is unavailable");
    const int count = side == CraftRecipeSide::Inputs ? recipe->inputCount : recipe->outputCount;
    if constexpr (Empty)
        lua_pushboolean(l, count == 0);
    else
        lua_pushinteger(l, count);
    return 1;
}

void pushRuleMember(lua_State* l, RuleKey key, const char* metatable)
{
    new (lua_newuserdatauv(l, sizeof(RuleKey), 2)) RuleKey(key);
    luaL_setmetatable(l, metatable);
    lua_getiuservalue(l, 1, 1);
    lua_setiuservalue(l, -2, 1);
}

int getRule(lua_State* l)
{
    const auto side = ruleSide(l);
    const auto index = luaL_checkinteger(l, 2);
    auto* recipes = activeCraftRecipes();
    if (index < 0 || !recipes || !recipes->rule(storedName(l), side, static_cast<size_t>(index), false)) {
        lua_pushnil(l);
        return 1;
    }
    lua_getiuservalue(l, 1, 2);
    lua_rawgeti(l, -1, index);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        pushRuleMember(l, {static_cast<size_t>(index), side}, side == CraftRecipeSide::Inputs ? inputClass : outputClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, index);
    }
    return 1;
}

std::optional<CraftRecipeRule> ruleDetails(lua_State* l, bool withItems)
{
    auto* key = static_cast<const RuleKey*>(luaL_testudata(l, 1, inputClass));
    if (!key)
        key = static_cast<const RuleKey*>(luaL_checkudata(l, 1, outputClass));
    auto* recipes = activeCraftRecipes();
    return recipes ? recipes->rule(storedName(l), key->side, key->index, withItems) : std::nullopt;
}

template<auto Member, bool Integer = false> int ruleValue(lua_State* l)
{
    const auto rule = ruleDetails(l, false);
    if (!rule) {
        lua_pushnil(l);
    } else {
        const auto value = (*rule).*Member;
        if constexpr (std::is_same_v<decltype(value), const bool>) {
            lua_pushboolean(l, value);
        } else if constexpr (Integer) {
            const auto number = std::clamp(static_cast<double>(value), static_cast<double>(std::numeric_limits<int>::min()),
                static_cast<double>(std::numeric_limits<int>::max()));
            lua_pushinteger(l, static_cast<int>(number));
        } else {
            lua_pushnumber(l, value);
        }
    }
    return 1;
}

void pushItemChoices(lua_State* l, const std::vector<std::string>& items)
{
    pushArrayList(l);
    for (const auto& item : items) {
        pushScriptItem(l, item);
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
}

int possibleItems(lua_State* l)
{
    if (const auto rule = ruleDetails(l, true))
        pushItemChoices(l, rule->items);
    else
        pushArrayList(l);
    return 1;
}

int getOutputMapper(lua_State* l)
{
    const auto key = *static_cast<const RuleKey*>(luaL_checkudata(l, 1, outputClass));
    const auto rule = ruleDetails(l, false);
    if (!rule || !rule->mapped) {
        lua_pushnil(l);
    } else if (lua_getiuservalue(l, 1, 2) == LUA_TNIL) {
        lua_pop(l, 1);
        pushRuleMember(l, key, mapperClass);
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, 1, 2);
    }
    return 1;
}

int getPatternForResult(lua_State* l)
{
    const auto index = static_cast<const RuleKey*>(luaL_checkudata(l, 1, mapperClass))->index;
    const auto item = checkScriptItemName(l, 2);
    auto* recipes = activeCraftRecipes();
    const auto candidates = recipes ? recipes->mapperInputs(storedName(l), index, item) : std::nullopt;
    if (candidates)
        pushItemChoices(l, *candidates);
    else
        lua_pushnil(l);
    return 1;
}

template<CraftRecipeSide Side> int recipeRules(lua_State* l)
{
    luaL_checkudata(l, 1, recipeClass);
    constexpr int index = 2 + static_cast<int>(Side);
    if (lua_getiuservalue(l, 1, index) != LUA_TNIL)
        return 1;
    lua_pop(l, 1);
    new (lua_newuserdatauv(l, sizeof(CraftRecipeSide), 2)) CraftRecipeSide(Side);
    luaL_setmetatable(l, rulesClass);
    lua_getiuservalue(l, 1, 1);
    lua_setiuservalue(l, -2, 1);
    lua_newtable(l);
    lua_setiuservalue(l, -2, 2);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, index);
    return 1;
}
}

void exposeCraftRecipe(lua_State* l, LuaInventory& inventory)
{
    const luaL_Reg quantities[] = {
        {"getAmount", ruleValue<&CraftRecipeRule::amount>},
        {"getMaxAmount", ruleValue<&CraftRecipeRule::maximum>},
        {"getIntAmount", ruleValue<&CraftRecipeRule::amount, true>},
        {"getIntMaxAmount", ruleValue<&CraftRecipeRule::maximum, true>},
        {nullptr, nullptr},
    };
    const luaL_Reg inputs[] = {
        {"getPossibleInputItems", possibleItems},
        {"isItemCount", ruleValue<&CraftRecipeRule::itemCount>},
        {"isKeep", ruleValue<&CraftRecipeRule::keep>},
        {"isDestroy", ruleValue<&CraftRecipeRule::destroy>},
        {"isTool", ruleValue<&CraftRecipeRule::tool>},
        {"isAcceptsAnyItem", ruleValue<&CraftRecipeRule::acceptsAnyItem>},
        {nullptr, nullptr},
    };
    const luaL_Reg outputs[] = {{"getPossibleResultItems", possibleItems}, {"getOutputMapper", getOutputMapper},
        {nullptr, nullptr}};
    const luaL_Reg mapperMethods[] = {{"getPatternForResult", getPatternForResult}, {nullptr, nullptr}};
    const auto expose = [&](const char* name, const char* protectedName, const luaL_Reg* methods, bool withQuantities) {
        luaL_newmetatable(l, name);
        if (withQuantities)
            luaL_setfuncs(l, quantities, 0);
        luaL_setfuncs(l, methods, 0);
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushstring(l, protectedName);
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);
    };
    expose(inputClass, "InputScript", inputs, true);
    expose(outputClass, "OutputScript", outputs, true);
    expose(mapperClass, "OutputMapper", mapperMethods, false);
    if (fiveAcLayout()) {
        const luaL_Reg craftingDataMethods[] = {
            {"getRecipe", craftRecipeDataProperty<1>},
            {"getAllConsumedItems", craftRecipeDataProperty<2>},
            {"getAllCreatedItems", craftRecipeDataProperty<3>},
            {nullptr, nullptr},
        };
        expose(craftRecipeDataClass, "CraftRecipeData", craftingDataMethods, false);
    }

    const luaL_Reg skillMethods[] = {
        {"getPerk", requiredPerk}, {"getLevel", requiredLevel}, {nullptr, nullptr},
    };
    luaL_newmetatable(l, skillClass);
    luaL_setfuncs(l, skillMethods, 0);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "CraftRecipe.RequiredSkill");
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);

    const luaL_Reg ruleMethods[] = {
        {"clear", clearRules}, {"size", ruleCount<false>}, {"isEmpty", ruleCount<true>}, {"get", getRule}, {nullptr, nullptr},
    };
    luaL_newmetatable(l, rulesClass);
    luaL_setfuncs(l, ruleMethods, 0);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "CraftRecipeRules");
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);

    const luaL_Reg methods[] = {
        {"getName", recipeProperty<&CraftRecipeInfo::name>},
        {"getCategory", recipeProperty<&CraftRecipeInfo::category>},
        {"getTime", recipeProperty<&CraftRecipeInfo::time>},
        {"getInputCount", recipeProperty<&CraftRecipeInfo::inputCount>},
        {"getOutputCount", recipeProperty<&CraftRecipeInfo::outputCount>},
        {"getRequiredSkillCount", requiredSkillCount},
        {"getRequiredSkill", requiredSkill},
        {"addRequiredSkill", addRequiredSkill},
        {"getInputs", recipeRules<CraftRecipeSide::Inputs>},
        {"getOutputs", recipeRules<CraftRecipeSide::Outputs>},
        {"canCraft", craftRequest<false>},
        {"queueCraft", craftRequest<true>},
        {"maxCrafts", maxCrafts},
        {"queueCrafts", queueCrafts},
        {"queueCraftForItem", queueCraftForItem},
        {"Load", loadRecipe}, {nullptr, nullptr},
    };
    luaL_newmetatable(l, recipeClass);
    luaL_setfuncs(l, methods, 0);
    if (ef4Layout()) {
        lua_pushcfunction(l, queueTrackedCrafts);
        lua_setfield(l, -2, "queueTrackedCrafts");
    }
    lua_pushlightuserdata(l, &inventory);
    lua_pushcclosure(l, previewInputs, 1);
    lua_setfield(l, -2, "previewInputs");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "CraftRecipe");
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);

    // Expose CraftRecipeManager so ISInventoryPaneContextMenu can list B42 handcraft recipes (e.g. Open Box of Ammo).
    lua_newtable(l);
    lua_pushcfunction(l, [](lua_State* state) {
        pushArrayList(state);
        auto* recipes = activeCraftRecipes();
        if (!recipes || lua_isnoneornil(state, 1))
            return 1;
        std::string fullType;
        std::string shortType;
        if (lua_isstring(state, 1)) {
            fullType = lua_tostring(state, 1);
        } else {
            lua_getfield(state, 1, "getFullType");
            if (lua_isfunction(state, -1)) {
                lua_pushvalue(state, 1);
                if (lua_pcall(state, 1, 1, 0) == LUA_OK && lua_isstring(state, -1))
                    fullType = lua_tostring(state, -1);
                lua_pop(state, 1);
            } else {
                lua_pop(state, 1);
            }
        }
        if (fullType.empty())
            return 1;
        const auto dot = fullType.find('.');
        shortType = dot != std::string::npos ? fullType.substr(dot + 1) : fullType;
        for (const auto& name : recipes->names()) {
            const auto info = recipes->find(name);
            if (!info || info->inputCount <= 0)
                continue;
            bool matched = false;
            for (int i = 0; i < info->inputCount && !matched; ++i) {
                const auto r = recipes->rule(name, CraftRecipeSide::Inputs, static_cast<size_t>(i), true);
                if (!r) continue;
                for (const auto& cand : r->items) {
                    if (cand == fullType || cand == shortType) {
                        matched = true;
                        break;
                    }
                }
            }
            if (matched) {
                pushRecipe(state, name);
                appendArrayList(state, -2, -1);
                lua_pop(state, 1);
            }
        }
        return 1;
    });
    lua_setfield(l, -2, "getUniqueRecipeItems");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
    lua_setfield(l, -2, "isValidRecipeForCharacter");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
    lua_setfield(l, -2, "hasPlayerLearned");
    lua_setglobal(l, "CraftRecipeManager");
}

void addCraftRecipeLookup(lua_State* l)
{
    lua_pushcfunction(l, findRecipe);
    lua_setfield(l, -2, "getCraftRecipe");
    lua_pushcfunction(l, allRecipes);
    lua_setfield(l, -2, "getAllCraftRecipes");
    if (ef4Layout()) {
        lua_pushcfunction(l, craftOutcomes);
        lua_setfield(l, -2, "getNativeCraftOutcomes");
        lua_pushcfunction(l, craftOutcomeForTicket);
        lua_setfield(l, -2, "getNativeCraftOutcomeForTicket");
        lua_pushcfunction(l, craftOutcomeItems);
        lua_setfield(l, -2, "getNativeCraftOutcomeItems");
    }
}

void dispatchDryingRecipeCallbacks(lua_State* l, LuaInventory& inventory, const LuaCraftCallbackRunner& run)
{
    if (!fiveAcLayout() || !run)
        return;
    for (const auto& completed : takeDryingCraftCompletions(worldSaveState().revision)) {
        const auto top = lua_gettop(l);
        if (!pushRecipeCallback(l, "OnCreate", completed.onCreate)) {
            noteLoad("recipe", completed.recipe.c_str(), false, "drying OnCreate callback is unavailable");
            lua_settop(l, top);
            continue;
        }
        const auto source = recipeCallbackSource(l, completed.recipe);

        if (!pushCompletedRecipeData(l, inventory, completed.recipe, completed.consumed, completed.created)) {
            noteLoad("recipe", source.c_str(), false, "drying output left the native world before its callback");
            lua_settop(l, top);
            continue;
        }
        lua_pushnil(l); // Drying completes in the world simulation without an acting character.
        if (run(l, 2, 0, source.c_str()) != LUA_OK) {
            const auto* error = lua_tostring(l, -1);
            noteLoad("recipe", source.c_str(), false, error ? error : "drying OnCreate callback failed");
        } else {
            const auto detail = completed.recipe + " at " + std::to_string(completed.square[0]) + " " +
                std::to_string(completed.square[1]) + " " + std::to_string(completed.square[2]) +
                " held " + std::to_string(completed.heldContainer);
            log("Applied native drying OnCreate", detail.c_str());
        }
        lua_settop(l, top);
    }
}

void dispatchHandcraftRecipeCallbacks(lua_State* l, LuaInventory& inventory, int character,
    const LuaCraftCallbackRunner& run)
{
    if (!fiveAcLayout() || !run || lua_isnoneornil(l, character))
        return;
    character = lua_absindex(l, character);
    for (const auto& completed : takeHandcraftCompletions(worldSaveState().revision)) {
        const auto top = lua_gettop(l);
        if (!pushRecipeCallback(l, "OnCreate", completed.onCreate)) {
            noteLoad("recipe", completed.recipe.c_str(), false, "handcraft OnCreate callback is unavailable");
            lua_settop(l, top);
            continue;
        }
        const auto source = recipeCallbackSource(l, completed.recipe);
        if (!pushCompletedRecipeData(l, inventory, completed.recipe, completed.consumed, completed.created)) {
            noteLoad("recipe", source.c_str(), false, "handcraft output left the native world before its callback");
            lua_settop(l, top);
            continue;
        }
        lua_pushvalue(l, character);
        if (run(l, 2, 0, source.c_str()) != LUA_OK) {
            const auto* error = lua_tostring(l, -1);
            noteLoad("recipe", source.c_str(), false, error ? error : "handcraft OnCreate callback failed");
        } else {
            log("Applied native handcraft OnCreate", completed.recipe.c_str());
        }
        lua_settop(l, top);
    }
}

bool runDryingRecipeTest(lua_State* l, LuaInventory& inventory, const DryingCraftTest& selected, int character,
    const LuaCraftCallbackRunner& run)
{
    if (!run || selected.inputs.empty())
        return false;
    character = lua_absindex(l, character);
    const auto top = lua_gettop(l);
    if (!pushRecipeCallback(l, "OnTest", selected.callback)) {
        noteLoad("recipe", selected.recipe.c_str(), false, "drying OnTest callback is unavailable");
        lua_settop(l, top);
        return false;
    }
    const auto source = recipeCallbackSource(l, selected.recipe);
    const auto callback = lua_gettop(l);
    for (const auto id : selected.inputs) {
        lua_pushvalue(l, callback);
        inventory.pushItemById(l, id);
        if (lua_isnil(l, -1)) {
            noteLoad("recipe", source.c_str(), false, "drying OnTest item is no longer available");
            lua_settop(l, top);
            return false;
        }
        lua_pushvalue(l, character);
        if (run(l, 2, 1, source.c_str()) != LUA_OK) {
            const auto* error = lua_tostring(l, -1);
            noteLoad("recipe", source.c_str(), false, error ? error : "drying OnTest callback failed");
            lua_settop(l, top);
            return false;
        }
        const bool boolean = lua_isboolean(l, -1);
        const bool accepted = boolean && lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        if (!accepted) {
            if (boolean)
                log("Refused native drying OnTest", selected.recipe.c_str());
            lua_settop(l, top);
            return false;
        }
    }
    log("Accepted native drying OnTest", selected.recipe.c_str());
    lua_settop(l, top);
    return true;
}
}

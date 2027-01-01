#include "lua_traits.hpp"
#include "actor_status.hpp"
#include "lua_array_list.hpp"
#include "lua_registries.hpp"
#include "mod_profiler.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace pzre {
namespace {
constexpr char traitsClass[] = "pzre.CharacterTraits";
constexpr char definitionClass[] = "pzre.CharacterTraitDefinition";
char exclusiveTraitsKey;
constexpr int traitsUserValue = 4;
constexpr uintptr_t playerTraitMask = 0xac60;
constexpr uintptr_t traitDefinitionSlice = 0x2c550e8;
constexpr uintptr_t fiveAcTraitDefinitionSlice = 0xf43000;
constexpr uintptr_t f95TraitDefinitionSlice = 0x11a87d8;
constexpr uintptr_t f95PlayerTraitMask = 0xba6a38;
constexpr FamilyRva familyTraitDefinitionSlice{0x2f5cd30, 0x2c7b5f0, 0x12456a0, 0x2f25b00, 0x2faf090};

using TraitMask = std::array<uint64_t, 4>;
constexpr size_t maxTraits = sizeof(TraitMask) * 8;

template<class T>
struct Slice {
    const T* data;
    int64_t size;
};

struct TraitDefinition {
    Slice<char> key;
    int8_t cost;
    uint8_t professionOnly;
    unsigned char padding[6];
    Slice<char> icon;
    unsigned char grants[0x70];
    Slice<char> title;
    Slice<char> description;
};
static_assert(offsetof(TraitDefinition, icon) == 0x18 && offsetof(TraitDefinition, title) == 0x98);
static_assert(sizeof(TraitDefinition) == 0xb8);

std::string_view nativeString(const Slice<char>& value) noexcept
{
    if (value.size <= 0 || value.size > 4096 || !readable(value.data, static_cast<size_t>(value.size)))
        return {};
    return {value.data, static_cast<size_t>(value.size)};
}

Slice<TraitDefinition> definitions(const unsigned char* image) noexcept
{
    if (!image)
        return {};
    Slice<TraitDefinition> list{};
    const auto offset = eightELayout() ? familyTraitDefinitionSlice.current() : f95Layout() ? f95TraitDefinitionSlice :
        fiveAcLayout() ? fiveAcTraitDefinitionSlice : traitDefinitionSlice;
    const auto* address = image + offset;
    if (!readable(address, sizeof list))
        return {};
    std::memcpy(&list, address, sizeof list);
    if (list.size <= 0 || list.size > static_cast<int64_t>(maxTraits) ||
        !readable(list.data, static_cast<size_t>(list.size) * sizeof(TraitDefinition)))
        return {};
    return list;
}

uintptr_t activeTraitOffset() noexcept
{
    if (eightELayout())
        return familyPlayerRva.current() + playerTraitMask;
    if (f95Layout())
        return f95PlayerTraitMask;
    return (fiveAcLayout() ? fiveAcPlayerRva : deb8PlayerRva) + playerTraitMask;
}

TraitMask activeTraits(const unsigned char* image) noexcept
{
    TraitMask mask{};
    const auto* native = image + activeTraitOffset();
    if (readable(native, sizeof mask))
        std::memcpy(&mask, native, sizeof mask);
    return mask;
}

bool hasBit(const TraitMask& mask, size_t index) noexcept
{
    return (mask[index / 64] & (uint64_t{1} << (index % 64))) != 0;
}

std::string_view nativeId(std::string_view id) noexcept
{
    // Stock registers these two with spaces. The fork bakes them with underscores.
    if (id == "base:very underweight") return "base:very_underweight";
    if (id == "base:out of shape") return "base:out_of_shape";
    return id;
}

const TraitDefinition* findDefinition(const Slice<TraitDefinition>& list, std::string_view id) noexcept
{
    const ReadableScope reads;
    id = nativeId(id);
    for (int64_t i = 0; i < list.size; ++i) {
        const auto key = nativeString(list.data[i].key);
        if (key == id || (id.substr(0, 5) == "base:" && key == id.substr(5)))
            return list.data + i;
    }
    return nullptr;
}

enum class DefinitionField { Trait, Cost, Profession, Title, Description, Texture };

int definitionField(lua_State* l)
{
    luaL_checkudata(l, 1, definitionClass);
    lua_getiuservalue(l, 1, 1);
    const auto field = static_cast<DefinitionField>(lua_tointeger(l, lua_upvalueindex(1)));
    if (field == DefinitionField::Trait)
        return 1;

    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto id = checkCharacterTrait(l, -1);
    // Copy every native value under one scope so definitions(), the
    // findDefinition scan and the final field string share VirtualQuery
    // results. The scope closes before any Lua push/call below, so a Lua
    // longjmp can never skip its destructor.
    bool found = false;
    lua_Integer cost = 0;
    bool professionOnly = false;
    std::string text;
    {
        const ReadableScope reads;
        const auto* row = findDefinition(definitions(image), id);
        if (row) {
            found = true;
            cost = row->cost;
            professionOnly = row->professionOnly != 0;
            if (field == DefinitionField::Title)
                text.assign(nativeString(row->title));
            else if (field == DefinitionField::Description)
                text.assign(nativeString(row->description));
            else if (field == DefinitionField::Texture)
                text.assign(nativeString(row->icon));
        }
    }
    if (!found) {
        lua_pushnil(l);
        return 1;
    }
    switch (field) {
    case DefinitionField::Trait: break;
    case DefinitionField::Cost: lua_pushinteger(l, cost); break;
    case DefinitionField::Profession: lua_pushboolean(l, professionOnly); break;
    case DefinitionField::Title:
    case DefinitionField::Description:
        lua_pushlstring(l, text.data(), text.size());
        break;
    case DefinitionField::Texture: {
        if (text.empty()) {
            lua_pushnil(l);
            break;
        }
        const auto asset = std::string("media/ui/Traits/").append(text).append(".png");
        lua_getglobal(l, "getTexture");
        lua_pushlstring(l, asset.data(), asset.size());
        lua_call(l, 1, 1);
        break;
    }
    }
    return 1;
}

int getDefinition(lua_State* l)
{
    if (lua_isnoneornil(l, 1)) {
        lua_pushnil(l);
        return 1;
    }
    const auto id = checkCharacterTrait(l, 1);
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!findDefinition(definitions(image), id)) {
        lua_pushnil(l);
        return 1;
    }
    luaL_getmetatable(l, definitionClass);
    lua_getfield(l, -1, "__definitions");
    lua_pushvalue(l, 1);
    if (lua_rawget(l, -2) == LUA_TNIL) {
        lua_pop(l, 1);
        lua_newuserdatauv(l, 0, 1);
        luaL_setmetatable(l, definitionClass);
        lua_pushvalue(l, 1);
        lua_setiuservalue(l, -2, 1);
        lua_pushvalue(l, 1);
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    return 1;
}
}

void LuaTraits::loadProfessions(const std::filesystem::path& file)
{
    professions.clear();
    professionRecipes.clear();
    traitRecipes.clear();
    std::ifstream input(file);
    std::string line;
    while (std::getline(input, line)) {
        const bool occupation = line.compare(0, 11, "profession ") == 0;
        if (!occupation && line.compare(0, 6, "trait ") != 0) continue;
        const size_t begin = occupation ? 11 : 6;
        const auto end = line.find(' ', begin);
        if (end == std::string::npos || end == begin || (occupation && professions.size() == 256)) {
            if (occupation) {
                professions.clear();
                break;
            }
            continue;
        }
        const auto key = line.substr(begin, end - begin);
        if (occupation) professions.push_back(key);
        // The last token before the translated label is the recipe list.
        const auto label = line.find(" | ", end);
        if (label == std::string::npos) continue;
        const auto start = line.rfind(' ', label - 1) + 1;
        if (start > end && start < label && line[start] != '-')
            (occupation ? professionRecipes : traitRecipes)[key] = line.substr(start, label - start);
    }
}

int LuaTraits::pushSkillRecipes(lua_State* l) const
{
    // Collect the recipe strings under one scope first: definitions(),
    // activeTraits() and every per-trait nativeString() then share
    // VirtualQuery results instead of querying per trait. No Lua call
    // happens while the scope is alive.
    std::vector<std::string> recipes;
    if (image && eightELayout()) {
        // Braced so the scope always closes before the Lua table is built:
        // a Lua allocation error must not longjmp past ~ReadableScope.
        const ReadableScope reads;
        const auto append = [&](const auto& lookup, std::string_view name) {
            if (const auto it = lookup.find(name); it != lookup.end())
                recipes.push_back(it->second);
        };
        const auto* slot = image + activeTraitOffset() + sizeof(TraitMask);
        if (readable(slot, 1) && *slot < professions.size())
            append(professionRecipes, professions[*slot]);
        const auto list = definitions(image);
        const auto mask = activeTraits(image);
        for (int64_t i = 0; i < list.size; ++i)
            if (hasBit(mask, static_cast<size_t>(i)))
                append(traitRecipes, nativeString(list.data[i].key));
    }
    lua_newtable(l);
    int index = 0;
    for (const auto& recipe : recipes) {
        lua_pushstring(l, recipe.c_str());
        lua_rawseti(l, -2, ++index);
    }
    return 1;
}

int LuaTraits::pushProfessionId(lua_State* l) const
{
    // December Skills.profession is the u8 immediately after Skills.traits.
    // The fork assigns indices in data/skills/skills.txt order.
    if (image && eightELayout()) {
        const auto* slot = image + activeTraitOffset() + sizeof(TraitMask);
        if (readable(slot, 1) && *slot < professions.size()) {
            lua_pushstring(l, professions[*slot].c_str());
            return 1;
        }
    }
    lua_pushnil(l);
    return 1;
}

void LuaTraits::expose(lua_State* l)
{
    luaL_newmetatable(l, traitsClass);
    lua_pushliteral(l, "CharacterTraits");
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    for (const luaL_Reg entry : {luaL_Reg{"getKnownTraits", knownTraits}, luaL_Reg{"get", hasTrait},
            luaL_Reg{"add", addTrait}}) {
        lua_pushlightuserdata(l, this);
        lua_pushcclosure(l, entry.func, 1);
        lua_setfield(l, -2, entry.name);
    }
    lua_pop(l, 1);

    luaL_newmetatable(l, definitionClass);
    lua_pushliteral(l, "CharacterTraitDefinition");
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_newtable(l);
    lua_setfield(l, -2, "__definitions");
    constexpr std::pair<const char*, DefinitionField> methods[] = {
        {"getTrait", DefinitionField::Trait}, {"getCost", DefinitionField::Cost},
        {"isFree", DefinitionField::Profession}, {"getLabel", DefinitionField::Title},
        {"getDescription", DefinitionField::Description}, {"getTexture", DefinitionField::Texture},
    };
    for (const auto& [name, field] : methods) {
        lua_pushinteger(l, static_cast<int>(field));
        lua_pushcclosure(l, definitionField, 1);
        lua_setfield(l, -2, name);
    }
    lua_pushcfunction(l, mutuallyExclusiveTraits);
    lua_setfield(l, -2, "getMutuallyExclusiveTraits");
    lua_pop(l, 1);
    lua_newtable(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &exclusiveTraitsKey);
    lua_newtable(l);
    lua_pushcfunction(l, getDefinition);
    lua_setfield(l, -2, "getCharacterTraitDefinition");
    lua_setglobal(l, "CharacterTraitDefinition");
}

void LuaTraits::beginFrame(const unsigned char* base, int64_t playerGeneration) noexcept
{
    image = base;
    generation = playerGeneration;
    indexed = false;
}

size_t LuaTraits::traitIndex(std::string_view id) const
{
    if (!image) return maxTraits;
    if (!indexed) {
        // Copy bounded keys while the game thread is parked. Never retain
        // a view into the fork heap or grow the index on a mod-defined miss.
        const ReadableScope reads;
        const auto list = definitions(image);
        traitIndices.clear();
        for (int64_t i = 0; i < list.size; ++i) {
            const auto key = nativeString(list.data[i].key);
            if (!key.empty())
                traitIndices.emplace(key, static_cast<size_t>(i));
        }
        indexed = true;
    }
    id = nativeId(id);
    const auto exact = traitIndices.find(id);
    size_t index = exact == traitIndices.end() ? maxTraits : exact->second;
    if (id.substr(0, 5) == "base:") {
        const auto bare = traitIndices.find(id.substr(5));
        if (bare != traitIndices.end() && bare->second < index)
            index = bare->second;
    }
    return index;
}

int LuaTraits::pushPlayerTraits(lua_State* l) const
{
    if (lua_getiuservalue(l, 1, traitsUserValue) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    auto* stamp = static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 0));
    *stamp = generation;
    luaL_setmetatable(l, traitsClass);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, traitsUserValue);
    return 1;
}

const LuaTraits& LuaTraits::checkActive(lua_State* l)
{
    const auto& api = *static_cast<const LuaTraits*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto stamp = *static_cast<const int64_t*>(luaL_checkudata(l, 1, traitsClass));
    if (!api.image || stamp != api.generation)
        luaL_error(l, "Trait list requires the active player");
    return api;
}

int LuaTraits::knownTraits(lua_State* l)
{
    const auto& api = checkActive(l);
    // Copy the active trait ids under one scope first: definitions(),
    // activeTraits() and every per-trait nativeString() then share
    // VirtualQuery results instead of querying per trait. The scope
    // closes before pushArrayList/pushCharacterTrait touch Lua, so a
    // Lua longjmp can never skip its destructor.
    std::vector<std::string> known;
    {
        const ReadableScope reads;
        const auto list = definitions(api.image);
        const auto mask = activeTraits(api.image);
        for (int64_t i = 0; i < list.size; ++i) {
            if (!hasBit(mask, static_cast<size_t>(i)))
                continue;
            const auto key = nativeString(list.data[i].key);
            if (key.empty())
                continue;
            if (key.find(':') == std::string_view::npos)
                known.emplace_back("base:").append(key);
            else
                known.emplace_back(key);
        }
    }
    pushArrayList(l);
    for (const auto& key : known) {
        pushCharacterTrait(l, key);
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    return 1;
}

int LuaTraits::addTrait(lua_State* l)
{
    const auto& api = checkActive(l);
    if (lua_isnoneornil(l, 2))
        return 0;
    const auto id = checkCharacterTrait(l, 2);
    const auto index = api.traitIndex(id);
    if (index == maxTraits)
        return 0;
    auto mask = activeTraits(api.image);
    mask[index / 64] |= uint64_t{1} << (index % 64);
    auto* native = const_cast<unsigned char*>(api.image) + activeTraitOffset();
    if (readable(native, sizeof mask, true))
        std::memcpy(native, mask.data(), sizeof mask);
    return 0;
}

int LuaTraits::mutuallyExclusiveTraits(lua_State* l)
{
    luaL_checkudata(l, 1, definitionClass);
    lua_getiuservalue(l, 1, 1);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &exclusiveTraitsKey);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &exclusiveTraitsKey);
    }
    lua_pushvalue(l, -2);
    lua_rawget(l, -2);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        pushArrayList(l);
        lua_pushvalue(l, -3);
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    return 1;
}

int LuaTraits::hasTrait(lua_State* l)
{
    return checkActive(l).pushPlayerHasTrait(l);
}

int LuaTraits::pushPlayerHasTrait(lua_State* l) const
{
    const auto id = checkCharacterTrait(l, 2);
    if (modApiCounts) ++modApiCounts->traits;
    const auto index = traitIndex(id);
    lua_pushboolean(l, index != maxTraits && hasBit(activeTraits(image), index));
    return 1;
}
}

#include "lua_item_visuals.hpp"
#include "lua_registries.hpp"
#include "lua_inventory.hpp"
#include "lua_array_list.hpp"
#include "lua_script_item.hpp"
#include "lua_wardrobe.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <new>

namespace pzre {
namespace {
constexpr char clothingClass[] = "pzre.ClothingItem";
constexpr char visualClass[] = "pzre.ItemVisual";
constexpr char detachedClass[] = "pzre.DetachedInventoryItem";
char itemsKey;
char clothingIdsKey;
char clothingNamesKey;

struct LuaVisual {
    ZombieGarment garment;
    int32_t baseChoice = -1;
    int32_t modelChoice = -1;
};

const ItemEdits& definitions(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &itemsKey);
    const auto& result = *static_cast<const ItemEdits*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    return result;
}

void pushText(lua_State* l, std::string_view text)
{
    if (text.empty())
        lua_pushnil(l);
    else
        lua_pushlstring(l, text.data(), text.size());
}

void pushAsset(lua_State* l, int16_t id)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &clothingIdsKey);
    lua_rawgeti(l, -1, id);
    lua_remove(l, -2);
}

void pushAsset(lua_State* l, std::string_view name)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &clothingNamesKey);
    pushText(l, name);
    lua_rawget(l, -2);
    lua_remove(l, -2);
}

const WardrobeItem* visualAsset(lua_State* l, int index)
{
    lua_getiuservalue(l, index, 1);
    const auto* item = static_cast<const WardrobeItem*>(luaL_testudata(l, -1, clothingClass));
    lua_pop(l, 1);
    return item;
}

bool isHat(const WardrobeItem& item)
{
    return !item.hatCategory.empty() && item.hatCategory != "-" && item.hatCategory != "nobeard";
}

int clothingReady(lua_State* l)
{
    const auto& item = *static_cast<WardrobeItem*>(luaL_checkudata(l, 1, clothingClass));
    lua_pushboolean(l, deb8WardrobeItemReady(item.id, item.name));
    return 1;
}

int clothingHat(lua_State* l)
{
    lua_pushboolean(l, isHat(*static_cast<WardrobeItem*>(luaL_checkudata(l, 1, clothingClass))));
    return 1;
}

int clothingTextures(lua_State* l)
{
    const auto& item = *static_cast<WardrobeItem*>(luaL_checkudata(l, 1, clothingClass));
    const auto& variants = lua_tointeger(l, lua_upvalueindex(1)) != 0 ? item.modelTextures : item.baseTextures;
    pushArrayList(l);
    for (const auto texture : variants) {
        if (texture < 0)
            lua_pushnil(l);
        else
            pushWardrobeTexture(l, static_cast<uint16_t>(texture));
        appendArrayList(l, -2, -1);
        lua_pop(l, 1);
    }
    return 1;
}

int32_t choiceForTexture(const std::vector<int32_t>& options, int32_t texture)
{
    const auto found = std::find(options.begin(), options.end(), texture);
    return found == options.end() ? -1 : static_cast<int32_t>(found - options.begin());
}

void pushVisual(lua_State* l, const ZombieGarment& garment, int asset, std::string_view canonical)
{
    asset = lua_absindex(l, asset);
    auto* visual = static_cast<LuaVisual*>(lua_newuserdatauv(l, sizeof(LuaVisual), 3));
    new (visual) LuaVisual{garment};
    luaL_setmetatable(l, visualClass);
    if (const auto* item = static_cast<const WardrobeItem*>(luaL_testudata(l, asset, clothingClass))) {
        visual->baseChoice = choiceForTexture(item->baseTextures, garment.baseTexture);
        visual->modelChoice = choiceForTexture(item->modelTextures, garment.modelTexture);
    }
    lua_pushvalue(l, asset);
    lua_setiuservalue(l, -2, 1);
    if (!canonical.empty()) {
        pushScriptItem(l, canonical);
        lua_setiuservalue(l, -2, 2);
    }
}

int visualValue(lua_State* l)
{
    luaL_checkudata(l, 1, visualClass);
    lua_getiuservalue(l, 1, static_cast<int>(lua_tointeger(l, lua_upvalueindex(1))));
    return 1;
}

int callScript(lua_State* l, const char* method)
{
    if (!lua_isuserdata(l, -1))
        return 1;
    lua_getfield(l, -1, method);
    lua_insert(l, -2);
    lua_call(l, 1, 1);
    return 1;
}

int visualType(lua_State* l)
{
    luaL_checkudata(l, 1, visualClass);
    lua_getiuservalue(l, 1, 2);
    return callScript(l, "getFullName");
}

int copyVisual(lua_State* l)
{
    auto& target = *static_cast<LuaVisual*>(luaL_checkudata(l, 1, visualClass));
    target = *static_cast<LuaVisual*>(luaL_checkudata(l, 2, visualClass));
    for (int index = 1; index <= 2; ++index) {
        lua_getiuservalue(l, 2, index);
        lua_setiuservalue(l, 1, index);
    }
    return 0;
}

int setVisualType(lua_State* l)
{
    luaL_checkudata(l, 1, visualClass);
    const auto id = definitions(l).name(luaL_checkstring(l, 2));
    if (!id) return luaL_argerror(l, 2, "unknown visual item");
    pushInventoryVisual(l, *id);
    if (lua_isnil(l, -1)) return luaL_argerror(l, 2, "missing clothing asset");
    lua_replace(l, 2);
    return copyVisual(l);
}

int visualTexture(lua_State* l)
{
    auto& visual = *static_cast<LuaVisual*>(luaL_checkudata(l, 1, visualClass));
    const int operation = static_cast<int>(lua_tointeger(l, lua_upvalueindex(1)));
    const bool model = (operation & 1) != 0;
    auto& choice = model ? visual.modelChoice : visual.baseChoice;
    auto& texture = model ? visual.garment.modelTexture : visual.garment.baseTexture;
    const auto* asset = visualAsset(l, 1);
    const auto* variants = asset ? &(model ? asset->modelTextures : asset->baseTextures) : nullptr;
    if (operation & 2) {
        const auto requested = luaL_checkinteger(l, 2);
        // A model may have a texture but no body layer (or vice versa).
        if (requested == -1 || (requested == 0 && variants && variants->empty())) {
            choice = texture = -1;
        } else {
            luaL_argcheck(l, requested >= 0 && variants && requested < static_cast<lua_Integer>(variants->size()), 2,
                "clothing texture index is outside the baked choices");
            choice = static_cast<int32_t>(requested);
            texture = (*variants)[choice];
        }
        return 0;
    }
    if (lua_isnoneornil(l, 2)) {
        lua_pushinteger(l, choice);
    } else {
        luaL_checkudata(l, 2, clothingClass);
        if (choice < 0 && variants && !variants->empty()) {
            choice = 0;
            texture = variants->front();
        }
        if (texture >= 0)
            pushWardrobeTexture(l, static_cast<uint16_t>(texture));
        else
            lua_pushnil(l);
    }
    return 1;
}

int visualTint(lua_State* l)
{
    auto& tint = static_cast<LuaVisual*>(luaL_checkudata(l, 1, visualClass))->garment.tint;
    if (lua_tointeger(l, lua_upvalueindex(1)) != 0) {
        luaL_checktype(l, 2, LUA_TTABLE);
        std::array<float, 3> color{};
        constexpr const char* fields[] = {"r", "g", "b"};
        for (size_t component = 0; component < color.size(); ++component) {
            lua_getfield(l, 2, fields[component]);
            const auto value = luaL_checknumber(l, -1);
            luaL_argcheck(l, std::isfinite(value), 2, "tint components must be finite");
            color[component] = static_cast<float>(std::clamp(value, 0., 1.));
            lua_pop(l, 1);
        }
        tint = color;
        return 0;
    }
    pushImmutableColor(l, tint);
    return 1;
}

int findHat(lua_State* l)
{
    const size_t length = arrayListSize(l, 1);
    lua_getiuservalue(l, 1, 1);
    for (size_t index = 1; index <= length; ++index) {
        lua_rawgeti(l, -1, static_cast<lua_Integer>(index));
        if (luaL_testudata(l, -1, visualClass)) {
            const auto* asset = visualAsset(l, lua_gettop(l));
            if (asset && isHat(*asset))
                return 1;
        }
        lua_pop(l, 1);
    }
    lua_pushnil(l);
    return 1;
}

enum DetachedProperty { Script, Category, Weapon, Ranged, TwoHanded, Food, Condition, SetCondition, Clothing, Container, EquipSlot, ClothingAsset };

int detachedProperty(lua_State* l)
{
    const auto operation = lua_tointeger(l, lua_upvalueindex(1));
    luaL_checkudata(l, 1, detachedClass);
    lua_getiuservalue(l, 1, 1);
    const auto id = checkScriptItemName(l, -1);
    const auto& items = definitions(l);
    switch (operation) {
    case Script: return 1;
    case Clothing: lua_pushboolean(l, items.itemType(id) == "base:clothing"); break;
    case Container: lua_pushboolean(l, items.itemType(id) == "base:container"); break;
    case ClothingAsset: pushClothingAsset(l, items.clothingName(id)); break;
    case EquipSlot: {
        const auto slot = items.scriptProperty(id, "canbeequipped");
        if (slot.empty()) lua_pushnil(l);
        else pushBodyLocation(l, slot);
        break;
    }
    case Category: pushText(l, items.category(id)); break;
    case Weapon: lua_pushboolean(l, items.itemType(id) == "base:weapon"); break;
    case Ranged: lua_pushboolean(l, items.hasTag(id, "base:firearm")); break;
    case Food: lua_pushboolean(l, items.itemType(id) == "base:food"); break;
    case TwoHanded: {
        const auto value = items.scriptProperty(id, "twohandweapon");
        lua_pushboolean(l, value == "true" || value == "1");
        break;
    }
    case Condition:
        if (lua_getiuservalue(l, 1, 4) != LUA_TNUMBER)
            lua_pushnumber(l, items.scriptNumber(id, ItemNumberField::ConditionMax).value_or(0));
        break;
    case SetCondition: {
        const auto value = luaL_checkinteger(l, 2);
        const auto maximum = static_cast<lua_Integer>(items.scriptNumber(id, ItemNumberField::ConditionMax).value_or(255));
        lua_pushinteger(l, std::clamp<lua_Integer>(value, 0, maximum));
        lua_setiuservalue(l, 1, 4);
        return 0;
    }
    }
    return 1;
}

int detachedValue(lua_State* l)
{
    luaL_checkudata(l, 1, detachedClass);
    const auto* method = lua_tostring(l, lua_upvalueindex(1));
    lua_getiuservalue(l, 1, method ? 1 : 2);
    return method ? callScript(l, method) : 1;
}

// Calls the script item's method with the script item in place of the instanced item.
int forwardToScript(lua_State* l)
{
    const int args = lua_gettop(l);
    lua_pushvalue(l, lua_upvalueindex(1));
    lua_pushvalue(l, lua_upvalueindex(2));
    for (int index = 2; index <= args; ++index)
        lua_pushvalue(l, index);
    lua_call(l, args, LUA_MULTRET);
    return lua_gettop(l) - args;
}

// An instanced item answers its own methods first, then any getter its script item has, as stock
// InventoryItem mirrors its script's fields (getBodyLocation, getAttachmentType, getRunSpeedModifier ...).
int detachedIndex(lua_State* l)
{
    lua_getmetatable(l, 1);
    lua_pushvalue(l, 2);
    if (lua_rawget(l, -2) != LUA_TNIL)
        return 1;
    lua_pop(l, 2);
    if (lua_type(l, 2) != LUA_TSTRING || lua_getiuservalue(l, 1, 1) != LUA_TUSERDATA ||
            lua_getfield(l, -1, lua_tostring(l, 2)) != LUA_TFUNCTION) {
        lua_pushnil(l);
        return 1;
    }
    lua_insert(l, -2);
    lua_pushcclosure(l, forwardToScript, 2);
    return 1;
}

}

void pushClothingAsset(lua_State* l, std::string_view name)
{
    if (name.empty()) lua_pushnil(l);
    else pushAsset(l, name);
}

void pushInventoryVisual(lua_State* l, std::string_view canonical)
{
    pushClothingAsset(l, definitions(l).clothingName(canonical));
    const auto* asset = static_cast<const WardrobeItem*>(luaL_testudata(l, -1, clothingClass));
    if (!asset) return;
    ZombieGarment garment{};
    garment.item = asset->id;
    garment.baseTexture = asset->baseTextures.empty() ? -1 : asset->baseTextures.front();
    garment.modelTexture = asset->modelTextures.empty() ? -1 : asset->modelTextures.front();
    pushVisual(l, garment, -1, canonical);
    lua_remove(l, -2);
}

int instanceVisualItem(lua_State* l)
{
    const auto& items = definitions(l);
    const auto canonical = items.name(checkItemFactoryArgument(l, 1));
    if (!canonical) {
        lua_pushnil(l);
        return 1;
    }
    LuaInventory::newDetachedItem(l);
    const int object = lua_gettop(l);
    pushScriptItem(l, *canonical);
    lua_setiuservalue(l, object, 1);
    if (eightELayout()) {
        lua_newtable(l);
        items.applyModDefaults(l, *canonical);
        lua_setiuservalue(l, object, 3);
    }
    if (const auto clothing = items.clothingName(*canonical); !clothing.empty()) {
        pushAsset(l, clothing);
        if (const auto* asset = static_cast<const WardrobeItem*>(luaL_testudata(l, -1, clothingClass))) {
            ZombieGarment garment{};
            garment.item = asset->id;
            garment.baseTexture = asset->baseTextures.empty() ? -1 : asset->baseTextures.front();
            garment.modelTexture = asset->modelTextures.empty() ? -1 : asset->modelTextures.front();
            pushVisual(l, garment, -1, *canonical);
            lua_setiuservalue(l, object, 2);
        }
        lua_pop(l, 1);
    }
    return 1;
}

namespace {
void beginClass(lua_State* l, const char* key, const char* name)
{
    luaL_newmetatable(l, key);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
}

void method(lua_State* l, const char* name, lua_CFunction body, int operation = 0)
{
    lua_pushinteger(l, operation);
    lua_pushcclosure(l, body, 1);
    lua_setfield(l, -2, name);
}
}

void pushImmutableColor(lua_State* l, const std::array<float, 3>& color)
{
    lua_getglobal(l, "ImmutableColor");
    lua_getfield(l, -1, "new");
    lua_remove(l, -2);
    for (const auto component : color)
        lua_pushnumber(l, component);
    lua_call(l, 3, 1);
}

void exposeItemVisuals(lua_State* l, const ItemEdits& items)
{
    lua_pushlightuserdata(l, const_cast<ItemEdits*>(&items));
    lua_rawsetp(l, LUA_REGISTRYINDEX, &itemsKey);
    for (const auto* key : {&clothingIdsKey, &clothingNamesKey}) {
        lua_newtable(l);
        lua_rawsetp(l, LUA_REGISTRYINDEX, key);
    }

    beginClass(l, clothingClass, "ClothingItem");
    lua_pushcfunction(l, [](lua_State* active) {
        static_cast<WardrobeItem*>(lua_touserdata(active, 1))->~WardrobeItem();
        return 0;
    });
    lua_setfield(l, -2, "__gc");
    method(l, "isReady", clothingReady);
    method(l, "isHat", clothingHat);
    method(l, "getBaseTextures", clothingTextures);
    method(l, "getTextureChoices", clothingTextures, 1);
    lua_pop(l, 1);

    beginClass(l, visualClass, "ItemVisual");
    method(l, "getClothingItem", visualValue, 1);
    method(l, "getScriptItem", visualValue, 2);
    method(l, "getItemType", visualType);
    method(l, "setItemType", setVisualType);
    method(l, "copyFrom", copyVisual);
    if (eightELayout()) {
        method(l, "bridgeFields", [](lua_State* state) {
            luaL_checkudata(state, 1, visualClass);
            if (lua_getiuservalue(state, 1, 3) != LUA_TTABLE) {
                lua_pop(state, 1);
                lua_newtable(state);
                lua_pushvalue(state, -1);
                lua_setiuservalue(state, 1, 3);
            }
            return 1;
        });
        if (luaL_loadstring(l, R"lua(
local visual = ...
local function index(part)
    return 1 << BloodBodyPartType.ToIndex(part)
end
function visual:getHole(part)
    return (self:bridgeFields().holes or 0) & index(part) ~= 0 and 1 or 0
end
function visual:setHole(part)
    local data = self:bridgeFields()
    data.holes = (data.holes or 0) | index(part)
end
function visual:removeHole(part)
    local data = self:bridgeFields()
    data.holes = (data.holes or 0) & ~index(part)
end
function visual:getHolesNumber()
    local bits,n=self:bridgeFields().holes or 0,0
    while bits~=0 do n=n+1 bits=bits & (bits-1) end
    return n
end
function visual:getAlternateModelName() return self:bridgeFields().model end
function visual:setAlternateModelName(value) self:bridgeFields().model=value end
function visual:getClothingItemName()
    local script=self:getScriptItem()
    return self:bridgeFields().name or (script and script:getClothingItem())
end
function visual:setClothingItemName(name) self:bridgeFields().name=name end
local copy=visual.copyFrom
function visual:copyFrom(other)
    copy(self,other)
    local target,source=self:bridgeFields(),other:bridgeFields()
    target.holes,target.model,target.name=source.holes,source.model,source.name
end
)lua") != LUA_OK) lua_error(l);
        lua_pushvalue(l, -2);
        lua_call(l, 1, 0);
        lua_newtable(l);
        lua_pushcfunction(l, [](lua_State* state) {
            lua_pushnil(state);
            pushVisual(state, ZombieGarment{}, -1, {});
            return 1;
        });
        lua_setfield(l, -2, "new");
        lua_setglobal(l, "ItemVisual");
    }
    method(l, "getBaseTexture", visualTexture, 0);
    method(l, "getTextureChoice", visualTexture, 1);
    method(l, "setBaseTexture", visualTexture, 2);
    method(l, "setTextureChoice", visualTexture, 3);
    method(l, "getTint", visualTint);
    method(l, "setTint", visualTint, 1);
    lua_pop(l, 1);

    beginClass(l, detachedClass, "InventoryItem");
    if (eightELayout()) {
        method(l, "getScriptItem", detachedProperty, Script);
        method(l, "getCategory", detachedProperty, Category);
        method(l, "IsClothing", detachedProperty, Clothing);
        method(l, "IsInventoryContainer", detachedProperty, Container);
        method(l, "canBeEquipped", detachedProperty, EquipSlot);
        method(l, "getClothingItem", detachedProperty, ClothingAsset);
        method(l, "IsWeapon", detachedProperty, Weapon);
        method(l, "isWeapon", detachedProperty, Weapon);
        method(l, "isRanged", detachedProperty, Ranged);
        method(l, "isAimedFirearm", detachedProperty, Ranged);
        method(l, "isTwoHandWeapon", detachedProperty, TwoHanded);
        method(l, "isFood", detachedProperty, Food);
        method(l, "getCondition", detachedProperty, Condition);
        method(l, "setCondition", detachedProperty, SetCondition);
        method(l, "setConditionNoSound", detachedProperty, SetCondition);
    }
    method(l, "getModData", [](lua_State* current) {
        luaL_checkudata(current, 1, detachedClass);
        if (lua_getiuservalue(current, 1, 3) != LUA_TTABLE) {
            lua_pop(current, 1);
            lua_newtable(current);
            lua_pushvalue(current, -1);
            lua_setiuservalue(current, 1, 3);
        }
        return 1;
    });
    // Mods also take an instanced item's icon (InventoryItem.getTex / getTexture / getIcon) and display name.
    for (const auto& entry : {std::pair{"getType", "getName"}, {"getFullType", "getFullName"},
        {"getModule", "getModuleName"}, {"getName", "getDisplayName"}, {"getDisplayName", "getDisplayName"},
        {"getActualWeight", "getActualWeight"}, {"getWeight", "getActualWeight"}, {"getTex", "getNormalTexture"},
        {"getTexture", "getNormalTexture"}, {"getIcon", "getNormalTexture"}}) {
        lua_pushstring(l, entry.second);
        lua_pushcclosure(l, detachedValue, 1);
        lua_setfield(l, -2, entry.first);
    }
    if (eightELayout()) {
        for (const char* key : {"getBloodClothingType", "getCanHaveHoles"}) {
            lua_pushstring(l, key);
            lua_pushcclosure(l, detachedValue, 1);
            lua_setfield(l, -2, key);
        }
        lua_pushcfunction(l, [](lua_State* state) {
            luaL_checkudata(state, 1, detachedClass);
            lua_getiuservalue(state, 1, 1);
            callScript(state, "getCapacity");
            // InventoryItem defaults to -1 when its script is not a container.
            if (lua_isnil(state, -1))
                lua_pushinteger(state, -1);
            return 1;
        });
        lua_setfield(l, -2, "getMaxCapacity");
    }
    lua_pushnil(l);
    lua_pushcclosure(l, detachedValue, 1);
    lua_setfield(l, -2, "getVisual");
    lua_pushcfunction(l, detachedIndex);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    luaL_getmetatable(l, "pzre.ItemVisuals");
    method(l, "findHat", findHat);
    lua_pop(l, 1);
    lua_pushcfunction(l, instanceVisualItem);
    lua_setglobal(l, "instanceItem");
    lua_newtable(l);
    method(l, "CreateItem", instanceVisualItem);
    lua_setglobal(l, "InventoryItemFactory");
}

void registerWardrobeItem(lua_State* l, WardrobeItem item)
{
    auto& asset = *new (lua_newuserdatauv(l, sizeof(WardrobeItem), 0)) WardrobeItem(std::move(item));
    luaL_setmetatable(l, clothingClass);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &clothingIdsKey);
    lua_pushvalue(l, -2);
    lua_rawseti(l, -2, asset.id);
    lua_pop(l, 1);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &clothingNamesKey);
    lua_pushvalue(l, -2);
    lua_setfield(l, -2, asset.name.c_str());
    lua_pop(l, 2);
}

void pushItemVisuals(lua_State* l, const std::vector<ZombieGarment>& garments)
{
    pushItemVisualsList(l);
    const auto& items = definitions(l);
    for (const auto& garment : garments) {
        pushAsset(l, garment.item);
        const auto* asset = static_cast<const WardrobeItem*>(luaL_testudata(l, -1, clothingClass));
        const auto type = asset ? items.itemForClothing(asset->name) : std::string_view{};
        pushVisual(l, garment, -1, type);
        appendArrayList(l, -3, -1);
        lua_pop(l, 2);
    }
}

std::vector<ZombieGarment> readItemVisuals(lua_State* l, int list)
{
    luaL_checkudata(l, list, "pzre.ItemVisuals");
    const size_t size = arrayListSize(l, list);
    if (size > UINT8_MAX)
        luaL_error(l, "The native wardrobe accepts up to 255 items");
    lua_getiuservalue(l, list, 1);
    std::vector<ZombieGarment> results;
    results.reserve(size);
    for (size_t index = 1; index <= size; ++index) {
        lua_rawgeti(l, -1, static_cast<lua_Integer>(index));
        const auto& garment = static_cast<LuaVisual*>(luaL_checkudata(l, -1, visualClass))->garment;
        const auto* asset = visualAsset(l, lua_gettop(l));
        if (asset && !deb8WardrobeItemReady(asset->id, asset->name))
            luaL_error(l, "The clothing asset %s is still unavailable", asset->name.c_str());
        results.push_back(garment);
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
    return results;
}

void separateModeledOverlays(lua_State* l, ZombieWardrobe& wardrobe, bool female)
{
    auto& overlays = wardrobe.overlays;
    const auto first = std::remove_if(overlays.begin(), overlays.end(), [&](const ZombieGarment& garment) {
        pushAsset(l, garment.item);
        const auto* asset = static_cast<const WardrobeItem*>(luaL_testudata(l, -1, clothingClass));
        const bool modeled = asset && asset->meshes[female ? 1 : 0] >= 0;
        lua_pop(l, 1);
        if (modeled)
            wardrobe.modeledOverlays.push_back(garment);
        return modeled;
    });
    overlays.erase(first, overlays.end());
}
}

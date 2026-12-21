#include "lua_registries.hpp"
#include "lua_array_list.hpp"
#include "runtime.hpp"
#include "survivor_state.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <type_traits>

namespace pzre {
namespace {
constexpr char resourceClass[] = "pzre.ResourceLocation";
constexpr char tagClass[] = "pzre.ItemTag";
constexpr char itemTypeClass[] = "pzre.ItemType";
constexpr char ammoClass[] = "pzre.AmmoType";
constexpr char locationClass[] = "pzre.ItemBodyLocation";
constexpr char flagClass[] = "pzre.IsoFlagType";
constexpr char traitClass[] = "pzre.CharacterTrait";
constexpr char professionClass[] = "pzre.CharacterProfession";
constexpr char moodleClass[] = "pzre.MoodleType";

struct StockEntry {
    const char* field;
    const char* id;
};
#include "stock_registries.inc"
struct StockLabel {
    const char* field;
    const char* id;
    const char* label;
};
#include "stock_registry_labels.inc"
#include "stock_properties.inc"
constexpr char propertyClass[] = "pzre.IsoPropertyType";

constexpr struct ItemTypeEntry {
    const char* field;
    const char* id;
    const char* translation;
} stockItemTypes[]{
    {"ALARM_CLOCK", "base:alarmclock", "AlarmClock"},
    {"ALARM_CLOCK_CLOTHING", "base:alarmclockclothing", "AlarmClockClothing"},
    {"ANIMAL", "base:animal", "Animal"},
    {"CLOTHING", "base:clothing", "Clothing"},
    {"CONTAINER", "base:container", "Container"},
    {"DRAINABLE", "base:drainable", "Drainable"},
    {"FOOD", "base:food", "Food"},
    {"KEY", "base:key", "Key"},
    {"KEY_RING", "base:keyring", "KeyRing"},
    {"LITERATURE", "base:literature", "Literature"},
    {"MAP", "base:map", "Map"},
    {"MOVEABLE", "base:moveable", "Moveable"},
    {"NORMAL", "base:normal", "Normal"},
    {"RADIO", "base:radio", "Radio"},
    {"WEAPON", "base:weapon", "Weapon"},
    {"WEAPON_PART", "base:weaponpart", "WeaponPart"},
};

constexpr struct MoodleEntry {
    const char* field;
    const char* id;
    const char* translation;
    int nativeIndex;
} stockMoodles[]{
    {"ENDURANCE", "base:endurance", "Endurance", 0},
    {"TIRED", "base:tired", "Tired", 1},
    {"HUNGRY", "base:hungry", "Hungry", 2},
    {"PANIC", "base:panic", "Panic", 3},
    {"SICK", "base:sick", "Sick", 4},
    {"BORED", "base:bored", "Bored", 5},
    {"UNHAPPY", "base:unhappy", "Unhappy", 6},
    {"BLEEDING", "base:bleeding", "Bleeding", 7},
    {"WET", "base:wet", "Wet", 8},
    {"HAS_A_COLD", "base:hasacold", "HasACold", 9},
    {"ANGRY", "base:angry", "Angry", -1},
    {"STRESS", "base:stress", "Stress", 10},
    {"THIRST", "base:thirst", "Thirst", 11},
    {"INJURED", "base:injured", "Injured", 12},
    {"PAIN", "base:pain", "Pain", 13},
    {"HEAVY_LOAD", "base:heavyload", "HeavyLoad", 14},
    {"DRUNK", "base:drunk", "Drunk", 15},
    {"DEAD", "base:dead", "Dead", nativeDeathMoodle},
    {"ZOMBIE", "base:zombie", "Zombie", -1},
    {"HYPERTHERMIA", "base:hyperthermia", "Hyperthermia", 16},
    {"HYPOTHERMIA", "base:hypothermia", "Hypothermia", 17},
    {"WINDCHILL", "base:windchill", "Windchill", 18},
    {"CANT_SPRINT", "base:cantsprint", "CantSprint", -1},
    {"UNCOMFORTABLE", "base:uncomfortable", "Uncomfortable", -1},
    {"NOXIOUS_SMELL", "base:noxioussmell", "NoxiousSmell", 19},
    {"FOOD_EATEN", "base:foodeaten", "FoodEaten", 20},
};

std::string_view checked(lua_State* l, int index, const char* type)
{
    const auto* data = static_cast<const char*>(luaL_checkudata(l, index, type));
    return {data, lua_rawlen(l, index)};
}

std::string resourceId(lua_State* l, int index)
{
    size_t length = 0;
    const char* data = luaL_checklstring(l, index, &length);
    const std::string_view id(data, length);
    const auto colon = id.find(':');
    if (id.empty() || colon == 0 || colon == length - 1)
        luaL_argerror(l, index, "empty resource namespace or path");
    std::string value;
    if (colon == std::string_view::npos)
        value = "base:";
    value.append(id.data(), id.size());
    std::transform(value.begin(), value.end(), value.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c;
    });
    return value;
}

void push(lua_State* l, const char* type, std::string_view id, bool create)
{
    // Both spellings occur in B42 scripts. Keep one identity per trait.
    if (std::string_view(type) == traitClass) {
        if (id == "base:out_of_shape") id = "base:out of shape";
        if (id == "base:very_underweight") id = "base:very underweight";
    }
    luaL_getmetatable(l, type);
    lua_getfield(l, -1, "__entries");
    lua_pushlstring(l, id.data(), id.size());
    lua_pushvalue(l, -1);
    lua_rawget(l, -3);
    if (lua_isnil(l, -1) && create) {
        lua_pop(l, 1);
        void* data = lua_newuserdatauv(l, id.size(), 0);
        std::memcpy(data, id.data(), id.size());
        lua_pushvalue(l, -4);
        lua_setmetatable(l, -2);
        lua_pushvalue(l, -2);
        lua_pushvalue(l, -2);
        lua_rawset(l, -5);
    }
    lua_replace(l, -4);
    lua_pop(l, 2);
}

int ofResource(lua_State* l)
{
    push(l, resourceClass, resourceId(l, 1), true);
    return 1;
}

int formatResource(lua_State* l)
{
    const auto id = checked(l, 1, lua_tostring(l, lua_upvalueindex(1)));
    lua_pushlstring(l, id.data(), id.size());
    return 1;
}

template <bool Namespace>
int resourcePart(lua_State* l)
{
    const auto id = checked(l, 1, resourceClass);
    const auto colon = id.find(':');
    const auto part = Namespace ? id.substr(0, colon) : id.substr(colon + 1);
    lua_pushlstring(l, part.data(), part.size());
    return 1;
}

int registryName(lua_State* l)
{
    const auto id = checked(l, 1, lua_tostring(l, lua_upvalueindex(1)));
    const auto name = id.substr(id.find(':') + 1);
    lua_pushlstring(l, name.data(), name.size());
    return 1;
}

int translationName(lua_State* l)
{
    const char* type = lua_tostring(l, lua_upvalueindex(1));
    const auto id = checked(l, 1, type);
    luaL_getmetatable(l, type);
    lua_getfield(l, -1, "__labels");
    lua_pushvalue(l, 1);
    lua_rawget(l, -2);
    if (lua_isnil(l, -1))
        lua_pushlstring(l, id.data(), id.size());
    return 1;
}

int registerValue(lua_State* l)
{
    const auto id = resourceId(l, 1);
    if (id.compare(0, 5, "base:") == 0)
        return luaL_argerror(l, 1, "custom registrations require a mod namespace");
    const char* type = lua_tostring(l, lua_upvalueindex(1));
    if (std::string_view(type) == ammoClass)
        luaL_checkstring(l, 2);
    push(l, type, id, true);
    luaL_getmetatable(l, type);
    lua_getfield(l, -1, "__labels");
    if (lua_istable(l, -1)) {
        lua_pushvalue(l, -3);
        lua_pushvalue(l, std::string_view(type) == ammoClass ? 2 : 1);
        lua_rawset(l, -3);
    }
    lua_pop(l, 2);
    return 1;
}

int getValue(lua_State* l)
{
    const auto id = checked(l, 1, resourceClass);
    push(l, lua_tostring(l, lua_upvalueindex(1)), id, false);
    return 1;
}

void addMethod(lua_State* l, const char* name, lua_CFunction callback, const char* type)
{
    lua_pushstring(l, type);
    lua_pushcclosure(l, callback, 1);
    lua_setfield(l, -2, name);
}

void createType(lua_State* l, const char* type, const char* name)
{
    luaL_newmetatable(l, type);
    lua_newtable(l);
    lua_setfield(l, -2, "__entries");
    lua_pushstring(l, name);
    lua_setfield(l, -2, "__metatable");
    addMethod(l, "__tostring", formatResource, type);
}

int flagIndex(lua_State* l)
{
    const auto flag = checkIsoFlag(l, 1);
    const auto first = std::begin(stockIsoFlagType);
    const auto found = std::find(first, std::end(stockIsoFlagType), flag);
    lua_pushinteger(l, static_cast<lua_Integer>(found - first));
    return 1;
}

int flagFromIndex(lua_State* l)
{
    const auto index = luaL_checkinteger(l, 1);
    if (index < 0 || index >= static_cast<lua_Integer>(std::size(stockIsoFlagType)))
        return luaL_argerror(l, 1, "flag index out of bounds");
    push(l, flagClass, stockIsoFlagType[index], false);
    return 1;
}

int flagFromString(lua_State* l)
{
    const std::string_view name(luaL_checkstring(l, 1));
    push(l, flagClass, name, false);
    if (lua_isnil(l, -1))
        push(l, flagClass, "MAX", false);
    return 1;
}

void exposeIsoProperties(lua_State* l)
{
    createType(l,propertyClass,"IsoPropertyType");
    lua_newtable(l);
    addMethod(l,"getName",formatResource,propertyClass);
    lua_pushcfunction(l,[](lua_State* state) {
        const auto id=checked(state,1,propertyClass);
        lua_pushboolean(state,id==luaL_checkstring(state,2));
        return 1;
    });
    lua_setfield(l,-2,"isProperty");
    lua_setfield(l,-2,"__index");
    lua_pop(l,1);
    lua_newtable(l);
    for (const auto& entry : stockPropertyTypes) {
        push(l,propertyClass,entry.id,true);
        lua_setfield(l,-2,entry.field);
    }
    lua_pushcfunction(l,[](lua_State* state) {
        const auto* name=luaL_checkstring(state,1);
        push(state,propertyClass,name,false);
        if (lua_isnil(state,-1)) return luaL_error(state,"Unknown IsoPropertyType %s",name);
        return 1;
    });
    lua_setfield(l,-2,"lookup");
    lua_pushcfunction(l,[](lua_State* state) {
        luaL_checkstring(state,1);
        lua_pushvalue(state,1);
        return 1;
    });
    lua_setfield(l,-2,"lookupOrDefaultStr");
    lua_setglobal(l,"IsoPropertyType");
}

void exposeIsoFlags(lua_State* l)
{
    createType(l, flagClass, "IsoFlagType");
    lua_newtable(l);
    lua_pushcfunction(l, flagIndex);
    lua_setfield(l, -2, "index");
    lua_pushcfunction(l, flagIndex);
    lua_setfield(l, -2, "ordinal");
    addMethod(l, "name", formatResource, flagClass);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);
    lua_newtable(l);
    lua_pushcfunction(l, flagFromIndex);
    lua_setfield(l, -2, "fromIndex");
    lua_pushcfunction(l, flagFromString);
    lua_setfield(l, -2, "FromString");
    for (const char* name : stockIsoFlagType) {
        push(l, flagClass, name, true);
        lua_setfield(l, -2, name);
    }
    lua_setglobal(l, "IsoFlagType");
}

template <class Entry, size_t Size>
void createRegistry(lua_State* l, const char* type, const char* name, const Entry (&stock)[Size])
{
    createType(l, type, name);
    if constexpr (std::is_same_v<Entry, StockLabel>) {
        const bool labels = type == tagClass || type == locationClass || type == ammoClass;
        lua_newtable(l);
        if (type == ammoClass) {
            addMethod(l, "getItemKey", translationName, type);
            addMethod(l, "getTranslationName", [](lua_State* state) {
                const auto id = checked(state, 1, ammoClass);
                const auto key = id.substr(0, 5) == "base:" ? id.substr(5) : id;
                lua_pushlstring(state, key.data(), key.size());
                return 1;
            }, type);
        } else if (labels)
            addMethod(l, "getTranslationName", translationName, type);
        else
            addMethod(l, "getName", registryName, type);
        addMethod(l, "toString", formatResource, type);
        lua_setfield(l, -2, "__index");
        if (labels) {
            lua_createtable(l, 0, static_cast<int>(Size));
            for (const auto& entry : stock) {
                push(l, type, entry.id, true);
                lua_pushstring(l, entry.label);
                lua_rawset(l, -3);
            }
            lua_setfield(l, -2, "__labels");
        }
    }
    lua_pop(l, 1);
    lua_createtable(l, 0, static_cast<int>(Size) + 2);
    addMethod(l, "register", registerValue, type);
    addMethod(l, "get", getValue, type);
    for (const auto& entry : stock) {
        push(l, type, entry.id, true);
        lua_setfield(l, -2, entry.field);
    }
    lua_setglobal(l, name);
}

const MoodleEntry* findMoodle(std::string_view id)
{
    const auto end = std::end(stockMoodles);
    const auto entry = std::find_if(std::begin(stockMoodles), end,
        [id](const MoodleEntry& moodle) { return id == moodle.id; });
    return entry == end ? nullptr : entry;
}

void exposeItemTypes(lua_State* l)
{
    // Stock AmmoType keys are item full types. A mod's register(id, itemKey)
    // associates a different item string with the same kind of interned value.
    static constexpr StockLabel ammo[] = {
        {"BULLETS_3030", "base:bullets_3030", "Base.3030Bullets"},
        {"BULLETS_308", "base:bullets_308", "Base.308Bullets"},
        {"BULLETS_357", "base:bullets_357", "Base.Bullets357"},
        {"BULLETS_38", "base:bullets_38", "Base.Bullets38"},
        {"BULLETS_44", "base:bullets_44", "Base.Bullets44"},
        {"BULLETS_45", "base:bullets_45", "Base.Bullets45"},
        {"BULLETS_556", "base:bullets_556", "Base.556Bullets"},
        {"BULLETS_9MM", "base:bullets_9mm", "Base.Bullets9mm"},
        {"CAP_GUN_CAP", "base:cap_gun_cap", "Base.CapGunCap"},
        {"SHOTGUN_SHELLS", "base:shotgun_shells", "Base.ShotgunShells"}
    };
    createRegistry(l, ammoClass, "AmmoType", ammo);
    createRegistry(l, itemTypeClass, "ItemType", stockItemTypes);
    luaL_getmetatable(l, itemTypeClass);
    lua_newtable(l);
    lua_pushcfunction(l, [](lua_State* current) {
        const auto id = checked(current, 1, itemTypeClass);
        const auto* end = std::end(stockItemTypes);
        const auto* type = std::find_if(std::begin(stockItemTypes), end,
            [id](const ItemTypeEntry& item) { return item.id == id; });
        std::string translation("IGUI_ItemType_");
        translation += type == end ? id : std::string_view(type->translation);
        lua_pushlstring(current, translation.data(), translation.size());
        return 1;
    });
    lua_setfield(l, -2, "getTranslationName");
    addMethod(l, "toString", formatResource, itemTypeClass);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    lua_getglobal(l, "Registries");
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_newtable(l);
    }
    lua_newtable(l);
    lua_pushcfunction(l, [](lua_State* current) {
        push(current, itemTypeClass, checked(current, 2, resourceClass), false);
        return 1;
    });
    lua_setfield(l, -2, "get");
    lua_setfield(l, -2, "ITEM_TYPE");
    lua_newtable(l);
    lua_pushcfunction(l, [](lua_State* current) {
        push(current, ammoClass, checked(current, 2, resourceClass), false);
        return 1;
    });
    lua_setfield(l, -2, "get");
    lua_setfield(l, -2, "AMMO_TYPE");
    lua_setglobal(l, "Registries");
}

int moodleName(lua_State* l)
{
    const auto name = moodleTranslationName(l, 1);
    lua_pushlstring(l, name.data(), name.size());
    return 1;
}

int moodleRegistryValues(lua_State* l)
{
    pushArrayList(l);
    const int values = lua_absindex(l, -1);
    for (const auto& entry : stockMoodles) {
        push(l, moodleClass, entry.id, false);
        appendArrayList(l, values, -1);
        lua_pop(l, 1);
    }
    luaL_getmetatable(l, moodleClass);
    lua_getfield(l, -1, "__entries");
    lua_pushnil(l);
    while (lua_next(l, -2)) {
        const auto id = checked(l, -1, moodleClass);
        if (id.compare(0, 5, "base:") != 0)
            appendArrayList(l, values, -1);
        lua_pop(l, 1);
    }
    lua_pop(l, 2);
    return 1;
}

int moodleRegistryGet(lua_State* l)
{
    push(l, moodleClass, checked(l, 2, resourceClass), false);
    return 1;
}

void exposeMoodleRegistry(lua_State* l)
{
    createRegistry(l, moodleClass, "MoodleType", stockMoodles);
    luaL_getmetatable(l, moodleClass);
    lua_newtable(l);
    lua_pushcfunction(l, moodleName);
    lua_setfield(l, -2, "getTranslationName");
    addMethod(l, "toString", formatResource, moodleClass);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    lua_getglobal(l, "Registries");
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        lua_newtable(l);
    }
    lua_newtable(l);
    lua_pushcfunction(l, moodleRegistryValues);
    lua_setfield(l, -2, "values");
    lua_pushcfunction(l, moodleRegistryGet);
    lua_setfield(l, -2, "get");
    lua_setfield(l, -2, "MOODLE_TYPE");
    lua_setglobal(l, "Registries");
}
}

std::string_view checkItemTag(lua_State* l, int argument)
{
    return checked(l, argument, tagClass);
}

std::string_view checkItemType(lua_State* l, int argument)
{
    return checked(l, argument, itemTypeClass);
}

void pushItemType(lua_State* l, std::string_view id)
{
    push(l, itemTypeClass, id, false);
}

void pushAmmoType(lua_State* l, std::string_view id)
{
    if (id.empty()) {
        lua_pushnil(l);
        return;
    }
    std::string key = id.find(':') == std::string_view::npos ? "base:" : "";
    key.append(id);
    for (auto& ch : key)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 'a' - 'A');
    push(l, ammoClass, key, false);
}

void pushItemTag(lua_State* l, std::string_view id)
{
    push(l, tagClass, id, true);
}

void pushBodyLocation(lua_State* l, std::string_view id)
{
    push(l, locationClass, id, true);
}

std::string_view checkIsoFlag(lua_State* l, int argument)
{
    if (luaL_testudata(l,argument,propertyClass)) return checked(l,argument,propertyClass);
    return checked(l, argument, flagClass);
}

std::string_view checkCharacterTrait(lua_State* l, int argument)
{
    return checked(l, argument, traitClass);
}

void pushCharacterTrait(lua_State* l, std::string_view id)
{
    push(l, traitClass, id, true);
}

int checkNativeMoodle(lua_State* l, int argument)
{
    const auto* moodle = findMoodle(checked(l, argument, moodleClass));
    return moodle ? moodle->nativeIndex : -1;
}

bool isFoodMoodle(lua_State* l, int argument)
{
    return checked(l, argument, moodleClass) == "base:foodeaten";
}

std::string_view moodleTranslationName(lua_State* l, int argument)
{
    const auto id = checked(l, argument, moodleClass);
    const auto* moodle = findMoodle(id);
    return moodle ? std::string_view(moodle->translation) : id;
}

void exposeRegistries(lua_State* l)
{
    createType(l, resourceClass, "ResourceLocation");
    lua_newtable(l);
    lua_pushcfunction(l, resourcePart<true>);
    lua_setfield(l, -2, "getNamespace");
    lua_pushcfunction(l, resourcePart<false>);
    lua_setfield(l, -2, "getPath");
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);
    lua_newtable(l);
    lua_pushcfunction(l, ofResource);
    lua_setfield(l, -2, "of");
    lua_setglobal(l, "ResourceLocation");
    createRegistry(l, tagClass, "ItemTag", currentItemTag);
    exposeItemTypes(l);
    createRegistry(l, locationClass, "ItemBodyLocation", currentItemBodyLocation);
    exposeIsoFlags(l);
    exposeIsoProperties(l);
    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout())
        exposeMoodleRegistry(l);
    if (bridgeLayout() || eightELayout()) {
        createRegistry(l, traitClass, "CharacterTrait", currentCharacterTrait);
        // Some mods key tables by this legacy trait even on builds without a
        // matching trait definition. Membership still requires a native bit.
        lua_getglobal(l, "CharacterTrait");
        pushCharacterTrait(l, "base:motionsensitive");
        lua_setfield(l, -2, "MOTION_SENSITIVE");
        lua_pop(l, 1);
        if (eightELayout())
            createRegistry(l, professionClass, "CharacterProfession", currentCharacterProfession);
    }
}
}

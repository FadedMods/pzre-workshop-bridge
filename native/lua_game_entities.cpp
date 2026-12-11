#include "lua_game_entities.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>

namespace pzre {
namespace {
constexpr uintptr_t deb8FluidDefinitionMap = 0x2cf6d60;
constexpr uintptr_t fiveAcFluidDefinitionMap = 0xfe4c78;
constexpr uintptr_t fiveAcFluidTypes = 0xc02e10;
constexpr uintptr_t fiveAcFluidIds = 0xc02e38;
constexpr uintptr_t fiveAcMapSeed = 0x7b5120;
constexpr uintptr_t fiveAcHashString = 0x7b7ce0;
constexpr uintptr_t fiveAcFindFluidId = 0x2b4c00;
constexpr uintptr_t fiveAcFluidDefinition = 0x3fec80;
constexpr uintptr_t fiveAcWorldFluid = 0x3ff7b0;
constexpr uintptr_t fiveAcWorldFluidChanged = 0x402a30;
constexpr uintptr_t fiveAcAddFluid = 0x2699c0;
constexpr size_t fluidDefinitionSize = 0x80;
constexpr size_t fluidTypeStride = 0x88;
constexpr size_t fluidTypeColor = 0x20;
constexpr size_t fluidTypePoison = 0x7c;
constexpr size_t capacityOffset = 0x10;
constexpr size_t rainFactorOffset = 0x44;
constexpr size_t inputLockedOffset = 0x41;
constexpr size_t infiniteOffset = 0x78;
constexpr size_t fluidStateSize = 0xa8;
constexpr size_t amountOffset = 0x0c;
constexpr size_t fluidTypesOffset = 0x16;
constexpr size_t fluidPartsOffset = 0x1e;
constexpr size_t capacityBonusOffset = 0xa5;
constexpr size_t mixSlots = 8;
constexpr char entityClass[] = "pzre.GameEntityScript";
constexpr char fluidClass[] = "pzre.FluidContainerScript";
constexpr std::string_view whitespace = " \t\r\n";
constexpr std::string_view baseModule = "Base.";
char fluidContainerType;

struct NativeString {
    const char* data;
    int64_t size;
};

static_assert(sizeof(WorldFluidObject) == 0x10 && offsetof(WorldFluidObject, sprite) == 0x0c);

template<class T> T readValue(const unsigned char* location) noexcept
{
    T result{};
    std::memcpy(&result, location, sizeof result);
    return result;
}

struct FluidDefinitions {
    unsigned char* rows;
    const uint64_t* hashes;
    size_t slots;

    unsigned char* row(size_t slot) const noexcept
    {
        return rows + slot * fluidDefinitionSize;
    }
};

struct FluidEdits {
    std::optional<float> capacity;
    std::optional<float> rainFactor;
};

std::optional<FluidDefinitions> fluidDefinitions(bool writable = false) noexcept
{
    struct MapHeader {
        uintptr_t taggedData;
        int64_t count;
    } header{};
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!image || (!deb8Layout() && !fiveAcLayout()))
        return {};
    // Both pinned fluid_objects_load passes publish the same sprite-keyed record.
    const auto* map = image + (fiveAcLayout() ? fiveAcFluidDefinitionMap : deb8FluidDefinitionMap);
    if (!readable(map, sizeof header))
        return {};
    std::memcpy(&header, map, sizeof header);
    const size_t exponent = header.taggedData & 63;
    // The map is keyed by town sprite IDs, which are limited to 16 bits.
    if (header.count <= 0 || exponent > 17)
        return {};
    const size_t slots = size_t{1} << exponent;
    if (static_cast<uint64_t>(header.count) > slots)
        return {};
    auto* keys = reinterpret_cast<unsigned char*>(header.taggedData & ~uintptr_t{63});
    if (!readable(keys, slots * (sizeof(uint32_t) + fluidDefinitionSize + sizeof(uint64_t)), writable))
        return {};
    auto* rows = keys + slots * sizeof(uint32_t);
    const auto* hashes = reinterpret_cast<const uint64_t*>(rows + slots * fluidDefinitionSize);
    return FluidDefinitions{rows, hashes, slots};
}

std::string_view nativeName(const unsigned char* row) noexcept
{
    const auto name = readValue<NativeString>(row);
    if (name.size <= 0 || !readable(name.data, static_cast<size_t>(name.size)))
        return {};
    return {name.data, static_cast<size_t>(name.size)};
}

const unsigned char* worldFluidDefinition(const unsigned char* image, const WorldFluidObject& object) noexcept
{
    if (!fiveAcLayout() || !image || !fluidDefinitions())
        return nullptr;
    using Definition = const unsigned char* (*)(const WorldFluidObject*);
    const auto* definition = reinterpret_cast<Definition>(image + fiveAcFluidDefinition)(&object);
    if (!readable(definition, fluidDefinitionSize) || definition[infiniteOffset] != 0)
        return nullptr;
    const auto base = readValue<float>(definition + capacityOffset);
    return std::isfinite(base) && base > 0.f ? definition : nullptr;
}

void publishWorldFluid(const unsigned char* image, const WorldFluidObject& object, void* context) noexcept
{
    using Changed = void (*)(const WorldFluidObject*, void*);
    reinterpret_cast<Changed>(image + fiveAcWorldFluidChanged)(&object, context);
}

int fluidValue(lua_State* l)
{
    size_t length = 0;
    const char* name = luaL_checklstring(l, 2, &length);
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (nativeFluidId(image, {name, length}) != 0) {
        lua_pushvalue(l, 2);
        return 1;
    }
    lua_pushnil(l);
    return 1;
}

std::string_view canonicalName(std::string_view name) noexcept
{
    if (name.substr(0, baseModule.size()) == baseModule)
        name.remove_prefix(baseModule.size());
    return name;
}

const unsigned char* findDefinition(std::string_view name) noexcept
{
    const auto definitions = fluidDefinitions();
    if (definitions && !name.empty()) {
        for (size_t slot = 0; slot < definitions->slots; ++slot)
            if (definitions->hashes[slot] && canonicalName(nativeName(definitions->row(slot))) == name)
                return definitions->row(slot);
    }
    return nullptr;
}

std::string_view trim(std::string_view text) noexcept
{
    const auto start = text.find_first_not_of(whitespace);
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(whitespace) - start + 1);
}

bool consume(std::string_view& text, std::string_view prefix) noexcept
{
    text = trim(text);
    if (text.substr(0, prefix.size()) != prefix)
        return false;
    text.remove_prefix(prefix.size());
    return true;
}

std::optional<FluidEdits> readEdits(std::string_view text) noexcept
{
    if (!consume(text, "{") || !consume(text, "component ") || !consume(text, "FluidContainer") ||
        !consume(text, "{"))
        return {};
    FluidEdits result;
    while (!consume(text, "}")) {
        const auto equals = text.find('=');
        if (equals == text.npos)
            return {};
        const auto field = trim(text.substr(0, equals));
        text = trim(text.substr(equals + 1));
        if (text.empty())
            return {};
        float value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc{} || !std::isfinite(value) || value < 0)
            return {};
        if (field == "Capacity")
            result.capacity = value;
        else if (field == "RainFactor")
            result.rainFactor = value;
        else
            return {};
        text.remove_prefix(static_cast<size_t>(parsed.ptr - text.data()));
        if (!consume(text, ",") && (text.empty() || text.front() != '}'))
            return {};
    }
    if (!consume(text, "}") || !trim(text).empty() || (!result.capacity && !result.rainFactor))
        return {};
    return result;
}

std::string_view argument(lua_State* l, int index)
{
    size_t size = 0;
    const auto* value = luaL_checklstring(l, index, &size);
    return {value, size};
}

std::string_view handleName(lua_State* l, const char* type)
{
    luaL_checkudata(l, 1, type);
    lua_getiuservalue(l, 1, 1);
    const auto name = argument(l, -1);
    lua_pop(l, 1);
    return name;
}

void pushHandle(lua_State* l, const char* type, std::string_view name)
{
    lua_newuserdatauv(l, 0, 1);
    luaL_setmetatable(l, type);
    lua_pushlstring(l, name.data(), name.size());
    lua_setiuservalue(l, -2, 1);
}

int findScript(lua_State* l)
{
    const auto name = canonicalName(argument(l, 2));
    if (findDefinition(name))
        pushHandle(l, entityClass, name);
    else
        lua_pushnil(l);
    return 1;
}

int fullName(lua_State* l)
{
    const auto name = handleName(l, entityClass);
    if (name.find('.') == name.npos) {
        lua_pushlstring(l, baseModule.data(), baseModule.size());
        lua_pushlstring(l, name.data(), name.size());
        lua_concat(l, 2);
    } else {
        lua_pushlstring(l, name.data(), name.size());
    }
    return 1;
}

int localName(lua_State* l)
{
    const auto name = handleName(l, entityClass);
    const auto dot = name.rfind('.');
    const auto local = dot == name.npos ? name : name.substr(dot + 1);
    lua_pushlstring(l, local.data(), local.size());
    return 1;
}

int loadScript(lua_State* l)
{
    const auto name = handleName(l, entityClass);
    const auto edits = readEdits(argument(l, 3));
    if (!edits)
        return luaL_argerror(l, 3, "expected a FluidContainer block with Capacity or RainFactor");
    const auto definitions = fluidDefinitions(true);
    if (!definitions)
        return luaL_error(l, "Native fluid definitions are unavailable");

    bool found = false;
    for (size_t slot = 0; slot < definitions->slots; ++slot) {
        auto* row = definitions->row(slot);
        if (!definitions->hashes[slot] || canonicalName(nativeName(row)) != name)
            continue;
        if (edits->capacity)
            std::memcpy(row + capacityOffset, &*edits->capacity, sizeof(float));
        if (edits->rainFactor)
            std::memcpy(row + rainFactorOffset, &*edits->rainFactor, sizeof(float));
        found = true;
    }
    return found ? 0 : luaL_error(l, "The entity has no native FluidContainer definition");
}

int componentScript(lua_State* l)
{
    const auto name = handleName(l, entityClass);
    if (lua_touserdata(l, 2) == &fluidContainerType && findDefinition(name))
        pushHandle(l, fluidClass, name);
    else
        lua_pushnil(l);
    return 1;
}

template<size_t Offset> int fluidProperty(lua_State* l)
{
    const auto* row = findDefinition(handleName(l, fluidClass));
    if (row) {
        float value = 0;
        std::memcpy(&value, row + Offset, sizeof value);
        lua_pushnumber(l, value);
    } else {
        lua_pushnil(l);
    }
    return 1;
}

void registerClass(lua_State* l, const char* name, const luaL_Reg* methods)
{
    if (luaL_newmetatable(l, name)) {
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        luaL_setfuncs(l, methods, 0);
    }
    lua_pop(l, 1);
}
}

float NativeWorldFluid::amount() const noexcept
{
    return readValue<float>(state + amountOffset);
}

float NativeWorldFluid::capacity() const noexcept
{
    return readValue<float>(definition + capacityOffset) * (1.f + state[capacityBonusOffset] / 100.f);
}

bool NativeWorldFluid::inputLocked() const noexcept
{
    return definition[inputLockedOffset] != 0;
}

bool NativeWorldFluid::contains(uint8_t fluid) const noexcept
{
    if (fluid == 0 || amount() <= 0.f)
        return false;
    for (size_t slot = 0; slot < mixSlots; ++slot) {
        if (state[fluidTypesOffset + slot] == fluid && readValue<uint16_t>(state + fluidPartsOffset + slot * 2) != 0)
            return true;
    }
    return false;
}

uint8_t nativeFluidId(const unsigned char* image, std::string_view name) noexcept
{
    if (!image || !fiveAcLayout() || name.empty() || name.size() > 128)
        return 0;
    const auto* map = image + fiveAcFluidIds;
    if (!readable(map, 0x10) || readValue<int64_t>(map + 8) <= 0)
        return 0;
    const NativeString key{name.data(), static_cast<int64_t>(name.size())};
    using Seed = uint64_t (*)(uintptr_t);
    using Hash = uint64_t (*)(const NativeString*, uint64_t);
    using Find = const uint8_t* (*)(const void*, uint64_t, const NativeString*);
    const auto seed = reinterpret_cast<Seed>(image + fiveAcMapSeed)(readValue<uintptr_t>(map) & ~uintptr_t{63});
    const auto hash = reinterpret_cast<Hash>(image + fiveAcHashString)(&key, seed);
    const auto* value = reinterpret_cast<Find>(image + fiveAcFindFluidId)(map, hash, &key);
    return readable(value, 1) ? *value : uint8_t{0};
}

std::optional<NativeFluidType> nativeFluidType(const unsigned char* image, uint8_t id) noexcept
{
    if (!image || !fiveAcLayout() || !id)
        return std::nullopt;
    const auto* registry = image + fiveAcFluidTypes;
    if (!readable(registry, 0x10) || readValue<int64_t>(registry + 8) < id)
        return std::nullopt;
    const auto* rows = readValue<const unsigned char*>(registry);
    if (!rows)
        return std::nullopt;
    const auto* row = rows + (id - 1) * fluidTypeStride;
    if (!readable(row, fluidTypeStride))
        return std::nullopt;
    const auto name = readValue<NativeString>(row);
    if (name.size <= 0 || name.size > 128 || !readable(name.data, static_cast<size_t>(name.size)))
        return std::nullopt;
    return NativeFluidType{{name.data, static_cast<size_t>(name.size)},
        readValue<std::array<float, 3>>(row + fluidTypeColor), row[fluidTypePoison]};
}

float addNativeFluidToState(const unsigned char* image, const unsigned char* definition, unsigned char* state,
    uint8_t type, float amount, void* context) noexcept
{
    if (!image || !fiveAcLayout() || !context || !type || !std::isfinite(amount) || amount <= 0.f ||
        !readable(definition, 0x32) || !readable(state, fluidStateSize, true))
        return 0.f;
    using Add = float (*)(const void*, unsigned char*, uint8_t, float, void*);
    return reinterpret_cast<Add>(image + fiveAcAddFluid)(definition, state, type, amount, context);
}

bool hasNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object) noexcept
{
    return worldFluidDefinition(image, object) != nullptr;
}

std::optional<NativeWorldFluid> nativeWorldFluid(const unsigned char* image, const WorldFluidObject& object,
    void* context) noexcept
{
    if (!context || networkRole() != NetworkRole::Standalone)
        return std::nullopt;
    const auto* definition = worldFluidDefinition(image, object);
    if (!definition)
        return std::nullopt;
    using State = unsigned char* (*)(const WorldFluidObject*, void*);
    auto* state = reinterpret_cast<State>(image + fiveAcWorldFluid)(&object, context);
    if (!readable(state, fluidStateSize) || !std::isfinite(readValue<float>(state + amountOffset)))
        return std::nullopt;
    return NativeWorldFluid{definition, state};
}

bool emptyNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object, const NativeWorldFluid& fluid,
    void* context) noexcept
{
    if (!fiveAcLayout() || networkRole() != NetworkRole::Standalone || !readable(fluid.state, fluidStateSize, true))
        return false;
    std::memset(fluid.state + amountOffset, 0, sizeof(float));
    std::memset(fluid.state + fluidTypesOffset, 0, mixSlots * (sizeof(uint8_t) + sizeof(uint16_t)));
    publishWorldFluid(image, object, context);
    return true;
}

bool addNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object, const NativeWorldFluid& fluid,
    uint8_t type, float amount, bool inputLocked, void* context) noexcept
{
    if (!fiveAcLayout() || networkRole() != NetworkRole::Standalone || type == 0 || inputLocked ||
        !std::isfinite(amount) || amount <= 0.f || !readable(fluid.state, fluidStateSize, true))
        return false;
    // Apply an object-local Lua lock without changing the definition shared by every copy of this sprite.
    alignas(16) std::array<unsigned char, fluidDefinitionSize> definition;
    std::memcpy(definition.data(), fluid.definition, definition.size());
    definition[inputLockedOffset] = 0;
    const float before = fluid.amount();
    addNativeFluidToState(image, definition.data() + capacityOffset, fluid.state, type, amount, context);
    if (fluid.amount() == before)
        return false;
    publishWorldFluid(image, object, context);
    return true;
}

void exposeWorldFluidValues(lua_State* l)
{
    lua_newtable(l);
    lua_newtable(l);
    lua_pushcfunction(l, fluidValue);
    lua_setfield(l, -2, "__index");
    lua_setmetatable(l, -2);
    lua_setglobal(l, "Fluid");
}

void addGameEntityScriptLookup(lua_State* l)
{
    static const luaL_Reg entityMethods[] = {
        {"getName", localName}, {"getFullName", fullName}, {"Load", loadScript},
        {"getComponentScriptFor", componentScript}, {nullptr, nullptr}
    };
    static const luaL_Reg fluidMethods[] = {
        {"getCapacity", fluidProperty<capacityOffset>}, {"getRainCatcher", fluidProperty<rainFactorOffset>},
        {nullptr, nullptr}
    };
    registerClass(l, entityClass, entityMethods);
    registerClass(l, fluidClass, fluidMethods);

    if (lua_getglobal(l, "ComponentType") == LUA_TNIL) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_setglobal(l, "ComponentType");
    }
    if (lua_istable(l, -1)) {
        lua_pushliteral(l, "FluidContainer");
        lua_pushlightuserdata(l, &fluidContainerType);
        lua_rawset(l, -3);
    }
    lua_pop(l, 1);

    lua_pushcfunction(l, findScript);
    lua_setfield(l, -2, "getGameEntityScript");
}
}

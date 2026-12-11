#include "lua_sandbox.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <variant>

namespace pzre {
namespace {
char nativeStateKey;
char customOptionsKey;

enum class FieldKind { Boolean, U8, U16, I32, F32 };
struct NativeField {
    std::string_view name;
    uint16_t offset;
    FieldKind kind;
};
constexpr NativeField nativeFields[] = {
#include "sandbox_fields.inc"
};

using Properties = std::map<std::string_view, std::string_view, std::less<>>;

std::string_view trim(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

bool equalIgnoringAsciiCase(std::string_view text, std::string_view lower)
{
    return std::equal(text.begin(), text.end(), lower.begin(), lower.end(), [](char a, char b) {
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a + ('a' - 'A'));
        return a == b;
    });
}

std::pair<std::string_view, std::string_view> assignment(std::string_view text)
{
    const auto equals = text.find('=');
    return equals == text.npos ? std::pair<std::string_view, std::string_view>{} :
        std::make_pair(trim(text.substr(0, equals)), trim(text.substr(equals + 1)));
}

template<class T> std::optional<T> number(std::string_view text)
{
    if (!text.empty() && text.front() == '+')
        text.remove_prefix(1);
    if (text.empty())
        return {};
    T value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end)
        return {};
    return value;
}

std::string_view property(const Properties& fields, std::string_view key)
{
    const auto field = fields.find(key);
    return field == fields.end() ? std::string_view{} : field->second;
}

template<class T> std::optional<SandboxValue> boundedDefault(const Properties& fields, std::string_view text)
{
    const auto low = number<T>(property(fields, "min"));
    const auto high = number<T>(property(fields, "max"));
    const auto value = number<T>(text);
    if (!low || !high || !value || !(*low <= *value && *value <= *high))
        return {};
    return SandboxValue{*value};
}

std::optional<SandboxValue> optionDefault(std::string_view block)
{
    Properties fields;
    while (!block.empty()) {
        const auto comma = block.find(',');
        const auto [key, value] = assignment(block.substr(0, comma));
        if (!key.empty())
            fields.emplace(key, value);
        if (comma == block.npos)
            break;
        block.remove_prefix(comma + 1);
    }
    const auto fallback = fields.find("default");
    if (fallback == fields.end())
        return {};
    const auto type = property(fields, "type");
    const auto text = fallback->second;
    if (type == "boolean")
        return SandboxValue{equalIgnoringAsciiCase(text, "true")};
    if (type == "string")
        return SandboxValue{std::string(text)};
    if (type == "integer")
        return boundedDefault<int32_t>(fields, text);
    if (type == "double")
        return boundedDefault<double>(fields, text);
    if (type == "enum") {
        const auto count = number<int32_t>(property(fields, "numValues"));
        const auto value = number<int32_t>(text);
        if (count && value && *value >= 1 && *value <= *count)
            return SandboxValue{*value};
    }
    return {};
}

SandboxValues readOptions(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("Cannot open sandbox-options.txt");
    std::string bytes(std::istreambuf_iterator<char>(stream), {});
    size_t comment = 0;
    while ((comment = bytes.find("/*", comment)) != bytes.npos) {
        const auto end = bytes.find("*/", comment + 2);
        if (end == bytes.npos)
            throw std::runtime_error("Unclosed comment in sandbox-options.txt");
        bytes.erase(comment, end + 2 - comment);
    }
    std::string_view text(bytes);
    if (text.substr(0, 3) == "\xef\xbb\xbf")
        text.remove_prefix(3);

    SandboxValues options;
    std::optional<int32_t> version;
    while (!(text = trim(text)).empty()) {
        const auto delimiter = text.find_first_of("{,");
        const auto header = trim(text.substr(0, delimiter));
        if (delimiter == text.npos || text[delimiter] == ',') {
            const auto [key, value] = assignment(header);
            if (key == "VERSION" && !version)
                version = number<int32_t>(value);
            if (delimiter == text.npos)
                break;
            text.remove_prefix(delimiter + 1);
            continue;
        }
        const auto end = text.find('}', delimiter + 1);
        if (end == text.npos)
            throw std::runtime_error("Unclosed option in sandbox-options.txt");
        const auto split = header.find_first_of(" \t\r\n");
        if (split != header.npos && equalIgnoringAsciiCase(header.substr(0, split), "option")) {
            const auto name = trim(header.substr(split));
            auto value = optionDefault(text.substr(delimiter + 1, end - delimiter - 1));
            if (!name.empty() && value)
                options.insert_or_assign(std::string(name), std::move(*value));
        }
        text.remove_prefix(end + 1);
    }
    if (version != 1)
        throw std::runtime_error("sandbox-options.txt requires VERSION = 1");
    return options;
}

std::vector<fs::path> sandboxFiles(const std::vector<fs::path>& mediaRoots)
{
    std::vector<fs::path> files;
    fs::path currentMod;
    for (const auto& media : mediaRoots) {
        const auto file = media / L"sandbox-options.txt";
        std::error_code error;
        if (!fs::is_regular_file(file, error))
            continue;
        const auto mod = media.parent_path().parent_path();
        // The profile places the active version after common for each mod.
        if (!files.empty() && mod == currentMod)
            files.back() = file;
        else
            files.push_back(file);
        currentMod = mod;
    }
    return files;
}

const NativeField* nativeField(std::string_view name)
{
    const auto field = std::lower_bound(std::begin(nativeFields), std::end(nativeFields), name,
        [](const NativeField& entry, std::string_view value) { return entry.name < value; });
    return field != std::end(nativeFields) && field->name == name ? field : nullptr;
}

const unsigned char* nativeState(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &nativeStateKey);
    const auto* state = static_cast<const unsigned char*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    return state;
}

template<class T> T readField(const unsigned char* at)
{
    T value{};
    std::memcpy(&value, at, sizeof value);
    return value;
}

SandboxValue fieldValue(const NativeField& field, const unsigned char* state)
{
    const auto* at = state + field.offset;
    switch (field.kind) {
        case FieldKind::Boolean: return *at != 0;
        case FieldKind::U8: return static_cast<int32_t>(*at);
        case FieldKind::U16: return static_cast<int32_t>(readField<uint16_t>(at));
        case FieldKind::I32: return readField<int32_t>(at);
        case FieldKind::F32: return static_cast<double>(readField<float>(at));
    }
    throw std::logic_error("Unknown recovered sandbox field kind");
}

void pushString(lua_State* l, std::string_view text)
{
    lua_pushlstring(l, text.data(), text.size());
}

std::string_view pushVariableTable(lua_State* l, std::string_view name, bool create)
{
    lua_getglobal(l, "SandboxVars");
    if (!lua_istable(l, -1)) {
        if (!create)
            return name;
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_setglobal(l, "SandboxVars");
    }
    const auto dot = name.find('.');
    if (dot == name.npos || name.find('.', dot + 1) != name.npos)
        return name;
    const auto group = name.substr(0, dot);
    pushString(l, group);
    lua_rawget(l, -2);
    if (!lua_istable(l, -1) && create) {
        lua_pop(l, 1);
        lua_newtable(l);
        pushString(l, group);
        lua_pushvalue(l, -2);
        lua_rawset(l, -4);
    }
    lua_remove(l, -2);
    return name.substr(dot + 1);
}

void setVariable(lua_State* l, std::string_view name)
{
    const auto key = pushVariableTable(l, name, true);
    pushString(l, key);
    lua_pushvalue(l, -3);
    lua_rawset(l, -3);
    lua_pop(l, 2);
}

void pushValue(lua_State* l, const SandboxValue& value)
{
    std::visit([l](const auto& item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) lua_pushboolean(l, item);
        else if constexpr (std::is_same_v<T, int32_t>) lua_pushinteger(l, item);
        else if constexpr (std::is_same_v<T, double>) lua_pushnumber(l, item);
        else pushString(l, item);
    }, value);
}

void pushLuaVariable(lua_State* l, std::string_view name)
{
    const auto key = pushVariableTable(l, name, false);
    if (lua_istable(l, -1)) {
        pushString(l, key);
        lua_rawget(l, -2);
        lua_remove(l, -2);
    } else {
        lua_pop(l, 1);
        lua_pushnil(l);
    }
}

int optionName(lua_State* l)
{
    lua_pushvalue(l, lua_upvalueindex(1));
    return 1;
}

int optionValue(lua_State* l)
{
    size_t length = 0;
    const char* name = lua_tolstring(l, lua_upvalueindex(1), &length);
    const std::string_view field(name, length);
    if (const auto* entry = nativeField(field)) {
        if (const auto* state = nativeState(l))
            pushValue(l, fieldValue(*entry, state));
        else
            lua_pushnil(l);
    } else {
        pushLuaVariable(l, field);
    }
    return 1;
}

int optionValueAsString(lua_State* l)
{
    optionValue(l);
    luaL_tolstring(l, -1, nullptr);
    return 1;
}

int optionType(lua_State* l)
{
    size_t length = 0;
    const char* name = lua_tolstring(l, lua_upvalueindex(1), &length);
    const auto* field = name ? nativeField(std::string_view(name, length)) : nullptr;
    const char* type = "string";
    if (field) {
        type = field->kind == FieldKind::Boolean ? "boolean" : field->kind == FieldKind::F32 ? "double" : "integer";
    } else {
        optionValue(l);
        if (lua_type(l, -1) == LUA_TBOOLEAN)
            type = "boolean";
        else if (lua_type(l, -1) == LUA_TNUMBER)
            type = lua_isinteger(l, -1) ? "integer" : "double";
        lua_pop(l, 1);
    }
    lua_pushstring(l, type);
    return 1;
}

int optionTooltip(lua_State* l)
{
    lua_pushliteral(l, "");
    return 1;
}

int optionCustom(lua_State* l)
{
    const char* name = lua_tostring(l, lua_upvalueindex(1));
    lua_pushboolean(l, name && !nativeField(name));
    return 1;
}

int optionPage(lua_State* l)
{
    lua_pushnil(l);
    return 1;
}

int optionCount(lua_State* l)
{
    lua_pushinteger(l, 0);
    return 1;
}

void optionMethod(lua_State* l, const char* method, lua_CFunction function, std::string_view name)
{
    pushString(l, name);
    lua_pushcclosure(l, function, 1);
    lua_setfield(l, -2, method);
}

int optionByName(lua_State* l)
{
    size_t length = 0;
    const char* text = luaL_checklstring(l, 2, &length);
    const std::string_view name(text, length);
    if (!nativeField(name)) {
        lua_rawgetp(l, LUA_REGISTRYINDEX, &customOptionsKey);
        pushString(l, name);
        lua_rawget(l, -2);
        const bool exists = lua_toboolean(l, -1) != 0;
        lua_pop(l, 2);
        if (!exists) {
            lua_pushnil(l);
            return 1;
        }
    }
    lua_newtable(l);
    optionMethod(l, "getName", optionName, name);
    optionMethod(l, "getTranslatedName", optionName, name);
    optionMethod(l, "getValue", optionValue, name);
    optionMethod(l, "getDefaultValue", optionValue, name);
    optionMethod(l, "getValueAsString", optionValueAsString, name);
    optionMethod(l, "getType", optionType, name);
    optionMethod(l, "getTooltip", optionTooltip, name);
    optionMethod(l, "isCustom", optionCustom, name);
    optionMethod(l, "getPageName", optionPage, name);
    return 1;
}

int dayLengthMinutes(lua_State* l)
{
    lua_pushinteger(l, sandboxDayLengthMinutes(nativeState(l)));
    return 1;
}

int singleton(lua_State* l)
{
    lua_pushvalue(l, lua_upvalueindex(1));
    return 1;
}
}

SandboxView readSandboxView(const unsigned char* state, const std::vector<fs::path>& mediaRoots)
{
    SandboxView view;
    view.record = state;
    for (const auto& file : sandboxFiles(mediaRoots)) {
        try {
            for (auto& [name, value] : readOptions(file)) {
                if (!nativeField(name))
                    view.defaults.insert_or_assign(name, std::move(value));
            }
        } catch (const std::runtime_error& error) {
            noteLoad("sandbox", file.u8string().c_str(), false, error.what());
        }
    }
    return view;
}

std::optional<SandboxValue> readNativeSandboxValue(const unsigned char* state, std::string_view name)
{
    const auto* field = nativeField(name);
    if (!field || !state)
        return {};
    return fieldValue(*field, state);
}

std::optional<SandboxValue> readLuaSandboxValue(lua_State* l, std::string_view name, const SandboxValue& declared)
{
    pushLuaVariable(l, name);
    std::optional<SandboxValue> result;
    switch (lua_type(l, -1)) {
        case LUA_TBOOLEAN:
            if (std::holds_alternative<bool>(declared))
                result = lua_toboolean(l, -1) != 0;
            break;
        case LUA_TNUMBER: {
            const auto number = lua_tointeger(l, -1);
            if (std::holds_alternative<double>(declared))
                result = static_cast<double>(lua_tonumber(l, -1));
            else if (std::holds_alternative<int32_t>(declared) && lua_isinteger(l, -1) &&
                number >= std::numeric_limits<int32_t>::min() &&
                number <= std::numeric_limits<int32_t>::max())
                result = static_cast<int32_t>(number);
            break;
        }
        case LUA_TSTRING: {
            if (std::holds_alternative<std::string>(declared)) {
                size_t length = 0;
                const char* value = lua_tolstring(l, -1, &length);
                result = std::string(value, length);
            }
            break;
        }
    }
    lua_pop(l, 1);
    return result;
}

int sandboxDayLengthMinutes(const unsigned char* state)
{
    // The recovered 0x006b9d50 uses this mapping when it initializes the simulation clock.
    constexpr int minutes[] = {15, 30, 60, 90};
    const int setting = state ? state[nativeField("DayLength")->offset] : 3;
    return setting >= 1 && setting <= 4 ? minutes[setting - 1] : (std::max(4, setting) - 3) * 60;
}

void refreshSandboxVars(lua_State* l)
{
    const auto* state = nativeState(l);
    if (!state)
        return;
    for (const auto& field : nativeFields) {
        pushValue(l, fieldValue(field, state));
        setVariable(l, field.name);
    }
}

void exposeSandbox(lua_State* l, const SandboxView& sandbox)
{
    lua_pushlightuserdata(l, const_cast<unsigned char*>(sandbox.record));
    lua_rawsetp(l, LUA_REGISTRYINDEX, &nativeStateKey);
    lua_newtable(l);
    lua_setglobal(l, "SandboxVars");
    lua_newtable(l);
    for (const auto& [name, value] : sandbox.defaults) {
        pushValue(l, value);
        setVariable(l, name);
        lua_pushboolean(l, 1);
        lua_setfield(l, -2, name.c_str());
    }
    {
        std::ifstream screen(stockMediaRoot() / "lua/client/OptionScreens/ServerSettingsScreen.lua");
        std::string file((std::istreambuf_iterator<char>(screen)), {});
        const std::string marker = "name = \"";
        for (size_t at = 0; (at = file.find(marker, at)) != std::string::npos; ) {
            at += marker.size();
            const auto end = file.find('"', at);
            if (end == std::string::npos)
                break;
            const auto name = file.substr(at, end - at);
            at = end + 1;
            if (nativeField(name))
                continue;
            lua_getfield(l, -1, name.c_str());
            if (lua_toboolean(l, -1)) {
                lua_pop(l, 1);
                continue;
            }
            lua_pop(l, 1);
            lua_pushboolean(l, 0);
            setVariable(l, name);
            lua_pushboolean(l, 1);
            lua_setfield(l, -2, name.c_str());
        }
    }
    lua_getfield(l, -1, "RemoveStoryLoot");
    if (!lua_toboolean(l, -1)) {
        lua_pop(l, 1);
        lua_pushboolean(l, 0);
        setVariable(l, "RemoveStoryLoot");
        lua_pushboolean(l, 1);
        lua_setfield(l, -2, "RemoveStoryLoot");
    } else {
        lua_pop(l, 1);
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &customOptionsKey);
    refreshSandboxVars(l);
    lua_newtable(l);
    lua_pushcfunction(l, optionByName);
    lua_setfield(l, -2, "getOptionByName");
    lua_pushcfunction(l, optionCount);
    lua_setfield(l, -2, "getNumOptions");
    lua_pushcfunction(l, dayLengthMinutes);
    lua_setfield(l, -2, "getDayLengthMinutes");
    // Build 42.22.2 returns false for this diagnostic, which the vehicle panel reads on startup.
    lua_pushcfunction(l, [](lua_State* current) { lua_pushboolean(current, 0); return 1; });
    lua_setfield(l, -2, "isUnstableScriptNameSpam");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "instance");
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, singleton, 1);
    lua_setfield(l, -2, "getInstance");
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, singleton, 1);
    lua_setglobal(l, "getSandboxOptions");
    lua_setglobal(l, "SandboxOptions");
}
}

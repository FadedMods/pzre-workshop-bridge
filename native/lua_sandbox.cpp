#include "lua_sandbox.hpp"
#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <charconv>
#include <cmath>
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
// Mod and stock-only option name -> {type, default, min, max, numValues}.
char customOptionsKey;
// getOptionByIndex order: native options, then mod options.
char optionOrderKey;
// Mod option name -> value set through SandboxOptions in this world.
char overridesKey;
constexpr std::string_view overridesSaveKey = "pzre.sandbox";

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

template<class T> bool boundedDefault(const Properties& fields, std::string_view text, SandboxDeclaration& declaration)
{
    const auto low = number<T>(property(fields, "min"));
    const auto high = number<T>(property(fields, "max"));
    const auto value = number<T>(text);
    if (!low || !high || !value || !(*low <= *value && *value <= *high))
        return false;
    declaration.value = *value;
    declaration.min = static_cast<double>(*low);
    declaration.max = static_cast<double>(*high);
    return true;
}

std::optional<SandboxDeclaration> optionDeclaration(std::string_view block)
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
    SandboxDeclaration declaration;
    declaration.type = std::string(property(fields, "type"));
    const auto& type = declaration.type;
    const auto text = fallback->second;
    if (type == "boolean") {
        declaration.value = equalIgnoringAsciiCase(text, "true");
    } else if (type == "string") {
        declaration.value = std::string(text);
    } else if (type == "integer") {
        if (!boundedDefault<int32_t>(fields, text, declaration))
            return {};
    } else if (type == "double") {
        if (!boundedDefault<double>(fields, text, declaration))
            return {};
    } else if (type == "enum") {
        const auto count = number<int32_t>(property(fields, "numValues"));
        const auto value = number<int32_t>(text);
        if (!count || !value || *value < 1 || *value > *count)
            return {};
        declaration.value = *value;
        declaration.min = 1;
        declaration.max = *count;
        declaration.numValues = *count;
    } else {
        return {};
    }
    return declaration;
}

SandboxDeclarations readOptions(const fs::path& path)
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

    SandboxDeclarations options;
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
            // Build 42 mods use both "option Name {" and "option Name = {".
            auto name = trim(header.substr(split));
            if (!name.empty() && name.back() == '=')
                name = trim(name.substr(0, name.size() - 1));
            auto declaration = optionDeclaration(text.substr(delimiter + 1, end - delimiter - 1));
            if (!name.empty() && declaration)
                options.insert_or_assign(std::string(name), std::move(*declaration));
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

// Pushes a mod option's declaration table, or nil for a native or unknown name.
void pushDeclaration(lua_State* l, std::string_view name)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &customOptionsKey);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        lua_pushnil(l);
        return;
    }
    pushString(l, name);
    lua_rawget(l, -2);
    lua_remove(l, -2);
}

std::string declaredType(lua_State* l, std::string_view name)
{
    pushDeclaration(l, name);
    std::string type;
    if (lua_istable(l, -1)) {
        if (lua_getfield(l, -1, "type") == LUA_TSTRING)
            type = lua_tostring(l, -1);
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
    return type;
}

std::string_view upvalueName(lua_State* l)
{
    size_t length = 0;
    const char* name = lua_tolstring(l, lua_upvalueindex(1), &length);
    return name ? std::string_view(name, length) : std::string_view{};
}

int optionType(lua_State* l)
{
    const auto name = upvalueName(l);
    const auto* field = nativeField(name);
    std::string type = field ? "" : declaredType(l, name);
    if (field) {
        type = field->kind == FieldKind::Boolean ? "boolean" : field->kind == FieldKind::F32 ? "double" : "integer";
    } else if (type.empty()) {
        type = "string";
        optionValue(l);
        if (lua_type(l, -1) == LUA_TBOOLEAN)
            type = "boolean";
        else if (lua_type(l, -1) == LUA_TNUMBER)
            type = lua_isinteger(l, -1) ? "integer" : "double";
        lua_pop(l, 1);
    }
    pushString(l, type);
    return 1;
}

// getMin, getMax and getNumValues read the mod's declaration; the native options have none here.
int optionDeclared(lua_State* l)
{
    pushDeclaration(l, upvalueName(l));
    if (lua_istable(l, -1))
        lua_getfield(l, -1, lua_tostring(l, lua_upvalueindex(2)));
    else
        lua_pushnil(l);
    return 1;
}

int optionDefaultValue(lua_State* l)
{
    pushDeclaration(l, upvalueName(l));
    if (!lua_istable(l, -1)) {
        // The fork does not publish its native defaults; its current value stands in.
        lua_pop(l, 1);
        return optionValue(l);
    }
    lua_getfield(l, -1, "default");
    return 1;
}

enum class Assignment { Stored, OutOfRange, WrongType };

// Stores a mod option's value the way stock ConfigOption.setValue does: a value outside the
// declared range is refused and the option keeps its current value. SandboxVars is the
// value Lua and the Java SandboxOptions read, so the change is live at once.
Assignment assignOption(lua_State* l, std::string_view name, int index)
{
    index = lua_absindex(l, index);
    pushDeclaration(l, name);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return Assignment::WrongType;
    }
    lua_getfield(l, -1, "type");
    const std::string type = lua_type(l, -1) == LUA_TSTRING ? lua_tostring(l, -1) : "";
    lua_getfield(l, -2, "min");
    lua_getfield(l, -3, "max");
    const auto low = lua_type(l, -2) == LUA_TNUMBER ? std::optional<double>(lua_tonumber(l, -2)) : std::nullopt;
    const auto high = lua_type(l, -1) == LUA_TNUMBER ? std::optional<double>(lua_tonumber(l, -1)) : std::nullopt;
    lua_pop(l, 4);
    const int kind = lua_type(l, index);
    if (type == "boolean") {
        if (kind != LUA_TBOOLEAN)
            return Assignment::WrongType;
        lua_pushboolean(l, lua_toboolean(l, index));
    } else if (type == "string") {
        if (kind != LUA_TSTRING)
            return Assignment::WrongType;
        lua_pushvalue(l, index);
    } else {
        if (kind != LUA_TNUMBER)
            return Assignment::WrongType;
        double value = lua_tonumber(l, index);
        // Integer and enum options take a Java int, which Kahlua truncates the Lua number to.
        if (type != "double")
            value = std::trunc(value);
        if (!std::isfinite(value) || (low && value < *low) || (high && value > *high))
            return Assignment::OutOfRange;
        if (type == "double")
            lua_pushnumber(l, value);
        else
            lua_pushinteger(l, static_cast<lua_Integer>(value));
    }
    lua_pushvalue(l, -1);
    setVariable(l, name);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &overridesKey);
    if (lua_istable(l, -1)) {
        pushString(l, name);
        lua_pushvalue(l, -3);
        lua_rawset(l, -3);
    }
    lua_pop(l, 2);
    return Assignment::Stored;
}

// The fork owns its native options. Mods that re-apply every value (a profile or a
// copyValuesFrom) still succeed while the value is unchanged.
int keepNativeOption(lua_State* l, const NativeField& field, std::string_view name, int index)
{
    index = lua_absindex(l, index);
    if (const auto* state = nativeState(l)) {
        pushValue(l, fieldValue(field, state));
        const bool same = lua_compare(l, -1, index, LUA_OPEQ) != 0;
        lua_pop(l, 1);
        if (same)
            return 0;
    }
    const std::string text(name);
    return luaL_error(l, "Sandbox option %s belongs to the fork and cannot be changed from Lua", text.c_str());
}

int optionSetValue(lua_State* l)
{
    const auto name = upvalueName(l);
    luaL_checkany(l, 2);
    if (const auto* field = nativeField(name))
        return keepNativeOption(l, *field, name, 2);
    if (assignOption(l, name, 2) == Assignment::WrongType)
        return luaL_argerror(l, 2, "the value does not match the option's declared type");
    return 0;
}

// Stock ConfigOption.parse: text the type cannot read is logged and ignored.
int optionParse(lua_State* l)
{
    const auto name = upvalueName(l);
    size_t length = 0;
    const char* text = luaL_checklstring(l, 2, &length);
    const auto* field = nativeField(name);
    const auto type = field ? std::string(field->kind == FieldKind::Boolean ? "boolean" : "double")
        : declaredType(l, name);
    if (type == "boolean") {
        const std::string_view input = trim(std::string_view(text, length));
        if (!equalIgnoringAsciiCase(input, "true") && !equalIgnoringAsciiCase(input, "false"))
            return 0;
        lua_pushboolean(l, equalIgnoringAsciiCase(input, "true"));
    } else if (type == "string") {
        lua_pushvalue(l, 2);
    } else if (type.empty() || lua_stringtonumber(l, text) == 0) {
        return 0;
    }
    if (field)
        return keepNativeOption(l, *field, name, -1);
    assignOption(l, name, -1);
    return 0;
}

int optionSelf(lua_State* l)
{
    lua_settop(l, 1);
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

void optionMethod(lua_State* l, const char* method, lua_CFunction function, std::string_view name)
{
    pushString(l, name);
    lua_pushcclosure(l, function, 1);
    lua_setfield(l, -2, method);
}

void declaredMethod(lua_State* l, const char* method, std::string_view name, const char* field)
{
    pushString(l, name);
    lua_pushstring(l, field);
    lua_pushcclosure(l, optionDeclared, 2);
    lua_setfield(l, -2, method);
}

void pushOption(lua_State* l, std::string_view name)
{
    if (!nativeField(name)) {
        pushDeclaration(l, name);
        const bool exists = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        if (!exists) {
            lua_pushnil(l);
            return;
        }
    }
    lua_newtable(l);
    optionMethod(l, "getName", optionName, name);
    optionMethod(l, "getTranslatedName", optionName, name);
    optionMethod(l, "getValue", optionValue, name);
    optionMethod(l, "getDefaultValue", optionDefaultValue, name);
    optionMethod(l, "getValueAsString", optionValueAsString, name);
    optionMethod(l, "getType", optionType, name);
    optionMethod(l, "getTooltip", optionTooltip, name);
    optionMethod(l, "isCustom", optionCustom, name);
    optionMethod(l, "getPageName", optionPage, name);
    optionMethod(l, "setValue", optionSetValue, name);
    optionMethod(l, "parse", optionParse, name);
    declaredMethod(l, "getMin", name, "min");
    declaredMethod(l, "getMax", name, "max");
    declaredMethod(l, "getNumValues", name, "numValues");
    lua_pushcfunction(l, optionSelf);
    lua_setfield(l, -2, "asConfigOption");
}

int optionByName(lua_State* l)
{
    size_t length = 0;
    const char* text = luaL_checklstring(l, 2, &length);
    pushOption(l, std::string_view(text, length));
    return 1;
}

int optionCountAll(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &optionOrderKey);
    lua_pushinteger(l, lua_istable(l, -1) ? static_cast<lua_Integer>(lua_rawlen(l, -1)) : 0);
    return 1;
}

int optionByIndex(lua_State* l)
{
    const auto index = luaL_checkinteger(l, 2);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &optionOrderKey);
    if (!lua_istable(l, -1) || index < 0 || lua_rawgeti(l, -1, index + 1) != LUA_TSTRING) {
        lua_pushnil(l);
        return 1;
    }
    size_t length = 0;
    const char* name = lua_tolstring(l, -1, &length);
    pushOption(l, std::string_view(name, length));
    return 1;
}

// Stock copies every option into SandboxVars here. Mod options already live there;
// the fork's native values are read again.
int optionsToLua(lua_State* l)
{
    refreshSandboxVars(l);
    return 0;
}

void pushDeclarationTable(lua_State* l, const SandboxDeclaration& declaration)
{
    const bool whole = declaration.type == "integer" || declaration.type == "enum";
    const auto bound = [l, whole](const std::optional<double>& value, const char* field) {
        if (!value)
            return;
        if (whole)
            lua_pushinteger(l, static_cast<lua_Integer>(*value));
        else
            lua_pushnumber(l, *value);
        lua_setfield(l, -2, field);
    };
    lua_createtable(l, 0, 5);
    pushString(l, declaration.type);
    lua_setfield(l, -2, "type");
    pushValue(l, declaration.value);
    lua_setfield(l, -2, "default");
    bound(declaration.min, "min");
    bound(declaration.max, "max");
    if (declaration.numValues) {
        lua_pushinteger(l, *declaration.numValues);
        lua_setfield(l, -2, "numValues");
    }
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

SandboxView readSandboxView(const unsigned char* state, const std::vector<fs::path>& mediaRoots,
    const std::map<std::string, std::string>& overrides)
{
    SandboxView view;
    view.record = state;
    for (const auto& file : sandboxFiles(mediaRoots)) {
        try {
            for (auto& [name, declaration] : readOptions(file)) {
                if (nativeField(name))
                    continue;
                view.defaults.insert_or_assign(name, declaration.value);
                view.declarations.insert_or_assign(name, std::move(declaration));
            }
        } catch (const std::runtime_error& error) {
            noteLoad("sandbox", file.u8string().c_str(), false, error.what());
        }
    }
    size_t appliedOverrides = 0;
    for (const auto& [name, rawValue] : overrides) {
        auto it = view.declarations.find(name);
        if (it == view.declarations.end())
            continue;
        auto& decl = it->second;
        const std::string_view text = trim(rawValue);
        if (decl.type == "boolean") {
            decl.value = equalIgnoringAsciiCase(text, "true") || text == "1";
        } else if (decl.type == "string") {
            decl.value = std::string(rawValue);
        } else if (decl.type == "integer") {
            const auto parsed = number<int32_t>(text);
            if (!parsed) continue;
            int32_t v = *parsed;
            if (decl.min && v < static_cast<int32_t>(*decl.min)) v = static_cast<int32_t>(*decl.min);
            if (decl.max && v > static_cast<int32_t>(*decl.max)) v = static_cast<int32_t>(*decl.max);
            decl.value = v;
        } else if (decl.type == "double") {
            const auto parsed = number<double>(text);
            if (!parsed || !std::isfinite(*parsed)) continue;
            double v = *parsed;
            if (decl.min && v < *decl.min) v = *decl.min;
            if (decl.max && v > *decl.max) v = *decl.max;
            decl.value = v;
        } else if (decl.type == "enum") {
            const auto parsed = number<int32_t>(text);
            if (!parsed) continue;
            int32_t v = *parsed;
            const int32_t maxVal = decl.numValues ? *decl.numValues : 1;
            if (v < 1) v = 1;
            if (v > maxVal) v = maxVal;
            decl.value = v;
        } else {
            continue;
        }
        view.defaults.insert_or_assign(name, decl.value);
        ++appliedOverrides;
    }
    if (appliedOverrides > 0) {
        const auto detail = std::to_string(appliedOverrides) + " bridge override(s)";
        noteLoad("sandbox", "overrides", true, detail.c_str());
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

int sandboxStartHour(const unsigned char* state)
{
    // Stock StartTime: 7 AM, 9 AM (default), 12 PM, 2 PM, 5 PM, 9 PM, 12 AM, 2 AM, 5 AM.
    constexpr int hours[] = {7, 9, 12, 14, 17, 21, 0, 2, 5};
    const int setting = state ? state[nativeField("StartTime")->offset] : 2;
    return setting >= 1 && setting <= 9 ? hours[setting - 1] : 9;
}

const unsigned char* sandboxRecord(lua_State* l)
{
    return nativeState(l);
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
    lua_rawsetp(l, LUA_REGISTRYINDEX, &overridesKey);
    lua_newtable(l); // getOptionByIndex order
    lua_Integer count = 0;
    for (const auto& field : nativeFields) {
        pushString(l, field.name);
        lua_rawseti(l, -2, ++count);
    }
    lua_newtable(l); // declarations
    const auto declare = [l, &count](const std::string& name, const SandboxDeclaration& declaration) {
        if (lua_getfield(l, -1, name.c_str()) != LUA_TNIL) {
            lua_pop(l, 1);
            return;
        }
        lua_pop(l, 1);
        pushValue(l, declaration.value);
        setVariable(l, name);
        pushDeclarationTable(l, declaration);
        lua_setfield(l, -2, name.c_str());
        pushString(l, name);
        lua_rawseti(l, -3, ++count);
    };
    for (const auto& [name, declaration] : sandbox.declarations)
        declare(name, declaration);
    // Stock options that this fork lacks read as off, as the dedicated server screen lists them.
    const SandboxDeclaration absent{"boolean", false, {}, {}, {}};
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
            if (!nativeField(name))
                declare(name, absent);
        }
    }
    declare("RemoveStoryLoot", absent);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &customOptionsKey);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &optionOrderKey);
    refreshSandboxVars(l);
    lua_newtable(l);
    lua_pushcfunction(l, optionByName);
    lua_setfield(l, -2, "getOptionByName");
    lua_pushcfunction(l, optionByIndex);
    lua_setfield(l, -2, "getOptionByIndex");
    lua_pushcfunction(l, optionCountAll);
    lua_setfield(l, -2, "getNumOptions");
    lua_pushcfunction(l, optionsToLua);
    lua_setfield(l, -2, "toLua");
    lua_pushcfunction(l, optionsToLua);
    lua_setfield(l, -2, "initSandboxVars");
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

void saveSandboxOverrides(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &overridesKey);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return;
    }
    lua_pushnil(l);
    if (!lua_next(l, -2)) {
        lua_pop(l, 1);
        removeObjectModData(l, overridesSaveKey);
        return;
    }
    lua_pop(l, 2);
    pushObjectModData(l, overridesSaveKey);
    lua_newtable(l);
    lua_pushnil(l);
    while (lua_next(l, -4)) {
        lua_pushvalue(l, -2);
        lua_insert(l, -2);
        lua_rawset(l, -4);
    }
    lua_setfield(l, -2, "values");
    lua_pop(l, 2);
}

void restoreSandboxOverrides(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &overridesKey);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return;
    }
    // A previous world's changes in this Lua state return to their declared defaults.
    std::vector<std::string> previous;
    lua_pushnil(l);
    while (lua_next(l, -2)) {
        lua_pop(l, 1);
        if (lua_type(l, -1) == LUA_TSTRING)
            previous.emplace_back(lua_tostring(l, -1));
    }
    lua_pop(l, 1);
    for (const auto& name : previous) {
        pushDeclaration(l, name);
        if (lua_istable(l, -1)) {
            lua_getfield(l, -1, "default");
            setVariable(l, name);
        }
        lua_pop(l, 1);
    }
    lua_newtable(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &overridesKey);
    const int top = lua_gettop(l);
    peekObjectModData(l, overridesSaveKey);
    if (lua_istable(l, -1) && lua_getfield(l, -1, "values") == LUA_TTABLE) {
        lua_pushnil(l);
        while (lua_next(l, -2)) {
            // Options a mod no longer declares, and values of another type, stay out.
            if (lua_type(l, -2) == LUA_TSTRING) {
                size_t length = 0;
                const char* name = lua_tolstring(l, -2, &length);
                if (!nativeField(std::string_view(name, length)))
                    assignOption(l, std::string_view(name, length), -1);
            }
            lua_pop(l, 1);
        }
    }
    lua_settop(l, top);
}
}

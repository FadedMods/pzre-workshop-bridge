#include "lua_core.hpp"
#include "runtime_performance.hpp"
#include "mod_profiler.hpp"
#include "ui_sound.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <random>
#include <regex>
#include <string>
#include <string_view>
#include <utility>

namespace pzre {
namespace {
bool radialMenuKeyToggle = true;
char coreKey;
char timedActionSpeedReset;
char inventoryContainerSize;
char sidebarSize;
char moodleSize;
char inventoryFont;
char gamepadPreset;
char singleContextMenu;
char selectingAll;

constexpr std::pair<const char*, const char*> stockBindingIds[] = {
#include "stock_keybind_ids.inc"
};

constexpr uint64_t randomMultiplier = 0x5deece66d;
constexpr uint64_t randomMask = (uint64_t{1} << 48) - 1;
constexpr char randomClass[] = "pzre.KahluaRandom";

constexpr char stockTableSort[] = R"lua(
local function lessThan(a, b) return a < b end
local pop = table.remove

return function(values, compare)
    local size = #values
    if size < 2 then return values end
    local before = compare or lessThan
    local bounds = {1, size}
    while #bounds > 0 do
        local right = pop(bounds)
        local left = pop(bounds)
        local pivot = values[left]
        values[left], values[right] = values[right], pivot
        local destination = left
        for i = left, right - 1 do
            local value = values[i]
            if before(value, pivot) then
                values[i], values[destination] = values[destination], value
                destination = destination + 1
            end
        end
        values[destination], values[right] = values[right], values[destination]
        if right - destination > 1 then
            bounds[#bounds + 1] = destination + 1
            bounds[#bounds + 1] = right
        end
        if destination - left > 1 then
            bounds[#bounds + 1] = left
            bounds[#bounds + 1] = destination - 1
        end
    end
    return values
end
)lua";

size_t longStringEnd(std::string_view source, size_t start)
{
    if (start >= source.size() || source[start] != '[')
        return start;
    size_t opener = start + 1;
    while (opener < source.size() && source[opener] == '=')
        ++opener;
    if (opener == source.size() || source[opener] != '[')
        return start;
    const std::string closer = "]" + std::string(opener - start - 1, '=') + "]";
    const auto end = source.find(closer, opener + 1);
    return end == source.npos ? source.size() : end + closer.size();
}

bool digit(char value)
{
    return value >= '0' && value <= '9';
}

bool identifierHead(char value)
{
    return value == '_' || (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
}

size_t numericSuffix(std::string_view source, size_t start)
{
    size_t pos = start;
    const auto at = [&](size_t index) { return index < source.size() ? source[index] : '\0'; };
    while (digit(at(pos)))
        ++pos;
    if (at(pos) == '.') {
        ++pos;
        while (digit(at(pos)))
            ++pos;
    }
    if (at(pos) == 'e' || at(pos) == 'E') {
        ++pos;
        if (at(pos) == '+' || at(pos) == '-')
            ++pos;
        if (!digit(at(pos)))
            return start;
        while (digit(at(pos)))
            ++pos;
    }
    constexpr std::string_view suffixes = "fFdD";
    return suffixes.find(at(pos)) != suffixes.npos && !identifierHead(at(pos + 1)) && !digit(at(pos + 1)) ? pos : start;
}

std::string stockSyntax(std::string_view source)
{
    std::string result;
    size_t unchanged = 0;
    const auto omit = [&](size_t at) {
        result.append(source.substr(unchanged, at - unchanged));
        unchanged = at + 1;
    };
    for (size_t pos = 0; pos < source.size();) {
        if (source.substr(pos, 2) == "--") {
            pos += 2;
            const auto end = longStringEnd(source, pos);
            pos = end == pos ? source.find_first_of("\r\n", pos) : end;
            continue;
        }
        const auto end = longStringEnd(source, pos);
        if (end != pos) {
            pos = end;
            continue;
        }
        if (identifierHead(source[pos])) {
            do { ++pos; } while (pos < source.size() && (identifierHead(source[pos]) || digit(source[pos])));
            continue;
        }
        if (digit(source[pos]) || (source[pos] == '.' && pos + 1 < source.size() && digit(source[pos + 1]))) {
            const size_t suffix = numericSuffix(source, pos);
            if (suffix != pos) {
                omit(suffix);
                result.push_back(' ');
                pos = suffix + 1;
                continue;
            }
            // Skip the whole remaining numeral, including Lua hexadecimal literals.
            do { ++pos; } while (pos < source.size() && (identifierHead(source[pos]) || digit(source[pos]) || source[pos] == '.'));
            continue;
        }
        const char quote = source[pos++];
        if (quote != '\'' && quote != '"')
            continue;
        while (pos < source.size()) {
            const char next = source[pos++];
            if (next == quote || next == '\r' || next == '\n')
                break;
            if (next != '\\' || pos == source.size())
                continue;
            const char escaped = source[pos++];
            constexpr std::string_view stock = "abfnrtv0123456789\\\"'\r\n";
            if (stock.find(escaped) == stock.npos)
                omit(pos - 2);
            if (pos < source.size() && ((escaped == '\r' && source[pos] == '\n') ||
                (escaped == '\n' && source[pos] == '\r')))
                ++pos;
        }
    }
    if (unchanged)
        result.append(source.substr(unchanged));
    return result;
}

int unsignedLongString(lua_State* l)
{
    const auto value = static_cast<uint64_t>(luaL_checkinteger(l, 1));
    const auto radix = luaL_optinteger(l, 2, 10);
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value,
        radix >= 2 && radix <= 36 ? static_cast<int>(radix) : 10);
    lua_pushlstring(l, buffer, result.ptr - buffer);
    return 1;
}

int parseUnsignedLong(lua_State* l)
{
    size_t count = 0;
    const char* first = luaL_checklstring(l, 1, &count);
    const auto radix = luaL_optinteger(l, 2, 10);
    if (radix < 2 || radix > 36) return luaL_argerror(l, 2, "radix must be 2 to 36");
    const char* end = first + count;
    if (first != end && *first == '+') ++first;
    uint64_t value = 0;
    const auto result = std::from_chars(first, end, value, static_cast<int>(radix));
    if (result.ec != std::errc{} || result.ptr != end)
        return luaL_argerror(l, 1, "invalid unsigned long");
    // Lua integers hold the same 64 bits as a signed Java long.
    lua_pushinteger(l, static_cast<lua_Integer>(value));
    return 1;
}

int splitString(lua_State* l)
{
    size_t size = 0, patternSize = 0;
    const char* input = luaL_checklstring(l, 1, &size);
    const char* pattern = luaL_checklstring(l, 2, &patternSize);
    try {
        const std::regex separator(pattern, pattern + patternSize);
        lua_newtable(l);
        const char* cursor = input;
        lua_Integer count = 0, lastNonEmpty = 0;
        const auto add = [&](const char* end) {
            if (end != cursor)
                lastNonEmpty = count + 1;
            lua_pushlstring(l, cursor, static_cast<size_t>(end - cursor));
            lua_rawseti(l, -2, ++count);
        };
        for (std::cregex_iterator match(input, input + size, separator), end; match != end; ++match) {
            const auto& range = (*match)[0];
            // Java String.split omits a leading empty field for a zero-width separator.
            if (range.first == input && range.first == range.second)
                continue;
            add(range.first);
            cursor = range.second;
        }
        const bool separated = count != 0;
        add(input + size);
        while (separated && count > lastNonEmpty) {
            lua_pushnil(l);
            lua_rawseti(l, -2, count--);
        }
        return 1;
    }
    catch (const std::regex_error&) {
        lua_pushliteral(l, "Invalid separator in string.split");
    }
    return lua_error(l);
}

int trimString(lua_State* l)
{
    size_t length = 0;
    const char* value = luaL_checklstring(l, 1, &length);
    size_t first = 0;
    while (first < length && static_cast<unsigned char>(value[first]) <= ' ')
        ++first;
    while (length > first && static_cast<unsigned char>(value[length - 1]) <= ' ')
        --length;
    lua_pushlstring(l, value + first, length - first);
    return 1;
}

int wipeTable(lua_State* l)
{
    luaL_checktype(l, 1, LUA_TTABLE);
    lua_settop(l, 1);
    lua_pushnil(l);
    while (lua_next(l, 1)) {
        lua_pop(l, 1);
        lua_pushvalue(l, -1);
        lua_pushnil(l);
        lua_rawset(l, 1);
    }
    return 0;
}

std::wstring stockStringUnits(const char* text, size_t length)
{
    if (length == 0 || length > INT_MAX)
        return {};
    const auto count = static_cast<int>(length);
    const int units = MultiByteToWideChar(CP_UTF8, 0, text, count, nullptr, 0);
    std::wstring wide(static_cast<size_t>(units), L'\0');
    if (units)
        MultiByteToWideChar(CP_UTF8, 0, text, count, wide.data(), units);
    return wide;
}

int sortStrings(lua_State* l)
{
    size_t firstLength, secondLength;
    const auto* first = luaL_checklstring(l, 1, &firstLength);
    const auto* second = luaL_checklstring(l, 2, &secondLength);
    // Stock Kahlua delegates to Java String.compareTo, which compares UTF-16 code units.
    lua_pushboolean(l, stockStringUnits(first, firstLength) > stockStringUnits(second, secondLength));
    return 1;
}

uint32_t seedHash(lua_State* l)
{
    switch (lua_type(l, 2)) {
        case LUA_TNONE:
        case LUA_TNIL: return 0;
        case LUA_TBOOLEAN: return lua_toboolean(l, 2) ? 1231 : 1237;
        case LUA_TNUMBER: {
            const double number = lua_tonumber(l, 2);
            uint64_t bits = 0;
            std::memcpy(&bits, &number, sizeof bits);
            if (std::isnan(number))
                bits = 0x7ff8000000000000;
            return static_cast<uint32_t>(bits ^ (bits >> 32));
        }
        case LUA_TSTRING: {
            size_t length = 0;
            const char* text = lua_tolstring(l, 2, &length);
            uint32_t hash = 0;
            for (const wchar_t unit : stockStringUnits(text, length))
                hash = hash * 31 + unit;
            return hash;
        }
        default: return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lua_topointer(l, 2)));
    }
}

int seedRandom(lua_State* l)
{
    auto& state = *static_cast<uint64_t*>(luaL_checkudata(l, 1, randomClass));
    const auto hash = static_cast<int64_t>(static_cast<int32_t>(seedHash(l)));
    state = (static_cast<uint64_t>(hash) ^ randomMultiplier) & randomMask;
    return 0;
}

uint32_t nextBits(uint64_t& state, unsigned count) noexcept
{
    state = (state * randomMultiplier + 11) & randomMask;
    return static_cast<uint32_t>(state >> (48 - count));
}

int32_t javaInteger(double number) noexcept
{
    if (std::isnan(number))
        return 0;
    return static_cast<int32_t>(std::clamp(number, static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX)));
}

int drawRandom(lua_State* l)
{
    auto& state = *static_cast<uint64_t*>(luaL_checkudata(l, 1, randomClass));
    int firstIsNumber = 0;
    int secondIsNumber = 0;
    const double first = lua_tonumberx(l, 2, &firstIsNumber);
    const double second = lua_tonumberx(l, 3, &secondIsNumber);
    if (!firstIsNumber) {
        const uint64_t high = nextBits(state, 26);
        const uint64_t low = nextBits(state, 27);
        lua_pushnumber(l, static_cast<double>((high << 27) | low) / 9007199254740992.0);
        return 1;
    }

    const int32_t minimum = secondIsNumber ? javaInteger(first) : 1;
    const int32_t maximum = javaInteger(secondIsNumber ? second : first);
    const uint32_t bound = static_cast<uint32_t>(maximum) - static_cast<uint32_t>(minimum) + 1;
    if (bound == 0 || bound > INT32_MAX)
        return luaL_error(l, "random interval has an invalid size");
    uint32_t value = 0;
    if ((bound & (bound - 1)) == 0) {
        value = static_cast<uint32_t>((uint64_t{bound} * nextBits(state, 31)) >> 31);
    } else {
        uint32_t bits = 0;
        do {
            bits = nextBits(state, 31);
            value = bits % bound;
        } while (bits - value + bound - 1 > INT32_MAX);
    }
    lua_pushinteger(l, static_cast<int32_t>(static_cast<uint32_t>(minimum) + value));
    return 1;
}

int newRandom(lua_State* l)
{
    static std::random_device source;
    auto* state = static_cast<uint64_t*>(lua_newuserdatauv(l, sizeof(uint64_t), 0));
    *state = (((uint64_t{source()} << 32) | source()) ^ randomMultiplier) & randomMask;
    luaL_setmetatable(l, randomClass);
    return 1;
}

bool debugMode()
{
    static const bool enabled = [] {
        int count = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!args)
            return false;
        bool found = false;
        for (int i = 1; i < count; ++i)
            found |= std::wstring_view(args[i]) == L"-debug";
        LocalFree(args);
        return found;
    }();
    return enabled;
}

struct WindowApi {
    using GetWindow = void* (*)(unsigned);
    using Focus = void* (*)();
    using Size = void (*)(void*, int*, int*);
    using Mouse = unsigned (*)(int*, int*);

    GetWindow getWindow = nullptr;
    Focus focus = nullptr;
    Size size = nullptr;
    Mouse mouse = nullptr;

    explicit WindowApi(HMODULE sdl)
    {
        if (!sdl)
            return;
        // SDL owns these functions in both the ordinary game and the graphical harness.
        getWindow = reinterpret_cast<GetWindow>(GetProcAddress(sdl, "SDL_GetWindowFromID"));
        focus = reinterpret_cast<Focus>(GetProcAddress(sdl, "SDL_GetKeyboardFocus"));
        size = reinterpret_cast<Size>(GetProcAddress(sdl, "SDL_GetWindowSize"));
        mouse = reinterpret_cast<Mouse>(GetProcAddress(sdl, "SDL_GetMouseState"));
    }
};

const WindowApi& windows()
{
    static const WindowApi api(GetModuleHandleW(L"SDL2.dll"));
    return api;
}

enum class Metric : jint { Left, Top, Width, Height };

int playerScreenMetric(int player, Metric metric) noexcept
{
    switch (metric) {
        case Metric::Left: return player == 1 || player == 3 ? gameWindowSize().width / 2 : 0;
        case Metric::Top: return player == 2 || player == 3 ? gameWindowSize().height / 2 : 0;
        case Metric::Width: return gameWindowSize().width;
        case Metric::Height: return gameWindowSize().height;
    }
    return 0;
}

jint JNICALL readScreenMetric(JNIEnv*, jclass, jint player, jint metric) noexcept
{
    return playerScreenMetric(player, static_cast<Metric>(metric));
}

template <Metric metric>
int playerScreen(lua_State* l)
{
    const auto player = luaL_checkinteger(l, 1);
    lua_pushinteger(l, playerScreenMetric(player >= 0 && player <= 3 ? static_cast<int>(player) : -1, metric));
    return 1;
}

struct CameraLayout {
    uintptr_t viewport, playerFocus, playerFloor, freeFocus, freeFloor, freeCamera, pan, halfZoom, zoom;
};

// The fork uses the same camera transform for aiming and world-space labels.
// These are the inputs to mouse-to-world on the supported executable layouts.
const CameraLayout& cameraLayout() noexcept
{
    static constexpr CameraLayout fiveAc{
        0x2fd9c00, 0xbd2b54, 0xbd2b74, 0x2ff9088, 0x2ff9090, 0x2ff9094, 0xf2cd68, 0xf46170, 0xf2cd60};
    static constexpr CameraLayout eightE{
        0x29447f8, 0xbe77e4, 0xbe7804, 0x2919850, 0x2919858, 0x291985c, 0x2f46a98, 0x2f5feb0, 0x2f46a90};
    static constexpr CameraLayout d4{
        0x2fd4ce8, 0xbe8ea4, 0xbe8ec4, 0x2fe6748, 0x2fe6750, 0x2fe6754, 0x2c65358, 0x2c7e770, 0x2c65350};
    static constexpr CameraLayout a56{
        0x301e808, 0xbf50c4, 0xbf50e4, 0xef44c8, 0xef44d0, 0xef44d4, 0x122eff8, 0x1248820, 0x122eff0};
    static constexpr CameraLayout b1{
        0xc1d0b0, 0xbfb3a4, 0xbfb3c4, 0x2bc9070, 0x2bc9078, 0x2bc907c, 0x2f0f428, 0x2f28c80, 0x2f0f420};
    return fiveAcLayout() ? fiveAc : b1Layout() ? b1 : a56Layout() ? a56 : d4Layout() ? d4 : eightE;
}

template <bool X>
int isoToScreen(lua_State* l)
{
    const auto player = luaL_checkinteger(l, 1);
    const auto x = luaL_checknumber(l, 2);
    const auto y = luaL_checknumber(l, 3);
    const auto z = luaL_checknumber(l, 4);
    constexpr lua_Number offscreen = -1'000'000;
    double sx{}, sy{};
    const bool valid = player == 0 && projectWorldPoint(x, y, z, sx, sy);
    lua_pushnumber(l, valid ? (X ? sx : sy) : offscreen);
    return 1;
}
}

bool projectWorldPoint(double x, double y, double z, double& sx, double& sy) noexcept
{
    if (!fiveAcLayout() && !eightELayout())
        return false;
    const auto& camera = cameraLayout();
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    struct Viewport { float x, y, width, height; };
    struct Point { float x, y; };
    Viewport viewport{};
    std::memcpy(&viewport, image + camera.viewport, sizeof viewport);
    if (!(viewport.width >= 1.f && viewport.height >= 1.f))
        return false;

    const bool freeCamera = image[camera.freeCamera] != 0;
    Point focus{}, pan{};
    float floor{}, zoom{};
    std::memcpy(&focus, image + (freeCamera ? camera.freeFocus : camera.playerFocus), sizeof focus);
    std::memcpy(&floor, image + (freeCamera ? camera.freeFloor : camera.playerFloor), sizeof floor);
    std::memcpy(&pan, image + camera.pan, sizeof pan);
    std::memcpy(&zoom, image + camera.zoom, sizeof zoom);
    const float scale = std::max(0.05f, zoom) / (image[camera.halfZoom] ? 2.f : 1.f);
    const auto dx = x - focus.x / 16.f;
    const auto dy = y - focus.y / 16.f;
    // On the December builds a fixed-resolution world target can be scaled
    // into a letterboxed viewport. Lua UI coordinates are client pixels.
    double scaleX = 1., scaleY = 1.;
    if (eightELayout()) {
        struct TargetSize { int64_t width, height; } target{};
        std::memcpy(&target, image + camera.viewport + 0x9e8, sizeof target);
        if (target.width > 0 && target.height > 0) {
            scaleX = viewport.width / static_cast<double>(target.width);
            scaleY = viewport.height / static_cast<double>(target.height);
        }
    }
    sx = viewport.x + viewport.width / 2. + scaleX * (pan.x + (dx - dy) * 32. / scale);
    sy = viewport.y + viewport.height / 2. + scaleY * (pan.y + ((dx + dy) * 16. - (z - floor) * 96. + 28.) / scale);
    return std::isfinite(sx) && std::isfinite(sy);
}

namespace {
template <bool Width>
int screenSize(lua_State* l)
{
    const auto size = gameWindowSize();
    lua_pushinteger(l, Width ? size.width : size.height);
    return 1;
}

template <bool X>
int mousePosition(lua_State* l)
{
    int x = 0, y = 0;
    const auto& api = windows();
    if (api.mouse)
        api.mouse(&x, &y);
    lua_pushinteger(l, X ? x : y);
    return 1;
}

int getDebug(lua_State* l)
{
    lua_pushboolean(l, debugMode());
    return 1;
}

template<bool DebugOnly>
int debugLog(lua_State* l)
{
    if constexpr (DebugOnly) {
        if (!debugMode())
            return 0;
    }
    const int arguments = lua_gettop(l);
    std::string line;
    for (int index = 2; index <= arguments; ++index) {
        if (index != 2)
            line += ' ';
        size_t size = 0;
        const auto* text = luaL_tolstring(l, index, &size);
        line.append(text, size);
        lua_pop(l, 1);
    }
    log(lua_tostring(l, lua_upvalueindex(1)), line.c_str());
    return 0;
}

void exposeDebugTypes(lua_State* l)
{
    lua_newtable(l);
    for (const char* level : {"Trace", "Noise", "Debug", "General", "Warning", "Error", "Off", "All"}) {
        lua_pushstring(l, level);
        lua_setfield(l, -2, level);
    }
    lua_setglobal(l, "LogSeverity");
    constexpr const char* types[] = {
        "General", "Packet", "NetworkFileDebug", "Network", "ZNet", "DetailedInfo", "Lua", "LuaObject", "GameOption",
        "Mod", "Sound", "Zombie", "Combat", "Objects", "Fireplace", "Radio", "MapLoading", "Clothing", "Animation",
        "AnimationDetailed", "AnimationLayers", "Asset", "Script", "Shader", "Sprite", "Input", "Recipe", "ActionSystem",
        "ActionSystemEvents", "IsoRegion", "FileIO", "Multiplayer", "Damage", "Death", "Discord", "Statistic", "Vehicle",
        "VehicleHit", "Voice", "Checksum", "Animal", "ItemPicker", "CraftLogic", "Action", "Entity", "Lightning",
        "Grapple", "ExitDebug", "BodyDamage", "Xml", "Physics", "Ballistics", "Ragdoll", "PZBullet", "ModelManager",
        "LoadAnimation", "Zone", "WorldGen", "Foraging", "Saving", "Fluid", "Energy", "Translation", "Moveable",
        "Basement", "FallDamage", "ImGui", "CharacterTrait", "ISUI", "ISUIStackTrace", "FaceLocationFix", "Context",
        "ClientCommand", "VehicleClientCommand", "Helicopter", "AnimationRecorder", "Default"
    };
    lua_newtable(l);
    for (const auto* name : types) {
        lua_newtable(l);
        const luaL_Reg methods[] = {
            {"debugln", debugLog<true>}, {"trace", debugLog<true>}, {"noise", debugLog<true>},
            {"println", debugLog<false>}, {"warn", debugLog<false>}, {"error", debugLog<false>},
            {"printStackTrace", [](lua_State* current) {
                const auto depth = luaL_optinteger(current, 3, 12);
                if (!debugMode() || depth <= 0)
                    return 0;
                std::string stack;
                for (int level = 1; level <= depth && level <= 100; ++level) {
                    lua_Debug frame{};
                    if (!lua_getstack(current, level, &frame))
                        break;
                    lua_getinfo(current, "Sl", &frame);
                    if (frame.currentline >= 0)
                        stack += "\n\t" + std::string(frame.short_src) + ":" + std::to_string(frame.currentline);
                }
                if (!stack.empty())
                    log(lua_tostring(current, lua_upvalueindex(1)), stack.c_str());
                return 0;
            }}, {nullptr, nullptr}
        };
        lua_pushfstring(l, "Lua %s", name);
        luaL_setfuncs(l, methods, 1);
        lua_setfield(l, -2, name);
    }
    lua_setglobal(l, "DebugType");
}

int debugStack(lua_State* l)
{
    const lua_Integer maxDepth = luaL_optinteger(l, 1, 12);
    if (!debugMode()) {
        lua_pushnil(l);
        return 1;
    }
    luaL_Buffer stack;
    luaL_buffinit(l, &stack);
    for (int depth = 1; depth <= maxDepth && depth <= 100; ++depth) {
        lua_Debug frame{};
        if (!lua_getstack(l, depth, &frame))
            break;
        lua_getinfo(l, "Sln", &frame);
        if (frame.currentline < 0)
            continue;
        lua_pushfstring(l, "\t%s:%d\n", frame.short_src, frame.currentline);
        luaL_addvalue(&stack);
    }
    luaL_pushresult(&stack);
    return 1;
}

int getCore(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &coreKey);
    return 1;
}

int getTimedActionSpeedReset(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &timedActionSpeedReset);
    return 1;
}

int setTimedActionSpeedReset(lua_State* l)
{
    lua_pushboolean(l, lua_toboolean(l, 2));
    lua_rawsetp(l, LUA_REGISTRYINDEX, &timedActionSpeedReset);
    return 0;
}

int isSelectingAll(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &selectingAll);
    lua_pushboolean(l, lua_toboolean(l, -1));
    return 1;
}

int setIsSelectingAll(lua_State* l)
{
    luaL_checktype(l, 2, LUA_TBOOLEAN);
    lua_pushvalue(l, 2);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &selectingAll);
    return 0;
}

int mouseButtonDown(lua_State* l)
{
    constexpr int buttons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    const auto button = luaL_checkinteger(l, 1);
    DWORD process = 0;
    if (const auto foreground = GetForegroundWindow())
        GetWindowThreadProcessId(foreground, &process);
    lua_pushboolean(l, button >= 0 && button < static_cast<lua_Integer>(std::size(buttons)) &&
        process == GetCurrentProcessId() && (GetAsyncKeyState(buttons[button]) & 0x8000) != 0);
    return 1;
}

template <char& Option>
int getUiSize(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &Option);
    return 1;
}

template <char& Option, int Maximum>
int setUiSize(lua_State* l)
{
    const auto size = luaL_checkinteger(l, 2);
    if (size >= 1 && size <= Maximum) {
        lua_pushinteger(l, size);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &Option);
    }
    return 0;
}

int getInventoryFont(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &inventoryFont);
    return 1;
}

int setInventoryFont(lua_State* l)
{
    const std::string_view font = luaL_checkstring(l, 2);
    if (font == "Small" || font == "Medium" || font == "Large") {
        lua_pushvalue(l, 2);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &inventoryFont);
    }
    return 0;
}

int optionPlayerMask(lua_State* l)
{
    const auto player = luaL_checkinteger(l, 2);
    if (player < 0 || player >= 4)
        return luaL_argerror(l, 2, "player index out of range");
    return 1 << player;
}

int getSingleContextMenu(lua_State* l)
{
    const int mask = optionPlayerMask(l);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &singleContextMenu);
    lua_pushboolean(l, (lua_tointeger(l, -1) & mask) != 0);
    return 1;
}

int setSingleContextMenu(lua_State* l)
{
    const int mask = optionPlayerMask(l);
    const bool value = lua_toboolean(l, 3) != 0;
    lua_rawgetp(l, LUA_REGISTRYINDEX, &singleContextMenu);
    const auto options = lua_tointeger(l, -1);
    lua_pushinteger(l, value ? options | mask : options & ~mask);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &singleContextMenu);
    return 0;
}

int alwaysFalse(lua_State* l)
{
    lua_pushboolean(l, 0);
    return 1;
}

int bindingId(lua_State* l)
{
    lua_getfield(l, 1, "id");
    return 1;
}

void pushBindingId(lua_State* l, const char* name)
{
    lua_newtable(l);
    lua_pushstring(l, name);
    lua_setfield(l, -2, "id");
    lua_pushcfunction(l, bindingId);
    lua_setfield(l, -2, "getId");
}

void exposeKeybindIds(lua_State* l)
{
    lua_newtable(l);
    for (const auto& [field, label] : stockBindingIds) {
        pushBindingId(l, label);
        lua_setfield(l, -2, field);
    }
    lua_pushcfunction(l, [](lua_State* current) {
        pushBindingId(current, luaL_checkstring(current, 1));
        return 1;
    });
    lua_setfield(l, -2, "register");
    lua_setglobal(l, "KeybindId");
    lua_newtable(l);
    lua_pushinteger(l, 10000);
    lua_setfield(l, -2, "BTN_OFFSET");
    for (int button = 0; button < 8; ++button) {
        const auto key = "BTN_" + std::to_string(button);
        lua_pushinteger(l, 10000 + button);
        lua_setfield(l, -2, key.c_str());
    }
    const char* mouseNames[] = {"LMB", "RMB", "MMB"};
    for (int button = 0; button < 3; ++button) {
        lua_pushinteger(l, 10000 + button);
        lua_setfield(l, -2, mouseNames[button]);
    }
    lua_setglobal(l, "Mouse");
}

int getKey(lua_State* l)
{
    lua_pushinteger(l, stockKeyCode(l, 2));
    return 1;
}

int isKey(lua_State* l)
{
    const auto key = luaL_checkinteger(l, 3);
    lua_pushboolean(l, key > 0 && (key == stockKeyCode(l, 2) || key == stockKeyCode(l, 2, true)));
    return 1;
}

int zoom(lua_State* l)
{
    const auto number = luaL_checkinteger(l, 2);
    float scale = 1.f;
    if (number == 0 && (fiveAcLayout() || eightELayout())) {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        std::memcpy(&scale, image + cameraLayout().zoom, sizeof scale);
    }
    lua_pushnumber(l, std::isfinite(scale) && scale > 0.f ? scale : 1.f);
    return 1;
}

int fontSize(lua_State* l)
{
    screenSize<false>(l);
    const auto height = lua_tointeger(l, -1);
    lua_pop(l, 1);
    const auto scale = static_cast<int>(std::floor((static_cast<double>(height) - 1080) / 132.0)) + 1;
    constexpr int sizes[] = {1, 2, 3, 3, 4, 4, 4, 5, 5, 5, 5};
    lua_pushinteger(l, sizes[std::clamp(scale, 0, 10)]);
    return 1;
}

template <bool Good>
int highlightColor(lua_State* l)
{
    lua_getglobal(l, "ColorInfo");
    lua_getfield(l, -1, "new");
    lua_pushnumber(l, Good ? 0 : 1);
    lua_pushnumber(l, Good ? 1 : 0);
    lua_pushnumber(l, 0);
    lua_pushnumber(l, 1);
    lua_call(l, 4, 1);
    return 1;
}

int returnUpvalue(lua_State* l)
{
    lua_pushvalue(l, lua_upvalueindex(1));
    return 1;
}

int isDedicated(lua_State* l)
{
    lua_pushboolean(l, networkRole() == NetworkRole::Server);
    return 1;
}

int beginUiCallbackTiming(lua_State* l)
{
    const auto stamp = beginLuaCallbackTiming();
    if (!stamp.start)
        return 0;
    lua_pushinteger(l, stamp.start);
    lua_pushinteger(l, static_cast<lua_Integer>(stamp.frame));
    lua_pushinteger(l, stamp.accounted);
    lua_pushinteger(l, stamp.api.traits);
    lua_pushinteger(l, stamp.api.queries);
    lua_pushinteger(l, stamp.api.queryTicks);
    return 6;
}

int finishUiCallbackTiming(lua_State* l)
{
    const LuaCallbackTimingStamp stamp{lua_tointeger(l, 1), static_cast<uint64_t>(lua_tointeger(l, 2)), lua_tointeger(l, 5),
        {lua_tointeger(l, 6), lua_tointeger(l, 7), lua_tointeger(l, 8)}};
    const auto elapsed = elapsedLuaCallbackTiming(stamp);
    if (!elapsed || !lua_isfunction(l, 4))
        return 0;

    const char* name = lua_tostring(l, 3);
    char event[48]{};
    std::snprintf(event, sizeof event, "Ui.%s", name ? name : "callback");
    lua_Debug info{};
    lua_pushvalue(l, 4);
    if (!lua_getinfo(l, ">S", &info) || !info.source || !info.srclen) {
        profileCallback(event, "unknown", 0, elapsed, stamp);
        recordLuaCallbackTiming(event, "unknown", elapsed);
        return 0;
    }
    std::string_view source(info.source, info.srclen);
    if (source.front() == '@')
        source.remove_prefix(1);
    profileCallback(event, source, info.linedefined, elapsed, stamp);
    if (!gameplayLuaCallbackTimingEnabled()) return 0;
    if (source.size() > 130)
        source.remove_prefix(source.size() - 130);
    char location[144]{};
    std::snprintf(location, sizeof location, "%.*s:%d", static_cast<int>(source.size()), source.data(), info.linedefined);
    recordLuaCallbackTiming(event, location, elapsed);
    return 0;
}

void addConstantMethod(lua_State* l, const char* name)
{
    lua_pushcclosure(l, returnUpvalue, 1);
    lua_setfield(l, -2, name);
}

void addVersion(lua_State* l, const std::string& full)
{
    if (full.empty())
        return;
    const size_t first = full.find('.');
    const auto release = full.substr(0, first == std::string::npos ? first : full.find('.', first + 1));
    lua_pushlstring(l, release.data(), release.size());
    addConstantMethod(l, "getVersionNumber");
    lua_pushlstring(l, full.data(), full.size());
    addConstantMethod(l, "getVersion");
    lua_pushliteral(l, "PZ:RE");
    addConstantMethod(l, "getBulletVersion");
    lua_pushlstring(l, full.data(), full.size());
    addConstantMethod(l, "getGameAndBuildVersion");
    lua_newtable(l);
    const auto minorStart = first == std::string::npos ? release.size() : first + 1;
    for (const auto& part : {std::pair{"getMajor", size_t{0}}, std::pair{"getMinor", minorStart}}) {
        int value = 0;
        std::from_chars(release.data() + part.second, release.data() + release.size(), value);
        lua_pushinteger(l, value);
        addConstantMethod(l, part.first);
    }
    lua_newtable(l);
    lua_pushlstring(l, release.data(), release.size());
    addConstantMethod(l, "__tostring");
    lua_setmetatable(l, -2);
    addConstantMethod(l, "getGameVersion");
}
}

WindowSize gameWindowSize() noexcept
{
    const auto& api = windows();
    void* window = api.focus ? api.focus() : nullptr;
    if (!window && api.getWindow)
        window = api.getWindow(1);
    WindowSize size;
    if (window && api.size)
        api.size(window, &size.width, &size.height);
    return size;
}

int stockKeyCode(lua_State* l, int argument, bool alternate)
{
    const int top = lua_gettop(l);
    argument = lua_absindex(l, argument);
    if (lua_type(l, argument) == LUA_TTABLE) {
        lua_pushliteral(l, "id");
        lua_rawget(l, argument);
    } else {
        lua_pushvalue(l, argument);
    }
    int result = 0;
    if (lua_type(l, -1) == LUA_TSTRING && lua_getglobal(l, "keyBinding") == LUA_TTABLE) {
        for (lua_Integer i = 1, count = lua_rawlen(l, -1); i <= count; ++i) {
            if (lua_rawgeti(l, -1, i) == LUA_TTABLE) {
                lua_getfield(l, -1, "value");
                const bool matches = lua_rawequal(l, top + 1, -1);
                lua_pop(l, 1);
                if (matches) {
                    lua_getfield(l, -1, alternate ? "alt" : "key");
                    result = static_cast<int>(lua_tointeger(l, -1));
                    break;
                }
            }
            lua_pop(l, 1);
        }
    }
    lua_settop(l, top);
    return result;
}

int loadStockLua(lua_State* l, std::string_view source, const char* label)
{
    const int status = luaL_loadbufferx(l, source.data(), source.size(), label, "t");
    if (status != LUA_ERRSYNTAX)
        return status;
    // Kahlua accepts Java decimal suffixes and treats unknown short-string escapes literally.
    const auto compatible = stockSyntax(source);
    if (compatible.empty())
        return status;
    lua_pop(l, 1);
    return luaL_loadbufferx(l, compatible.data(), compatible.size(), label, "t");
}

void exposeCore(lua_State* l, const std::string& stockVersion)
{
    if (gameplayLuaCallbackTimingRequested()) {
        lua_pushcfunction(l, beginUiCallbackTiming);
        lua_setglobal(l, "pzreProfileUiStart");
        lua_pushcfunction(l, finishUiCallbackTiming);
        lua_setglobal(l, "pzreProfileUiFinish");
    }
    exposeDebugTypes(l);
    lua_newtable(l);
    lua_pushcfunction(l, unsignedLongString);
    lua_setfield(l, -2, "toUnsignedString");
    lua_pushcfunction(l, parseUnsignedLong);
    lua_setfield(l, -2, "parseUnsignedLong");
    lua_setglobal(l, "Long");
    lua_getglobal(l, "table");
    lua_pushcfunction(l, wipeTable);
    lua_setfield(l, -2, "wipe");
    lua_getfield(l, -1, "unpack");
    lua_setglobal(l, "unpack");
    if (bridgeLayout() || eightELayout()) {
        exposeKeybindIds(l);
        if (luaL_loadbufferx(l, stockTableSort, sizeof stockTableSort - 1, "Stock table.sort", "t") != LUA_OK)
            lua_error(l);
        lua_call(l, 0, 1);
        lua_setfield(l, -2, "sort");
    }
    lua_pop(l, 1);
    lua_getglobal(l, "string");
    lua_pushcfunction(l, splitString);
    lua_setfield(l, -2, "split");
    lua_pushcfunction(l, trimString);
    lua_setfield(l, -2, "trim");
    lua_pushcfunction(l, sortStrings);
    lua_setfield(l, -2, "sort");
    lua_pop(l, 1);

    luaL_newmetatable(l, randomClass);
    const luaL_Reg randomMethods[] = {{"random", drawRandom}, {"seed", seedRandom}, {nullptr, nullptr}};
    luaL_setfuncs(l, randomMethods, 0);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);
    lua_pushcfunction(l, newRandom);
    lua_setglobal(l, "newrandom");

    lua_pushboolean(l, true);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &timedActionSpeedReset);
    lua_pushinteger(l, 1);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &inventoryContainerSize);
    lua_pushinteger(l, 6);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &sidebarSize);
    lua_pushinteger(l, 7);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &moodleSize);
    lua_pushliteral(l, "Small");
    lua_rawsetp(l, LUA_REGISTRYINDEX, &inventoryFont);
    const luaL_Reg methods[] = {
        {"getOptionGamepadBindingPreset", [](lua_State* current) {
            lua_rawgetp(current, LUA_REGISTRYINDEX, &gamepadPreset);
            if (lua_isnil(current, -1)) lua_pushliteral(current, "Default");
            return 1;
        }},
        {"setOptionGamepadBindingPreset", [](lua_State* current) {
            luaL_checkstring(current, 2);
            lua_pushvalue(current, 2);
            lua_rawsetp(current, LUA_REGISTRYINDEX, &gamepadPreset);
            return 0;
        }},
        {"getScreenWidth", screenSize<true>}, {"getScreenHeight", screenSize<false>},
        {"getOptionControllerButtonStyleString", [](lua_State* current) { lua_pushliteral(current, "XBOX"); return 1; }},
        {"getOptionTimedActionGameSpeedReset", getTimedActionSpeedReset},
        {"setOptionTimedActionGameSpeedReset", setTimedActionSpeedReset},
        {"isSelectingAll", isSelectingAll}, {"setIsSelectingAll", setIsSelectingAll},
        {"getOptionInventoryContainerSize", getUiSize<inventoryContainerSize>},
        {"setOptionInventoryContainerSize", setUiSize<inventoryContainerSize, 3>},
        {"getOptionSidebarSize", getUiSize<sidebarSize>},
        {"setOptionSidebarSize", setUiSize<sidebarSize, 6>},
        {"getOptionMoodleSize", getUiSize<moodleSize>},
        {"setOptionMoodleSize", setUiSize<moodleSize, 7>},
        {"getOptionInventoryFont", getInventoryFont}, {"setOptionInventoryFont", setInventoryFont},
        {"getOptionContextMenuFont", [](lua_State* current) { lua_pushliteral(current, "Small"); return 1; }},
        {"getOptionTooltipFont", [](lua_State* current) { lua_pushliteral(current, "Small"); return 1; }},
        {"getOptionSingleContextMenu", getSingleContextMenu}, {"setOptionSingleContextMenu", setSingleContextMenu},
        {"getKey", getKey}, {"isKey", isKey}, {"getZoom", zoom},
        // The bridge currently leaves world-container highlighting to the fork renderer.
        {"getOptionDoContainerOutline", alwaysFalse},
        // Stock's default: the hotbar and emote radial menus toggle on a key press (ISHotbar, ISEmoteRadialMenu).
        {"getOptionRadialMenuKeyToggle", [](lua_State* state) { lua_pushboolean(state, radialMenuKeyToggle); return 1; }},
        {"setOptionRadialMenuKeyToggle", [](lua_State* state) { radialMenuKeyToggle = lua_toboolean(state, 2) != 0; return 0; }},
        {"getOptionFontSizeReal", fontSize}, {"getOptionFontSize", fontSize},
        {"getOptionClock24Hour", [](lua_State* state) { lua_pushboolean(state, 0); return 1; }},
        {"getOptionShowValidTargetReticleTexture", [](lua_State* state) { lua_pushboolean(state, 1); return 1; }},
        {"getOptionValidTargetReticleTextureIndex", [](lua_State* state) { lua_pushinteger(state, 0); return 1; }},
        {"addKeyBinding", [](lua_State*) { return 0; }},
        {"getKeyBinding", getKey},
        {"getGoodHighlitedColor", highlightColor<true>},
        {"getBadHighlitedColor", highlightColor<false>},
        {"getObjectHighlitedColor", highlightColor<true>},
        {"getOptionCycleContainerKey", [](lua_State* state) {
            lua_getfield(state, LUA_REGISTRYINDEX, "pzre.cycleContainerKey");
            if (!lua_isstring(state, -1)) {
                lua_pop(state, 1);
                lua_pushliteral(state, "shift");
            }
            return 1;
        }},
        {"setOptionCycleContainerKey", [](lua_State* state) {
            if (lua_isstring(state, 2)) {
                lua_pushvalue(state, 2);
                lua_setfield(state, LUA_REGISTRYINDEX, "pzre.cycleContainerKey");
            }
            return 0;
        }},
        {"getOptionSoundVolume", [](lua_State* state) { lua_pushinteger(state, coreVolumeOption(0)); return 1; }},
        {"setOptionSoundVolume", [](lua_State* state) { setCoreVolumeOption(0, luaL_checknumber(state, 2)); return 0; }},
        {"getOptionAmbientVolume", [](lua_State* state) { lua_pushinteger(state, coreVolumeOption(1)); return 1; }},
        {"setOptionAmbientVolume", [](lua_State* state) { setCoreVolumeOption(1, luaL_checknumber(state, 2)); return 0; }},
        {"getOptionMusicVolume", [](lua_State* state) { lua_pushinteger(state, coreVolumeOption(2)); return 1; }},
        {"setOptionMusicVolume", [](lua_State* state) { setCoreVolumeOption(2, luaL_checknumber(state, 2)); return 0; }},
        {"getOptionVehicleEngineVolume", [](lua_State* state) { lua_pushinteger(state, coreVolumeOption(0)); return 1; }},
        {"setOptionVehicleEngineVolume", [](lua_State* state) { setCoreVolumeOption(0, luaL_checknumber(state, 2)); return 0; }},
        {"getOptionSearchModeOverlayEffect", [](lua_State* state) { lua_pushinteger(state, 0); return 1; }},
        {"getOptionColorblindPatterns", [](lua_State* state) { lua_pushboolean(state, 0); return 1; }},
        {"getNextZoom", [](lua_State* state) { lua_pushnumber(state, 1); return 1; }},
        {"isDisplayPlayerModel", [](lua_State* state) {
            lua_getfield(state, LUA_REGISTRYINDEX, "pzre.displayPlayerModel");
            if (lua_isnil(state, -1)) { lua_pop(state, 1); lua_pushboolean(state, 1); }
            return 1;
        }},
        {"setDisplayPlayerModel", [](lua_State* state) {
            lua_pushboolean(state, lua_toboolean(state, 2));
            lua_setfield(state, LUA_REGISTRYINDEX, "pzre.displayPlayerModel");
            return 0;
        }},
        {"getCurrentCodeFont", [](lua_State* state) { lua_pushinteger(state, 0); return 1; }},
        {"getDebug", getDebug}, {"isTutorial", alwaysFalse}, {"isDedicated", isDedicated},
        {"isDoingTextEntry", alwaysFalse}, {nullptr, nullptr}
    };
    luaL_newlib(l, methods);
    addVersion(l, stockVersion);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &coreKey);
    lua_newtable(l);
    lua_pushcfunction(l, getCore);
    lua_setfield(l, -2, "getInstance");
    lua_setglobal(l, "Core");
    lua_pushcfunction(l, getCore);
    lua_setglobal(l, "getCore");
    if (!stockVersion.empty()) {
        lua_pushlstring(l, stockVersion.data(), stockVersion.size());
        lua_pushcclosure(l, returnUpvalue, 1);
        lua_setglobal(l, "getGameVersion");
    }
    lua_pushcfunction(l, getDebug);
    lua_setglobal(l, "isDebugEnabled");
    lua_pushcfunction(l, getDebug);
    lua_setglobal(l, "getDebug");
    lua_pushcfunction(l, debugStack);
    lua_setglobal(l, "getISUIStackTrace");
    lua_pushcfunction(l, mousePosition<true>);
    lua_setglobal(l, "getMouseX");
    lua_pushcfunction(l, mousePosition<false>);
    lua_setglobal(l, "getMouseY");
    lua_pushcfunction(l, mouseButtonDown);
    lua_setglobal(l, "isMouseButtonDown");
    lua_pushcfunction(l, playerScreen<Metric::Left>);
    lua_setglobal(l, "getPlayerScreenLeft");
    lua_pushcfunction(l, playerScreen<Metric::Top>);
    lua_setglobal(l, "getPlayerScreenTop");
    lua_pushcfunction(l, playerScreen<Metric::Width>);
    lua_setglobal(l, "getPlayerScreenWidth");
    lua_pushcfunction(l, playerScreen<Metric::Height>);
    lua_setglobal(l, "getPlayerScreenHeight");
    if (fiveAcLayout() || eightELayout()) {
        lua_pushcfunction(l, isoToScreen<true>);
        lua_setglobal(l, "isoToScreenX");
        lua_pushcfunction(l, isoToScreen<false>);
        lua_setglobal(l, "isoToScreenY");
    }
    lua_pushcfunction(l, alwaysFalse);
    lua_setglobal(l, "isSystemMacOS");
    // The fork runs on Windows only (the stock fallback would answer false).
    lua_pushcfunction(l, alwaysFalse);
    lua_setglobal(l, "isSystemLinux");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
    lua_setglobal(l, "isSystemWindows");
    // Screen metrics and isometric conversions; nothing here reads build-specific memory.
    if (bridgeLayout() || eightELayout()) {
        lua_newtable(l);
        lua_pushcfunction(l, playerScreen<Metric::Left>);
        lua_setfield(l, -2, "getScreenLeft");
        lua_pushcfunction(l, playerScreen<Metric::Top>);
        lua_setfield(l, -2, "getScreenTop");
        lua_pushcfunction(l, playerScreen<Metric::Width>);
        lua_setfield(l, -2, "getScreenWidth");
        lua_pushcfunction(l, playerScreen<Metric::Height>);
        lua_setfield(l, -2, "getScreenHeight");
        lua_setglobal(l, "IsoCamera");
        lua_newtable(l);
        lua_pushcfunction(l, [](lua_State* state) {
            const auto x = luaL_checknumber(state, 1);
            const auto y = luaL_checknumber(state, 2);
            const auto z = luaL_checknumber(state, 3);
            lua_pushnumber(state, (x - y) * 32.0);
            lua_pushnumber(state, (x + y) * 16.0 - z * 96.0);
            return 1;
        });
        lua_setfield(l, -2, "XToScreen");
        lua_pushcfunction(l, [](lua_State* state) {
            const auto x = luaL_checknumber(state, 1);
            const auto y = luaL_checknumber(state, 2);
            const auto z = luaL_checknumber(state, 3);
            lua_pushnumber(state, (x + y) * 16.0 - z * 96.0);
            return 1;
        });
        lua_setfield(l, -2, "YToScreen");
        lua_pushcfunction(l, [](lua_State* state) {
            const auto sx = luaL_checknumber(state, 2);
            const auto sy = luaL_checknumber(state, 3);
            lua_pushnumber(state, sy / 32.0 + sx / 64.0);
            return 1;
        });
        lua_setfield(l, -2, "XToIso");
        lua_pushcfunction(l, [](lua_State* state) {
            const auto sx = luaL_checknumber(state, 2);
            const auto sy = luaL_checknumber(state, 3);
            lua_pushnumber(state, sy / 32.0 - sx / 64.0);
            return 1;
        });
        lua_setfield(l, -2, "YToIso");
        lua_setglobal(l, "IsoUtils");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
        lua_setglobal(l, "getCameraOffX");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
        lua_setglobal(l, "getCameraOffY");
        // exposeKeybindIds already supplied the Build 42 Mouse button codes.
        return;
    }
    lua_newtable(l);
    lua_pushinteger(l, 1);
    lua_setfield(l, -2, "LMB");
    lua_pushinteger(l, 2);
    lua_setfield(l, -2, "MMB");
    lua_pushinteger(l, 3);
    lua_setfield(l, -2, "RMB");
    lua_setglobal(l, "Mouse");
}

bool bindJavaViewport(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeViewport");
    if (!type)
        return false;
    const JNINativeMethod method{const_cast<char*>("metric"), const_cast<char*>("(II)I"),
        reinterpret_cast<void*>(readScreenMetric)};
    const bool registered = env->RegisterNatives(type, &method, 1) == JNI_OK;
    env->DeleteLocalRef(type);
    return registered;
}
}

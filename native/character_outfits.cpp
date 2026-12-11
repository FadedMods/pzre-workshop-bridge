#include "lua_api_profile.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <windows.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

namespace pzre {
namespace {
struct PanelRect {
    float x, y, width, height;
};

struct OdinString {
    const char* data;
    int64_t length;
};

OdinString odinString(std::string_view text)
{
    return {text.data(), static_cast<int64_t>(text.size())};
}

template<typename Function>
Function forkFunction(const unsigned char* image, uintptr_t rva)
{
    return reinterpret_cast<Function>(image + rva);
}

const char presetEnvironment[] = R"lua(
CharacterCreationMain = { savefile = "saved_outfits.txt" }
KJCS = { V = {} }
ISPanel = { derive = function() return {} end }
UIFont = { Small = 1, Medium = 2 }
local fonts = { getFontHeight = function(_, font) return font == 1 and 14 or 18 end }
function getTextManager() return fonts end
luautils = { stringStarts = function(s, p) return s:sub(1, #p) == p end }

function require(name)
    if name == "OptionScreens/CharacterCreationMain" then return CharacterCreationMain end
    if name == "ISUI/ISPanel" then return ISPanel end
    if name == "ISUI/ISTextEntryBox" then return true end
    if name == "KJCS/KJCS_Core" then return KJCS end
    if name == "KJCS/KJCS_Vanilla" then return KJCS.V end
    error("unexpected saved outfit dependency " .. tostring(name))
end

function getFileReader(name)
    if name ~= CharacterCreationMain.savefile then return nil end
    return { readLine = readOutfitLine, close = function() end }
end
)lua";

struct Outfit {
    std::string name;
    std::string appearance;
};

struct OutfitReader {
    std::ifstream stream;
    bool first = true;
};

int readOutfitLine(lua_State* l)
{
    auto& reader = *static_cast<OutfitReader*>(lua_touserdata(l, lua_upvalueindex(1)));
    std::string line;
    if (!std::getline(reader.stream, line)) {
        if (reader.stream.bad())
            return luaL_error(l, "Could not read the selected outfit file");
        return 0;
    }
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    if (reader.first && line.compare(0, 3, "\xef\xbb\xbf") == 0)
        line.erase(0, 3);
    reader.first = false;
    lua_pushlstring(l, line.data(), line.size());
    return 1;
}

void callParser(lua_State* l, int results)
{
    setInstructionHook(l, [](lua_State* active, lua_Debug*) { luaL_error(active, "saved outfit instruction limit exceeded"); }, 2000000);
    const int status = lua_pcall(l, 0, results, 0);
    setInstructionHook(l, nullptr, 0);
    if (status != LUA_OK) {
        const char* error = lua_tostring(l, -1);
        throw std::runtime_error(error ? error : "Could not run the original outfit parser");
    }
}

void loadParserCode(lua_State* l, std::string_view text, const char* label)
{
    if (text.substr(0, 3) == "\xef\xbb\xbf")
        text.remove_prefix(3);
    if (luaL_loadbufferx(l, text.data(), text.size(), label, "t") != LUA_OK)
        throw std::runtime_error("Could not compile the saved outfit Lua");
    callParser(l, 0);
}

std::vector<Outfit> readOutfits(const fs::path& input, const fs::path& module)
{
    OutfitReader reader{std::ifstream(input, std::ios::binary)};
    if (!reader.stream)
        throw std::runtime_error("Could not read the selected outfit file");
    std::ifstream script(module, std::ios::binary);
    if (!script)
        throw std::runtime_error("The original KJ preset module is unavailable");
    const std::string body((std::istreambuf_iterator<char>(script)), {});
    std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
    if (!state)
        throw std::runtime_error("Could not initialize the saved outfit Lua state");
    lua_State* l = state.get();
    for (const auto& library : {luaL_Reg{LUA_GNAME, luaopen_base}, luaL_Reg{LUA_TABLIBNAME, luaopen_table},
             luaL_Reg{LUA_STRLIBNAME, luaopen_string}, luaL_Reg{LUA_MATHLIBNAME, luaopen_math}}) {
        luaL_requiref(l, library.name, library.func, 1);
        lua_pop(l, 1);
    }
    for (const char* name : {"load", "loadfile", "dofile"}) {
        lua_pushnil(l);
        lua_setglobal(l, name);
    }
    lua_pushlightuserdata(l, &reader);
    lua_pushcclosure(l, readOutfitLine, 1);
    lua_setglobal(l, "readOutfitLine");
    loadParserCode(l, presetEnvironment, "PZ: RE saved outfits");
    loadParserCode(l, body, "@KJCS_Presets.lua");
    lua_getglobal(l, "KJCS");
    lua_getfield(l, -1, "V");
    lua_getfield(l, -1, "presets");
    callParser(l, 2);
    if (!lua_istable(l, -2) || !lua_istable(l, -1))
        throw std::runtime_error("KJ Character Studio did not return its preset list");
    std::vector<Outfit> outfits;
    const size_t length = lua_rawlen(l, -2);
    for (size_t i = 1; i <= length; ++i) {
        lua_rawgeti(l, -2, static_cast<lua_Integer>(i));
        size_t nameLength = 0;
        const char* name = lua_tolstring(l, -1, &nameLength);
        if (!name)
            throw std::runtime_error("KJ Character Studio returned an invalid outfit name");
        lua_pushvalue(l, -1);
        lua_rawget(l, -3);
        size_t buildLength = 0;
        const char* build = lua_tolstring(l, -1, &buildLength);
        if (!build)
            throw std::runtime_error("KJ Character Studio returned an invalid outfit");
        outfits.push_back({std::string(name, nameLength), std::string(build, buildLength)});
        lua_pop(l, 2);
    }
    return outfits;
}

using Property = std::pair<std::string_view, std::string_view>;

std::vector<Property> properties(std::string_view line)
{
    std::vector<Property> fields;
    while (!line.empty()) {
        const size_t end = line.find(';');
        const auto entry = line.substr(0, end);
        const size_t equals = entry.find('=');
        if (equals != std::string_view::npos)
            fields.emplace_back(entry.substr(0, equals), entry.substr(equals + 1));
        if (end == std::string_view::npos)
            break;
        line.remove_prefix(end + 1);
    }
    return fields;
}

bool color(std::string_view text, std::array<float, 3>& rgb)
{
    for (size_t i = 0; i < rgb.size(); ++i) {
        const auto number = std::from_chars(text.data(), text.data() + text.size(), rgb[i]);
        if (number.ec != std::errc{} || !std::isfinite(rgb[i]) || rgb[i] < 0 || rgb[i] > 1)
            return false;
        if (i == rgb.size() - 1)
            return number.ptr == text.data() + text.size();
        if (number.ptr == text.data() + text.size() || *number.ptr != ',')
            return false;
        text.remove_prefix(static_cast<size_t>(number.ptr - text.data()) + 1);
    }
    return false;
}

int skinIndex(const std::array<float, 3>& rgb)
{
    // The five stock swatches used by both the Build 42 editor and PZ: RE.
    constexpr std::array<float, 3> swatches[] = {
        {1.f, .91f, .72f}, {.98f, .79f, .49f}, {.8f, .65f, .45f}, {.54f, .38f, .25f}, {.36f, .25f, .14f}
    };
    float closest = 4;
    int selected = 1;
    for (int i = 0; i < 5; ++i) {
        const auto& entry = swatches[i];
        const float difference = std::abs(rgb[0] - entry[0]) + std::abs(rgb[1] - entry[1]) + std::abs(rgb[2] - entry[2]);
        if (difference < closest) {
            closest = difference;
            selected = i + 1;
        }
    }
    return selected;
}

bool usable(std::string_view value)
{
    return value.find_first_of(std::string_view("\r\n\0", 3)) == std::string_view::npos;
}

void append(std::string& text, std::string_view key, std::string_view value)
{
    text.append(key);
    text.push_back('=');
    text.append(value);
    text.push_back(';');
}

struct Appearance {
    std::string line;
    size_t skipped = 0;
};

Appearance translate(const unsigned char* image, std::string_view previous, std::string_view outfit)
{
    Appearance result;
    std::unordered_map<std::string_view, std::string> edits;
    std::vector<std::string> wardrobe;
    ItemEdits items(image);
    for (const auto& [name, value] : properties(outfit)) {
        std::array<float, 3> rgb{};
        if (!usable(value)) {
            ++result.skipped;
        } else if (name == "skincolor" && color(value, rgb)) {
            edits["skin"] = std::to_string(skinIndex(rgb));
        } else if (name == "gender" || name == "stubble" || name == "chesthair" || name == "beardstubble") {
            if (value == "1" || value == "2")
                edits[name] = value;
            else
                ++result.skipped;
        } else if (name == "name" || name == "hair" || name == "beard" || name == "voiceStyle") {
            edits[name] = value;
        } else if (name == "voicePitch") {
            float pitch = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), pitch);
            if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() &&
                std::isfinite(pitch) && pitch >= -100 && pitch <= 100)
                edits[name] = std::to_string(std::lround(pitch));
            else
                ++result.skipped;
        } else {
            const auto delimiter = value.find('|');
            auto id = value.substr(0, delimiter);
            if (id.substr(0, 5) != "Base." || !items.get(id)) {
                ++result.skipped;
                continue;
            }
            id.remove_prefix(5);
            std::string appearance(id);
            if (delimiter != std::string_view::npos) {
                const auto tint = value.substr(delimiter + 1);
                if (color(tint, rgb))
                    appearance.append(value.substr(delimiter));
                else
                    ++result.skipped;
            }
            wardrobe.push_back(std::move(appearance));
        }
    }
    if (edits.empty() && wardrobe.empty())
        throw std::runtime_error("The selected outfit has no native appearance fields");
    for (const auto& [name, value] : properties(previous)) {
        if (edits.count(name) == 0 && (wardrobe.empty() || (name != "wear" && name != "hook")))
            append(result.line, name, value);
    }
    for (const auto& [name, value] : edits)
        append(result.line, name, value);
    for (const auto& item : wardrobe)
        append(result.line, "wear", item);
    return result;
}

// The version-2 native character record is passed by address. The game's helpers own its strings.
struct alignas(16) NativeCharacter {
    std::array<unsigned char, 0xc0> bytes{};
};

class CharacterSnapshot {
public:
    CharacterSnapshot(const unsigned char* base, void* ctx) : image(base), context(ctx) {}
    ~CharacterSnapshot()
    {
        forkFunction<void (*)(NativeCharacter*, void*)>(image, 0x1ef070)(&record, context);
    }

    void capture()
    {
        forkFunction<void (*)(NativeCharacter*, int64_t, int64_t, void*)>(image, 0x1f2460)(&record, 0, 0, context);
    }

    std::string describe() const
    {
        OdinString text{};
        forkFunction<void (*)(OdinString*, const NativeCharacter*, void*)>(image, 0x1ef230)(&text, &record, context);
        if (!text.data || text.length < 1 || text.length > 1024 * 1024)
            throw std::runtime_error("Could not read the live character");
        return std::string(text.data, static_cast<size_t>(text.length));
    }

    void load(std::string_view look)
    {
        const auto text = odinString(look);
        forkFunction<void (*)(NativeCharacter*, const OdinString*, void*, void*)>(image, 0x1f0230)(&record, &text, nullptr, context);
        forkFunction<void (*)(const NativeCharacter*, void*)>(image, 0x1f1ff0)(&record, context);
    }

private:
    const unsigned char* image;
    void* context;
    NativeCharacter record;
};

fs::path selectOutfitFile()
{
    std::array<wchar_t, 32768> name{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = L"Saved outfit files (*.txt)\0*.txt\0\0";
    dialog.lpstrFile = name.data();
    dialog.nMaxFile = static_cast<DWORD>(name.size());
    dialog.lpstrTitle = L"Open KJ Character Studio outfits";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&dialog) ? fs::path(name.data()) : fs::path{};
}

class OutfitControls {
public:
    void draw(const unsigned char* image, const PanelRect& panel, float scale, void* context)
    {
        if (module.empty() || !std::isfinite(scale) || scale <= 0 || panel.width <= 0 || panel.height <= 0)
            return;
        const float x = panel.x + 12 * scale;
        const float height = 28 * scale;
        const float y = panel.y + panel.height - 66 * scale;
        try {
            if (button(image, "kj_outfits_open", "Open KJ outfits", {x, y, 126 * scale, height}, scale, context)) {
                const fs::path file = selectOutfitFile();
                if (!file.empty()) {
                    outfits = readOutfits(file, module);
                    selected = 0;
                    status = outfits.empty() ? "No outfits found" : "";
                }
            }
            if (!outfits.empty()) {
                if (button(image, "kj_outfits_previous", "<", {x + 132 * scale, y, height, height}, scale, context)) {
                    selected = selected == 0 ? outfits.size() - 1 : selected - 1;
                    status.clear();
                }
                if (button(image, "kj_outfits_next", ">", {x + 164 * scale, y, height, height}, scale, context)) {
                    selected = (selected + 1) % outfits.size();
                    status.clear();
                }
                if (button(image, "kj_outfits_apply", "Apply outfit", {x + 198 * scale, y, 98 * scale, height}, scale, context)) {
                    CharacterSnapshot current(image, context);
                    current.capture();
                    const auto look = translate(image, current.describe(), outfits[selected].appearance);
                    CharacterSnapshot replacement(image, context);
                    replacement.load(look.line);
                    status = look.skipped == 0 ? "Outfit applied" :
                        "Outfit applied. " + std::to_string(look.skipped) + " unsupported choices";
                    log("Original KJ saved outfit applied to the native character editor", outfits[selected].name.c_str());
                }
            }
        } catch (const std::exception& error) {
            log("Could not apply KJ saved outfit", error.what());
            status = "Could not read or apply the outfit";
        }
        if (!outfits.empty())
            label(image, "kj_outfit_name", outfits[selected].name, x, y - 22 * scale, scale, 0, context);
        if (!status.empty())
            label(image, "kj_outfit_status", status, x, y + height + 3 * scale, scale, 0, context);
    }

    fs::path module;

private:
    static void label(const unsigned char* image, std::string_view id, std::string_view text, float x, float y,
        float scale, int64_t alignment, void* context)
    {
        using DrawText = void (*)(const OdinString*, const OdinString*, float, float, float, const float*, int64_t, float, bool, void*);
        constexpr float ink[] = {.92f, .92f, .92f, 1};
        const auto name = odinString(id);
        const auto content = odinString(text);
        forkFunction<DrawText>(image, 0x1f93e0)(&name, &content, x, y, 15 * scale, ink, alignment, 0, false, context);
    }

    static bool button(const unsigned char* image, std::string_view id, std::string_view text,
        const PanelRect& rect, float scale, void* context)
    {
        using DrawButton = void (*)(void*, const OdinString*, const PanelRect*, const float*, const float*, float, const float*, void*);
        alignas(16) unsigned char signal[64]{};
        constexpr float fill[] = {.15f, .15f, .15f, 1};
        constexpr float hover[] = {.26f, .25f, .19f, 1};
        constexpr float stroke[] = {.42f, .42f, .42f, 1};
        const auto key = odinString(id);
        forkFunction<DrawButton>(image, 0x1f92a0)(signal, &key, &rect, fill, hover, scale, stroke, context);
        std::string labelId = std::string(id) + "_text";
        label(image, labelId, text, rect.x + rect.width * .5f, rect.y + 4 * scale, scale, 1, context);
        return (signal[24] & 0x40) != 0;
    }

    std::vector<Outfit> outfits;
    std::string status;
    size_t selected = 0;
};

OutfitControls controls;
}

void prepareCharacterOutfits(const std::vector<LuaSource>& sources)
{
    const auto file = std::find_if(sources.begin(), sources.end(),
        [](const LuaSource& source) { return source.module == "KJCS/KJCS_Presets"; });
    fs::path module;
    if (file != sources.end()) {
        module = file->path;
    } else {
        // The previous runtime profiles record the original Core and Avatar modules.
        const auto core = std::find_if(sources.begin(), sources.end(),
            [](const LuaSource& source) { return source.module == "KJCS/KJCS_Core"; });
        if (core != sources.end())
            module = core->path.parent_path() / L"KJCS_Presets.lua";
    }
    std::error_code error;
    if (fs::is_regular_file(module, error)) {
        controls.module = std::move(module);
        log("Original KJ saved outfit reader available in the native Appearance tab");
    }
}
}

extern "C" __declspec(dllexport) void PzreCharacterAppearance(const pzre::PanelRect* panel, float scale, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using AppearancePanel = void (*)(const pzre::PanelRect*, float, void*);
    pzre::forkFunction<AppearancePanel>(image, 0x203af0)(panel, scale, context);
    pzre::controls.draw(image, *panel, scale, context);
}

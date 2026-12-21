#include "offline_text.hpp"
#include "ui_text.hpp"
#include "fjl_runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <stdexcept>

namespace pzre {
namespace {
constexpr const char* fontNames[] = {
    "Small", "Medium", "Large", "Massive", "MainMenu1", "MainMenu2", "Cred1", "Cred2",
    "NewSmall", "NewMedium", "NewLarge", "Code", "CodeSmall", "CodeMedium", "CodeLarge",
    "MediumNew", "AutoNormSmall", "AutoNormMedium", "AutoNormLarge", "Dialogue", "Intro",
    "Handwritten", "DebugConsole", "Title", "SdfRegular", "SdfBold", "SdfItalic", "SdfBoldItalic",
    "SdfOldRegular", "SdfOldBold", "SdfOldItalic", "SdfOldBoldItalic", "SdfRobertoSans", "SdfCaveat"
};

int number(std::string_view line, std::string_view field)
{
    const size_t pos = line.find(field);
    if (pos == std::string_view::npos)
        throw std::runtime_error("Missing field in stock font data");
    int value = 0;
    const auto end = line.data() + line.size();
    if (std::from_chars(line.data() + pos + field.size(), end, value).ec != std::errc())
        throw std::runtime_error("Invalid field in stock font data");
    return value;
}

unsigned kerningPair(unsigned first, unsigned second) noexcept
{
    return first << 16 | second;
}

std::wstring wideText(lua_State* l, int index)
{
    size_t length = 0;
    const char* text = luaL_checklstring(l, index, &length);
    const auto translated = offlineText({text, length});
    if (!translated.empty()) { text = translated.data(); length = translated.size(); }
    const auto bytes = static_cast<int>(length);
    if (bytes == 0)
        return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, text, bytes, nullptr, 0);
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, bytes, result.data(), count);
    return result;
}

std::string lineBreaks(std::string text)
{
    for (const char* tag : {"<br>", "<BR>"}) {
        size_t next = 0;
        while ((next = text.find(tag, next)) != std::string::npos)
            text.replace(next++, 4, "\n");
    }
    return text;
}

std::string formatTranslation(lua_State* l, const std::string& text)
{
    const int supplied = lua_gettop(l);
    int next = 2;
    std::string result;
    result.reserve(text.size());
    for (size_t index = 0; index < text.size(); ++index) {
        int argument = 0;
        if (text[index] == '%' && index + 1 < text.size()) {
            const char token = text[index + 1];
            if (token == '%') {
                ++index;
            } else if (token >= '1' && token <= '9') {
                argument = 1 + token - '0';
                ++index;
                if (text.compare(index + 1, 2, "$s") == 0)
                    index += 2;
            } else if (token == 's') {
                argument = next++;
                ++index;
            }
        }
        if (!argument) {
            result.push_back(text[index]);
            continue;
        }
        if (argument > supplied)
            return text;
        if (lua_isnil(l, argument))
            continue;
        int integer = 0;
        if (lua_type(l, argument) == LUA_TNUMBER) {
            const auto value = lua_tointegerx(l, argument, &integer);
            if (integer) {
                result += std::to_string(value);
                continue;
            }
        }
        size_t size = 0;
        const char* value = luaL_tolstring(l, argument, &size);
        result.append(value, size);
        lua_pop(l, 1);
    }
    return result;
}
}

UiText::Font::Font(const fs::path& file)
{
    std::ifstream input(file);
    std::string line;
    while (std::getline(input, line)) {
        if (line.rfind("char ", 0) == 0) {
            const auto id = static_cast<unsigned>(number(line, " id="));
            if (id > UINT16_MAX)
                continue;
            const Glyph glyph{number(line, " width="), number(line, " xadvance="),
                number(line, " height="), number(line, " yoffset=")};
            glyphs.emplace(id, glyph);
            if (id != ' ')
                height = std::max(height, glyph.height + glyph.offset);
        } else if (line.rfind("kerning ", 0) == 0) {
            const auto first = static_cast<unsigned>(number(line, " first="));
            const auto second = static_cast<unsigned>(number(line, " second="));
            if (first <= UINT16_MAX && second <= UINT16_MAX)
                kerning.emplace(kerningPair(first, second), number(line, " amount="));
        }
    }
    if (glyphs.empty())
        throw std::runtime_error("Cannot read stock font metrics: " + file.u8string());
}

int UiText::Font::width(std::wstring_view text) const
{
    int longest = 0;
    int line = 0;
    unsigned previous = UINT16_MAX;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned id = text[i];
        if (id == '\n') {
            line = 0;
        } else if (const auto glyph = glyphs.find(id); glyph != glyphs.end()) {
            if (const auto pair = kerning.find(kerningPair(previous, id)); pair != kerning.end())
                line += pair->second;
            line += i + 1 == text.size() ? glyph->second.width : glyph->second.advance;
            longest = std::max(longest, line);
            previous = id;
        }
    }
    return longest;
}

int UiText::Font::textHeight(std::wstring_view text, bool actual, bool offset) const
{
    if (!actual && !offset)
        return (1 + static_cast<int>(std::count(text.begin(), text.end(), L'\n'))) * height;
    int bottom = 0;
    int top = 1000000;
    for (const unsigned id : text) {
        if (id == '\n') {
            bottom = 0;
        } else if (id != ' ') {
            const auto glyph = glyphs.find(id);
            if (glyph != glyphs.end()) {
                bottom = std::max(bottom, glyph->second.height + glyph->second.offset);
                top = std::min(top, glyph->second.offset);
            }
        }
    }
    return actual ? bottom - top : top;
}

const UiText::Font& UiText::font(const char* name)
{
    auto selected = fontFiles.find(name);
    if (selected == fontFiles.end())
        selected = fontFiles.find("Small");
    const auto& file = selected->second;
    const auto key = file.wstring();
    auto loaded = fonts.find(key);
    if (loaded == fonts.end()) {
        for (const auto* folder : {L"fonts/EN/1x", L"fonts/EN", L"fonts", L""}) {
            auto path = media / folder / file;
            if (fs::is_regular_file(path)) {
                loaded = fonts.try_emplace(key, path).first;
                break;
            }
        }
    }
    if (loaded == fonts.end())
        throw std::runtime_error("Stock font data is unavailable: " + file.u8string());
    return loaded->second;
}

int UiText::fontFromString(lua_State* l)
{
    const char* name = luaL_checkstring(l, 1);
    for (const auto* fontName : fontNames) {
        if (std::string_view(name) == fontName) {
            lua_pushstring(l, fontName);
            return 1;
        }
    }
    lua_pushnil(l);
    return 1;
}

int UiText::textManager(lua_State* l)
{
    lua_pushvalue(l, lua_upvalueindex(1));
    return 1;
}

int UiText::measure(lua_State* l)
{
    auto& ui = *static_cast<UiText*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto kind = static_cast<Measurement>(lua_tointeger(l, lua_upvalueindex(2)));
    if (kind != Measurement::LineHeight && kind != Measurement::FontBox &&
        (lua_isnoneornil(l, 3) || (kind != Measurement::Width && lua_isnoneornil(l, 2)))) {
        lua_pushinteger(l, 0);
        return 1;
    }
    const char* name = luaL_optstring(l, 2, "Small");
    try {
        const auto& font = ui.font(name);
        if (kind == Measurement::LineHeight || kind == Measurement::FontBox) {
            lua_pushinteger(l, kind == Measurement::FontBox ? stockMeasureFont(name, font.height) : font.height);
            return 1;
        }
        const auto text = wideText(l, 3);
        if (kind == Measurement::Width)
            lua_pushinteger(l, font.width(text));
        else if (kind == Measurement::CentreOffset)
            lua_pushinteger(l, font.textHeight(text, false, true) -
                (font.textHeight(text, false, false) - font.textHeight(text, true, false)) / 2);
        else
            lua_pushinteger(l, font.textHeight(text,
                kind == Measurement::ActualHeight || (kind == Measurement::Height && lua_toboolean(l, 4)),
                kind == Measurement::YOffset || (kind == Measurement::Height && lua_toboolean(l, 5))));
        return 1;
    }
    catch (const std::exception& error) {
        lua_pushstring(l, error.what());
    }
    return lua_error(l);
}

void UiText::loadTranslations(const fs::path& source)
{
    constexpr uint32_t magic = 0x31545a50;  // PZT1 (little endian)
    std::ifstream input(source, std::ios::binary);
    const auto length = fs::file_size(source);
    uintmax_t remaining = length;
    auto number = [&] {
        uint32_t value = 0;
        if (remaining < sizeof value || !input.read(reinterpret_cast<char*>(&value), sizeof value))
            throw std::runtime_error("Invalid stock translation table");
        remaining -= sizeof value;
        return value;
    };
    auto text = [&] {
        const uint32_t size = number();
        if (size > remaining)
            throw std::runtime_error("Invalid stock translation string");
        std::string value(size, '\0');
        if (!input.read(value.data(), size))
            throw std::runtime_error("Cannot read stock translation string");
        remaining -= size;
        return value;
    };
    if (number() != magic)
        throw std::runtime_error("Unsupported stock translation table");
    const auto count = number();
    if (count > remaining / 8)
        throw std::runtime_error("Invalid stock translation count");
    std::unordered_map<std::string, std::string> loaded;
    loaded.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        auto key = text();
        loaded.emplace(std::move(key), lineBreaks(text()));
    }
    translations = std::move(loaded);
}

int UiText::getText(lua_State* l)
{
    const auto& ui = *static_cast<const UiText*>(lua_touserdata(l, lua_upvalueindex(1)));
    size_t size = 0;
    const char* key = luaL_checklstring(l, 1, &size);
    const bool orNull = lua_toboolean(l, lua_upvalueindex(2)) != 0;
    try {
        const std::string id(key, size);
        const auto found = ui.translations.find(id);
        // EFZ infers a user denial from a missing export alone. Keep its dialog,
        // title, feature list and preferences. Only correct the English diagnosis
        // if this JVM's loader actually reported a missing game class or method.
        if (found != ui.translations.end() &&
                ((id == "UI_TW_JavaBlocked" && found->second.find("denied or not approved") != std::string::npos) ||
                 (id == "UI_TW_JavaAllow" && found->second.find("hold Shift") != std::string::npos))) {
            auto target = missingFjlPatchTarget("EscapeFromZomboidFirearms");
            if (!target.empty()) {
                target.erase(0, target.rfind('.') + 1);
                std::replace(target.begin(), target.end(), '#', '.');
                if (id == "UI_TW_JavaBlocked")
                    lua_pushfstring(l, "PZRE could not load EFZ Java. The bridge lacks %s.", target.c_str());
                else
                    lua_pushliteral(l, "This needs a bridge update. Leave your ZombieBuddy approvals unchanged.");
                return 1;
            }
        }
        if (found == ui.translations.end() && orNull) {
            lua_pushnil(l);
        } else {
            const auto text = formatTranslation(l, found == ui.translations.end() ? id : found->second);
            lua_pushlstring(l, text.data(), text.size());
        }
        return 1;
    }
    catch (const std::exception& failure) {
        lua_pushstring(l, failure.what());
    }
    return lua_error(l);
}

std::optional<std::string_view> UiText::itemName(const std::string& fullType) const noexcept
{
    const auto found = translations.find(fullType);
    return found == translations.end() ? std::nullopt : std::optional<std::string_view>(found->second);
}

void UiText::expose(lua_State* l, const fs::path& mediaRoot, const fs::path& translationsFile, const std::string& language)
{
    if (!translationsFile.empty()) {
        try { loadTranslations(translationsFile); }
        catch (const std::exception& error) { log("Localization unavailable", error.what()); }
    }
    for (const bool nullable : {false, true}) {
        lua_pushlightuserdata(l, this);
        lua_pushboolean(l, nullable);
        lua_pushcclosure(l, getText, 2);
        lua_setglobal(l, nullable ? "getTextOrNull" : "getText");
    }
    lua_newtable(l);
    for (const auto* name : fontNames) {
        lua_pushstring(l, name);
        lua_setfield(l, -2, name);
    }
    lua_pushcfunction(l, fontFromString);
    lua_setfield(l, -2, "FromString");
    lua_setglobal(l, "UIFont");

    if (mediaRoot.empty())
        return;
    media = mediaRoot;
    auto catalog = media / L"fonts" / fs::u8path(language) / L"fonts.txt";
    if (!fs::is_regular_file(catalog)) catalog = media / L"fonts/EN/fonts.txt";
    std::ifstream input(catalog);
    std::string token, name;
    while (input >> token) {
        if (token == "font") {
            input >> name;
        } else if (token == "fnt" && !name.empty()) {
            std::string equals, file;
            if (input >> equals >> file && equals == "=" && file.size() > 1 && file.back() == ',') {
                file.pop_back();
                auto path = fs::u8path(file);
                if (path == path.filename() && path.extension() == L".fnt")
                    fontFiles.emplace(name, std::move(path));
            }
        }
    }
    if (fontFiles.find("Small") == fontFiles.end())
        return;

    static const std::pair<const char*, Measurement> methods[] = {
        {"getFontHeight", Measurement::LineHeight}, {"MeasureFont", Measurement::FontBox}, {"MeasureStringX", Measurement::Width},
        {"MeasureStringY", Measurement::Height}, {"MeasureStringYReal", Measurement::ActualHeight},
        {"MeasureStringYOffset", Measurement::YOffset}, {"CentreStringYOffset", Measurement::CentreOffset}
    };
    lua_newtable(l);
    for (const auto& entry : methods) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, static_cast<int>(entry.second));
        lua_pushcclosure(l, measure, 2);
        lua_setfield(l, -2, entry.first);
    }
    lua_pushcfunction(l, [](lua_State* state) { lua_pushliteral(state, "Small"); return 1; });
    lua_setfield(l, -2, "getCurrentCodeFont");
    lua_pushcclosure(l, textManager, 1);
    lua_setglobal(l, "getTextManager");
}
}

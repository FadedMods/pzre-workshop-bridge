#pragma once

#include "runtime.hpp"

struct lua_State;

namespace pzre {
// Stock TextManager.MeasureFont: fixed box heights for the named fonts, else the line height.
// ISLabel sizes itself with it on every prerender.
inline int stockMeasureFont(std::string_view font, int lineHeight) noexcept
{
    if (font == "Small")
        return 10;
    if (font == "Dialogue" || font == "Medium")
        return 20;
    if (font == "Large")
        return 24;
    if (font == "Massive" || font == "MainMenu1" || font == "MainMenu2")
        return 30;
    return lineHeight;
}

class UiText {
public:
    void expose(lua_State* l, const fs::path& mediaRoot, const fs::path& translationsFile, const std::string& language);
    std::optional<std::string_view> itemName(const std::string& fullType) const noexcept;

private:
    struct Glyph {
        int width;
        int advance;
        int height;
        int offset;
    };

    struct Font {
        std::unordered_map<unsigned, Glyph> glyphs;
        std::unordered_map<unsigned, int> kerning;
        int height = 0;

        explicit Font(const fs::path& file);
        int width(std::wstring_view text) const;
        int textHeight(std::wstring_view text, bool actual, bool offset) const;
    };

    enum class Measurement { LineHeight, Width, Height, ActualHeight, YOffset, CentreOffset, FontBox };

    static int fontFromString(lua_State* l);
    static int textManager(lua_State* l);
    static int getText(lua_State* l);
    static int measure(lua_State* l);
    void loadTranslations(const fs::path& source);
    const Font& font(const char* name);

    fs::path media;
    std::unordered_map<std::string, fs::path> fontFiles;
    std::unordered_map<std::wstring, Font> fonts;
    std::unordered_map<std::string, std::string> translations;
};
}

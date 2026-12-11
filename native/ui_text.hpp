#pragma once

#include "runtime.hpp"

struct lua_State;

namespace pzre {
class UiText {
public:
    void expose(lua_State* l, const fs::path& mediaRoot, const fs::path& translationsFile);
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

    enum class Measurement { LineHeight, Width, Height, ActualHeight, YOffset, CentreOffset };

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

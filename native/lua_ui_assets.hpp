#pragma once
#include "runtime.hpp"
#include <array>

struct lua_State;

namespace pzre {
fs::path resolveConfiguredMedia(const fs::path& path);

inline constexpr wchar_t nativeUiAtlasImage[] = L"data/textures/ui/game_ui.png";

struct UiAtlasRegion {
    int x;
    int y;
    int width;
    int height;
    int offsetX = 0;
    int offsetY = 0;
};

std::optional<UiAtlasRegion> uiAtlasRegion(lua_State* l, int index) noexcept;
int uiTextureUsesLinearSampling(lua_State* l);

class LuaUiAssets {
public:
    void expose(lua_State* l, const Config& config, const fs::path& stock);
    const fs::path& atlasFile(lua_State* l, int index) const noexcept;
    int pushItemIcon(lua_State* l, std::string_view type) const;

private:
    struct Glyph {
        int width;
        int advance;
    };

    struct Font {
        fs::path path;
        int height = 0;
        bool loaded = false;
        std::unordered_map<int, Glyph> glyphs;
        std::unordered_map<uint64_t, int> kerning;
    };

    struct WidthEntry {
        const Font* font = nullptr;
        std::string text;
        int64_t width = 0;
    };
    std::array<WidthEntry, 512> widths;
    std::vector<fs::path> roots;
    std::map<fs::path, std::vector<fs::path>> directoryRoots;
    std::map<std::string, Font, std::less<>> fonts;
    std::unordered_map<std::string, UiAtlasRegion> atlas;
    std::unordered_map<std::string, UiAtlasRegion> itemIcons;
    fs::path itemAtlasFile;
    fs::path resolve(const fs::path& relative);
    void loadFonts(const std::string& language);
    void loadNativeAtlas();
    void loadItemIcons(const Config& config);
    const Font& font(lua_State* l, int argument);

    static int texture(lua_State* l);
    static int textureProperty(lua_State* l);
    static int fontFromEnum(lua_State* l);
    static int fontHeight(lua_State* l);
    static int measureString(lua_State* l);
};
}

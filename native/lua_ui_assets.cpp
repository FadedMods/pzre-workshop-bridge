#include "offline_text.hpp"
#include "lua_ui_assets.hpp"
#include "ui_text.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>
#include <string_view>

namespace pzre {
namespace {
constexpr char textureClass[] = "pzre.Texture";
char texturesKey;
char textureIdsKey;
char boundTextureKey;
char managerKey;

constexpr const char* names[] = {
    "Small", "Medium", "Large", "Massive", "MainMenu1", "MainMenu2", "Cred1", "Cred2", "NewSmall",
    "NewMedium", "NewLarge", "Code", "CodeSmall", "CodeMedium", "CodeLarge", "MediumNew",
    "AutoNormSmall", "AutoNormMedium", "AutoNormLarge", "Dialogue", "Intro", "Handwritten",
    "DebugConsole", "Title", "SdfRegular", "SdfBold", "SdfItalic", "SdfBoldItalic",
    "SdfOldRegular", "SdfOldBold", "SdfOldItalic", "SdfOldBoldItalic", "SdfRobertoSans", "SdfCaveat"
};

struct TextureInfo {
    uint32_t width;
    uint32_t height;
    std::optional<UiAtlasRegion> source;
    lua_Integer id = 0;
    bool linearMinification = false;
    bool linearMagnification = false;
    bool itemIcon = false;
};

void createTexture(lua_State* l, std::string_view name, TextureInfo image)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &textureIdsKey);
    const int textureIds = lua_gettop(l);
    image.id = static_cast<lua_Integer>(lua_rawlen(l, textureIds)) + 1;
    new (lua_newuserdatauv(l, sizeof(TextureInfo), 1)) TextureInfo(image);
    luaL_setmetatable(l, textureClass);
    lua_pushlstring(l, name.data(), name.size());
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_rawseti(l, textureIds, image.id);
    lua_remove(l, textureIds);
}

int bindTexture(lua_State* l)
{
    const auto id = luaL_checkinteger(l, 2);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &textureIdsKey);
    lua_rawgeti(l, -1, id);
    luaL_argcheck(l, id == 0 || luaL_testudata(l, -1, textureClass), 2, "unknown texture ID");
    lua_rawsetp(l, LUA_REGISTRYINDEX, &boundTextureKey);
    return 0;
}

int setTextureParameter(lua_State* l)
{
    constexpr int texture2D = 0x0de1;
    constexpr int magnificationFilter = 0x2800;
    constexpr int minificationFilter = 0x2801;
    constexpr int nearest = 0x2600;
    constexpr int linear = 0x2601;
    const auto target = luaL_checkinteger(l, 2);
    const auto parameter = luaL_checkinteger(l, 3);
    const auto filter = luaL_checkinteger(l, 4);
    luaL_argcheck(l, target == texture2D, 2, "expected GL_TEXTURE_2D");
    luaL_argcheck(l, parameter == magnificationFilter || parameter == minificationFilter, 3,
        "expected a texture sampling filter");
    luaL_argcheck(l, filter == nearest || filter == linear, 4, "expected GL_NEAREST or GL_LINEAR");
    lua_rawgetp(l, LUA_REGISTRYINDEX, &boundTextureKey);
    auto* texture = static_cast<TextureInfo*>(luaL_testudata(l, -1, textureClass));
    if (!texture)
        return luaL_error(l, "no 2D texture bound");
    if (parameter == magnificationFilter)
        texture->linearMagnification = filter == linear;
    else
        texture->linearMinification = filter == linear;
    return 0;
}

std::optional<TextureInfo> readPngDimensions(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return std::nullopt;
    std::array<unsigned char, 24> header{};
    constexpr std::array<unsigned char, 16> signature{
        137, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'
    };
    if (!stream.read(reinterpret_cast<char*>(header.data()), header.size()) ||
        !std::equal(signature.begin(), signature.end(), header.begin()))
        return std::nullopt;
    const auto read = [&](size_t index) {
        uint32_t value = 0;
        for (size_t i = index; i < index + 4; ++i)
            value = (value << 8) | header[i];
        return value;
    };
    const TextureInfo result{read(16), read(20), std::nullopt};
    return result.width > 0 && result.height > 0 && result.width <= 65535 && result.height <= 65535 ?
        std::optional<TextureInfo>(result) : std::nullopt;
}

std::string_view trim(std::string_view line)
{
    const auto start = line.find_first_not_of(" \t\r\n");
    return start == std::string_view::npos ? std::string_view{} :
        line.substr(start, line.find_last_not_of(" \t\r\n") - start + 1);
}

int number(std::string_view line, std::string_view name)
{
    const auto position = line.find(name);
    if (position == std::string_view::npos)
        return 0;
    int result = 0;
    std::from_chars(line.data() + position + name.size(), line.data() + line.size(), result);
    return result;
}

uint64_t key(int first, int second)
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(first)) << 32) | static_cast<uint32_t>(second);
}

int textManager(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &managerKey);
    return 1;
}

int fontByName(lua_State* l)
{
    const std::string_view name(luaL_checkstring(l, 1));
    if (std::find(std::begin(names), std::end(names), name) != std::end(names))
        lua_pushlstring(l, name.data(), name.size());
    else
        lua_pushnil(l);
    return 1;
}

void canonicalize(std::vector<fs::path>& roots)
{
    for (auto& path : roots) {
        std::error_code error;
        auto canonical = fs::canonical(path, error);
        path = error ? fs::path{} : std::move(canonical);
    }
    roots.erase(std::remove(roots.begin(), roots.end(), fs::path{}), roots.end());
}

fs::path resolveMedia(const std::vector<fs::path>& roots, const fs::path& relative)
{
    if (relative.empty() || relative.has_root_path())
        return {};
    for (const auto& part : relative) {
        if (part == L"..")
            return {};
    }
    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        std::error_code error;
        const auto candidate = *it / relative;
        if (!fs::is_regular_file(candidate, error))
            continue;
        const auto source = fs::canonical(candidate, error);
        if (error || !fs::is_regular_file(source, error))
            continue;
        const auto inside = source.lexically_relative(*it);
        if (!inside.empty() && *inside.begin() != L"..")
            return source;
    }
    return {};
}
}

fs::path resolveConfiguredMedia(const fs::path& path)
{
    static const auto roots = [] {
        auto result = modMediaRoots();
        auto stock = stockMediaRoot();
        if (!stock.empty())
            result.insert(result.begin(), std::move(stock));
        canonicalize(result);
        return result;
    }();
    auto first = path.begin();
    if (first == path.end() || *first != L"media")
        return resolveMedia(roots, path);
    fs::path relative;
    while (++first != path.end())
        relative /= *first;
    return resolveMedia(roots, relative);
}

std::optional<UiAtlasRegion> uiAtlasRegion(lua_State* l, int index) noexcept
{
    const auto* texture = static_cast<const TextureInfo*>(luaL_testudata(l, index, textureClass));
    return texture ? texture->source : std::nullopt;
}

const fs::path& LuaUiAssets::atlasFile(lua_State* l, int index) const noexcept
{
    static const fs::path uiAtlas(nativeUiAtlasImage);
    const auto* texture = static_cast<const TextureInfo*>(luaL_testudata(l, index, textureClass));
    return texture && texture->itemIcon ? itemAtlasFile : uiAtlas;
}

int LuaUiAssets::pushItemIcon(lua_State* l, std::string_view type) const
{
    const auto found = itemIcons.find(std::string(type));
    if (found == itemIcons.end()) {
        lua_pushnil(l);
        return 1;
    }
    std::string name = "Item_";
    name += type;
    lua_rawgetp(l, LUA_REGISTRYINDEX, &texturesKey);
    const int cache = lua_gettop(l);
    lua_getfield(l, cache, name.c_str());
    if (!luaL_testudata(l, -1, textureClass)) {
        lua_pop(l, 1);
        const auto& source = found->second;
        TextureInfo image{static_cast<uint32_t>(source.width), static_cast<uint32_t>(source.height), source};
        image.itemIcon = true;
        createTexture(l, name, image);
        lua_pushvalue(l, -1);
        lua_setfield(l, cache, name.c_str());
    }
    lua_remove(l, cache);
    return 1;
}

int uiTextureUsesLinearSampling(lua_State* l)
{
    const auto& texture = *static_cast<const TextureInfo*>(luaL_checkudata(l, 1, textureClass));
    const auto width = luaL_checknumber(l, 2);
    const auto height = luaL_checknumber(l, 3);
    const bool magnified = width >= texture.width && height >= texture.height;
    lua_pushboolean(l, magnified ? texture.linearMagnification : texture.linearMinification);
    return 1;
}

void LuaUiAssets::expose(lua_State* l, const Config& config, const fs::path& stock)
{
    directoryRoots.clear();
    roots = config.mediaRoots;
    if (roots.empty()) {
        for (const auto& script : config.lua) {
            auto parent = script.path.parent_path();
            while (parent.has_parent_path() && parent.parent_path() != parent && parent.filename() != L"media")
                parent = parent.parent_path();
            if (parent.filename() == L"media" && std::find(roots.begin(), roots.end(), parent) == roots.end())
                roots.push_back(parent);
        }
    }
    if (!stock.empty())
        roots.insert(roots.begin(), stock);
    // Bridge-owned media (menu branding) shipped in the runtime folder.
    if (!config.profilePath.empty()) {
        auto brandRoot = config.profilePath.parent_path() / "media";
        if (std::find(roots.begin(), roots.end(), brandRoot) == roots.end())
            roots.push_back(std::move(brandRoot));
    }
    canonicalize(roots);
    loadFonts(config.language);
    if (bridgeLayout() || eightELayout())
        loadNativeAtlas();
    loadItemIcons(config);

    lua_newtable(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &texturesKey);
    lua_newtable(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &textureIdsKey);
    luaL_newmetatable(l, textureClass);
    lua_pushliteral(l, "Texture");
    lua_setfield(l, -2, "__metatable");
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    for (const auto& field : {std::pair{"getName", 0}, std::pair{"getWidth", 1}, std::pair{"getHeight", 2},
            std::pair{"getWidthOrig", 1}, std::pair{"getHeightOrig", 2},
            std::pair{"getOffsetX", 3}, std::pair{"getOffsetY", 4}, std::pair{"getID", 5}, std::pair{"pzreBounds", 6}}) {
        lua_pushinteger(l, field.second);
        lua_pushcclosure(l, textureProperty, 1);
        lua_setfield(l, -2, field.first);
    }
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
    lua_setfield(l, -2, "isReady");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushvalue(state, 1); return 1; });
    lua_setfield(l, -2, "splitIcon");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto& image = *static_cast<const TextureInfo*>(luaL_checkudata(state, 1, textureClass));
        size_t length = 0;
        const char* name = luaL_checklstring(state, 2, &length);
        const auto x = luaL_checkinteger(state, 3);
        const auto y = luaL_checkinteger(state, 4);
        const auto width = luaL_checkinteger(state, 5);
        const auto height = luaL_checkinteger(state, 6);
        if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
            x > static_cast<lua_Integer>(image.width) || y > static_cast<lua_Integer>(image.height) ||
            width > static_cast<lua_Integer>(image.width) - x || height > static_cast<lua_Integer>(image.height) - y)
            return luaL_error(state, "texture split is outside the image");
        TextureInfo child = image;
        child.width = static_cast<uint32_t>(width);
        child.height = static_cast<uint32_t>(height);
        UiAtlasRegion region = image.source.value_or(UiAtlasRegion{0, 0, static_cast<int>(image.width), static_cast<int>(image.height)});
        region.x += static_cast<int>(x);
        region.y += static_cast<int>(y);
        region.width = static_cast<int>(width);
        region.height = static_cast<int>(height);
        child.source = region;
        child.itemIcon = false;
        createTexture(state, {name, length}, std::move(child));
        return 1;
    });
    lua_setfield(l, -2, "split");
    lua_pop(l, 1);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, texture, 1);
    lua_setglobal(l, "getTexture");

    lua_newtable(l);
    const luaL_Reg rendererMethods[] = {{"glBind", bindTexture}, {"glTexParameteri", setTextureParameter},
        {nullptr, nullptr}};
    luaL_newlib(l, rendererMethods);
    lua_setfield(l, -2, "instance");
    lua_setglobal(l, "SpriteRenderer");

    lua_newtable(l);
    for (const char* name : names) {
        lua_pushstring(l, name);
        lua_setfield(l, -2, name);
    }
    lua_pushcfunction(l, fontByName);
    lua_setfield(l, -2, "FromString");
    lua_setglobal(l, "UIFont");

    lua_newtable(l);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, fontFromEnum, 1);
    lua_setfield(l, -2, "getFontFromEnum");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, fontHeight, 1);
    lua_setfield(l, -2, "getFontHeight");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, [](lua_State* state) {
        auto& asset = *static_cast<LuaUiAssets*>(lua_touserdata(state, lua_upvalueindex(1)));
        const char* name = lua_type(state, 2) == LUA_TSTRING ? lua_tostring(state, 2) : "Small";
        lua_pushinteger(state, stockMeasureFont(name, asset.font(state, 2).height));
        return 1;
    }, 1);
    lua_setfield(l, -2, "MeasureFont");
    lua_pushlightuserdata(l, this);
    lua_pushboolean(l, false);
    lua_pushcclosure(l, measureString, 2);
    lua_setfield(l, -2, "MeasureStringX");
    lua_pushlightuserdata(l, this);
    lua_pushboolean(l, true);
    lua_pushcclosure(l, measureString, 2);
    lua_setfield(l, -2, "MeasureStringY");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushliteral(state, "Small"); return 1; });
    lua_setfield(l, -2, "getCurrentCodeFont");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
    lua_setfield(l, -2, "isUsingNonEnglishFonts");
    lua_rawsetp(l, LUA_REGISTRYINDEX, &managerKey);
    lua_pushcfunction(l, textManager);
    lua_setglobal(l, "getTextManager");
    lua_newtable(l);
    lua_pushcfunction(l, textManager);
    lua_setfield(l, -2, "getInstance");
    lua_setglobal(l, "TextManager");
}

fs::path LuaUiAssets::resolve(const fs::path& relative)
{
    // Selection roots stay fixed for this Lua state. Skip mods without the
    // requested directory, preserving priority and canonical checks on hits.
    if (roots.size() < 8 || !relative.has_parent_path() || relative.has_root_path())
        return resolveMedia(roots, relative);
    const auto directory = relative.parent_path();
    if (const auto found = directoryRoots.find(directory); found != directoryRoots.end())
        return resolveMedia(found->second, relative);
    if (directoryRoots.size() >= 2048 || directory.native().size() > 256)
        return resolveMedia(roots, relative);
    for (const auto& part : directory)
        if (part == L"..") return {};
    auto& candidates = directoryRoots[directory];
    for (const auto& root : roots) {
        std::error_code error;
        if (fs::is_directory(root / directory, error))
            candidates.push_back(root);
    }
    return resolveMedia(candidates, relative);
}

void LuaUiAssets::loadFonts(const std::string& language)
{
    auto catalog = resolve(fs::path(L"fonts") / fs::u8path(language) / L"fonts.txt");
    if (catalog.empty() || !fs::is_regular_file(catalog)) catalog = resolve(fs::path(L"fonts/EN/fonts.txt"));
    std::ifstream stream(catalog);
    std::string line, fontName;
    while (std::getline(stream, line)) {
        const auto value = trim(line);
        if (value.substr(0, 5) == "font ") {
            fontName = trim(value.substr(5));
        } else if (value.substr(0, 3) == "fnt" && !fontName.empty()) {
            const auto equal = value.find('=');
            if (equal == std::string_view::npos)
                continue;
            const auto filename = trim(value.substr(equal + 1, value.find(',') - equal - 1));
            if (!filename.empty())
                fonts[fontName].path = resolve(fs::path(L"fonts") / fs::u8path(filename));
        }
    }
}

void LuaUiAssets::loadNativeAtlas()
{
    fs::path indexPath(nativeUiAtlasImage);
    const auto dimensions = readPngDimensions(indexPath);
    if (!dimensions)
        return;
    indexPath.replace_extension(L".txt");
    std::ifstream index(indexPath);
    std::string line;
    while (std::getline(index, line)) {
        const bool trimmed = line.compare(0, 5, "trim ") == 0;
        if (!trimmed && line.compare(0, 4, "tex ") != 0)
            continue;
        std::istringstream record(line.substr(trimmed ? 5 : 4));
        UiAtlasRegion entry{};
        std::string sprite;
        if (!(record >> sprite >> entry.x >> entry.y >> entry.width >> entry.height) ||
            entry.x < 0 || entry.y < 0 || entry.width <= 0 || entry.height <= 0 ||
            static_cast<uint64_t>(entry.x) + entry.width > dimensions->width ||
            static_cast<uint64_t>(entry.y) + entry.height > dimensions->height)
            continue;
        if (trimmed && !(record >> entry.offsetX >> entry.offsetY))
            continue;
        atlas.emplace(std::move(sprite), entry);
    }
}

void LuaUiAssets::loadItemIcons(const Config& config)
{
    constexpr int cell = 32;
    const auto asset = [&](const char* name) {
        const auto baked = config.bakedAssets.find(name);
        return fs::u8path(baked == config.bakedAssets.end() ? name : baked->second);
    };
    const auto atlasPath = asset("data/textures/items/icons.png");
    const auto image = readPngDimensions(atlasPath);
    if (!image || image->width % cell != 0 || image->height % cell != 0)
        return;
    const auto columns = static_cast<int>(image->width / cell);
    const auto count = columns * static_cast<int>(image->height / cell);
    std::ifstream catalog(asset("data/items/items.txt"));
    std::string line;
    while (std::getline(catalog, line)) {
        std::istringstream row(line);
        std::string type, field;
        int icon = -1;
        if (std::getline(row, type, '\t') && !type.empty() && std::getline(row, field, '\t') &&
            std::getline(row, field, '\t') && std::getline(row, field, '\t') && row >> icon &&
            icon >= 0 && icon < count)
            itemIcons.emplace(std::move(type), UiAtlasRegion{icon % columns * cell, icon / columns * cell, cell, cell});
    }
    itemAtlasFile = atlasPath;
}

const LuaUiAssets::Font& LuaUiAssets::font(lua_State* l, int argument)
{
    const std::string_view name(luaL_optstring(l, argument, "Small"));
    auto found = fonts.find(name);
    if (found == fonts.end() || found->second.path.empty())
        luaL_argerror(l, argument, "font has no installed stock bitmap metrics");
    auto& metrics = found->second;
    if (!metrics.loaded) {
        std::ifstream file(metrics.path, std::ios::binary);
        std::string line;
        while (std::getline(file, line)) {
            if (line.compare(0, 5, "char ") == 0) {
                const int id = number(line, " id=");
                metrics.glyphs.emplace(id, Glyph{number(line, " width="), number(line, " xadvance=")});
                if (id != 32)
                    metrics.height = std::max(metrics.height, number(line, " height=") + number(line, " yoffset="));
            } else if (line.compare(0, 8, "kerning ") == 0) {
                metrics.kerning.emplace(key(number(line, " first="), number(line, " second=")), number(line, " amount="));
            }
        }
        if (metrics.glyphs.empty() || metrics.height == 0)
            luaL_error(l, "Cannot open the installed stock font");
        metrics.loaded = true;
    }
    return metrics;
}

int LuaUiAssets::texture(lua_State* l)
{
    auto& asset = *static_cast<LuaUiAssets*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (lua_isnoneornil(l, 1)) {
        lua_pushnil(l);
        return 1;
    }
    std::string name(luaL_checkstring(l, 1));
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.compare(0, 6, "media/") == 0)
        name.erase(0, 6);
    if (name.compare(0, 3, "ui/") == 0 && fs::u8path(name).extension().empty())
        name += ".png";
    lua_rawgetp(l, LUA_REGISTRYINDEX, &texturesKey);
    lua_pushlstring(l, name.data(), name.size());
    lua_rawget(l, -2);
    if (!lua_isnil(l, -1)) {
        if (lua_isboolean(l, -1))
            lua_pushnil(l);
        return 1;
    }
    lua_pop(l, 1);
    const auto relative = fs::u8path(name);
    const auto file = asset.resolve(relative);
    auto image = file.empty() ? std::nullopt : readPngDimensions(file);
    const bool packedName = !name.empty() && relative == relative.filename() && !relative.has_extension();
    const bool uiPng = name.compare(0, 3, "ui/") == 0 && relative.extension() == L".png" &&
        std::none_of(relative.begin(), relative.end(), [](const auto& part) { return part == L".."; });
    if (!image && (packedName || uiPng)) {
        const auto key = packedName ? name : relative.stem().u8string();
        const auto sprite = asset.atlas.find(key);
        if (sprite != asset.atlas.end()) {
            const auto& entry = sprite->second;
            image = TextureInfo{static_cast<uint32_t>(entry.width), static_cast<uint32_t>(entry.height), entry};
        }
    }
    if (image)
        createTexture(l, name, *image);
    else
        lua_pushboolean(l, false);
    lua_pushlstring(l, name.data(), name.size());
    lua_pushvalue(l, -2);
    lua_rawset(l, -4);
    if (!image)
        lua_pushnil(l);
    return 1;
}

int LuaUiAssets::textureProperty(lua_State* l)
{
    const auto& image = *static_cast<const TextureInfo*>(luaL_checkudata(l, 1, textureClass));
    const auto field = lua_tointeger(l, lua_upvalueindex(1));
    switch (field) {
    case 0: lua_getiuservalue(l, 1, 1); break;
    case 1: lua_pushinteger(l, image.width); break;
    case 2: lua_pushinteger(l, image.height); break;
    case 3: lua_pushinteger(l, image.source ? image.source->offsetX : 0); break;
    case 4: lua_pushinteger(l, image.source ? image.source->offsetY : 0); break;
    case 5: lua_pushinteger(l, image.id); break;
    case 6: lua_pushinteger(l, image.width); lua_pushinteger(l, image.height);
        lua_pushinteger(l, image.source ? image.source->offsetX : 0);
        lua_pushinteger(l, image.source ? image.source->offsetY : 0); return 4;
    }
    return 1;
}

int LuaUiAssets::fontFromEnum(lua_State* l)
{
    auto& asset = *static_cast<LuaUiAssets*>(lua_touserdata(l, lua_upvalueindex(1)));
    const int height = asset.font(l, 2).height;
    lua_createtable(l, 0, 1);
    lua_pushinteger(l, height);
    lua_pushcclosure(l, [](lua_State* current) {
        lua_pushvalue(current, lua_upvalueindex(1));
        return 1;
    }, 1);
    lua_setfield(l, -2, "getLineHeight");
    return 1;
}

int LuaUiAssets::fontHeight(lua_State* l)
{
    auto& asset = *static_cast<LuaUiAssets*>(lua_touserdata(l, lua_upvalueindex(1)));
    lua_pushinteger(l, asset.font(l, 2).height);
    return 1;
}

int LuaUiAssets::measureString(lua_State* l)
{
    const bool measureHeight = lua_toboolean(l, lua_upvalueindex(2)) != 0;
    if (lua_isnoneornil(l, 3) || (measureHeight && lua_isnoneornil(l, 2))) {
        lua_pushinteger(l, 0);
        return 1;
    }
    auto& asset = *static_cast<LuaUiAssets*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& face = asset.font(l, 2);
    size_t length = 0;
    const char* value = luaL_checklstring(l, 3, &length);
    if (measureHeight) {
        lua_pushinteger(l, (1 + std::count(value, value + length, '\n')) * face.height);
        return 1;
    }
    if (length > INT_MAX)
        return luaL_argerror(l, 3, "text is too large to measure");
    const auto translated = offlineText({value, length});
    if (!translated.empty()) { value = translated.data(); length = translated.size(); }
    // Key by the displayed bytes, so an asynchronous translation can replace
    // its English measurement. Bound both slot count and retained label length.
    WidthEntry* entry = nullptr;
    const std::string_view label(value, length);
    if (length <= 256) {
        const auto hash = std::hash<std::string_view>{}(label) ^ std::hash<const Font*>{}(&face);
        entry = &asset.widths[hash % asset.widths.size()];
        if (entry->font == &face && entry->text == label) {
            lua_pushinteger(l, entry->width);
            return 1;
        }
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, value, static_cast<int>(length), nullptr, 0);
    std::wstring text(static_cast<size_t>(size), L'\0');
    if (size != 0)
        MultiByteToWideChar(CP_UTF8, 0, value, static_cast<int>(length), text.data(), size);
    int64_t width = 0, widest = 0;
    int previous = -1;
    for (size_t i = 0; i < text.size(); ++i) {
        const int code = text[i];
        if (code == '\n') {
            width = 0;
        } else if (const auto glyph = face.glyphs.find(code); glyph != face.glyphs.end()) {
            const auto kern = face.kerning.find(key(previous, code));
            if (kern != face.kerning.end())
                width += kern->second;
            width += i + 1 < text.size() ? glyph->second.advance : glyph->second.width;
            widest = std::max(widest, width);
            previous = code;
        }
    }
    if (entry) {
        entry->text.assign(label);
        entry->font = &face;
        entry->width = widest;
    }
    lua_pushinteger(l, widest);
    return 1;
}
}

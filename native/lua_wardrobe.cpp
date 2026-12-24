#include "lua_wardrobe.hpp"
#include "lua_item_visuals.hpp"
#include "lua_registries.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace pzre {
namespace {
char groupsKey;
char itemLocationsKey;
char textureNamesKey;
char textureIdsKey;

constexpr char api[] = R"lua(
local groups = {}
local groupOrder = {}
local groupMethods = {}
groupMethods.__index = groupMethods
local locationMethods = {}
locationMethods.__index = locationMethods

local function checkLocation(id)
    if getmetatable(id) ~= "ItemBodyLocation" then error("expected an ItemBodyLocation", 3) end
    return id
end

function locationMethods:getId() return self.locationId end
function locationMethods:isId(id) return self.locationId == id end
function locationMethods:setMultiItem(multiple)
    self.multiple = not not multiple
    return self
end
function locationMethods:isMultiItem() return self.multiple end
for _, rule in ipairs({"HideModel", "Exclusive", "AltModel"}) do
    locationMethods["set" .. rule] = function(self, other)
        checkLocation(other)
        if self.group.locations[other] == nil then error("unknown target body location", 2) end
        self[rule][other] = true
        return self
    end
    locationMethods["is" .. rule] = function(self, other) return self[rule][other] == true end
end

function groupMethods:getId() return self.groupId end
function groupMethods:getLocation(id) return self.locations[checkLocation(id)] end
function groupMethods:getOrCreateLocation(id)
    local location = self:getLocation(id)
    if location == nil then
        location = setmetatable({
            locationId = id, group = self, multiple = false, HideModel = {}, Exclusive = {}, AltModel = {}
        }, locationMethods)
        self.locations[id] = location
        table.insert(self.order, location)
    end
    return location
end
function groupMethods:getLocationByIndex(index) return self.order[index + 1] end
function groupMethods:indexOf(id)
    local location = self:getLocation(id)
    for i, current in ipairs(self.order) do
        if location == current then return i - 1 end
    end
    return -1
end
function groupMethods:moveLocationToIndex(id, index)
    local previous = self:indexOf(id)
    if previous >= 0 and index >= 0 and index < #self.order then
        local location = table.remove(self.order, previous + 1)
        table.insert(self.order, index + 1, location)
    end
end
function groupMethods:size() return #self.order end
local function listView(order)
    return {
        size = function() return #order end,
        isEmpty = function() return #order == 0 end,
        get = function(_, index) return assert(order[index + 1], "list index out of bounds") end,
        contains = function(_, element)
            for _, current in ipairs(order) do if current == element then return true end end
            return false
        end,
    }
end
function groupMethods:getAllLocations() return listView(self.order) end

for _, rule in ipairs({"HideModel", "Exclusive", "AltModel"}) do
    groupMethods["set" .. rule] = function(self, from, to)
        local source = self:getOrCreateLocation(from)
        if not source then return end
        source["set" .. rule](source, to)
        if rule == "Exclusive" then
            local target = self:getOrCreateLocation(to)
            if target then target:setExclusive(from) end
        end
    end
    groupMethods["is" .. rule] = function(self, from, to)
        local source = self:getLocation(from)
        return source ~= nil and source["is" .. rule](source, to)
    end
end
function groupMethods:setMultiItem(id, enabled)
    local loc = self:getOrCreateLocation(id)
    if loc then loc:setMultiItem(enabled) end
end
function groupMethods:isMultiItem(id)
    local loc = self:getLocation(id)
    return loc ~= nil and loc:isMultiItem()
end
BodyLocations = {}
function BodyLocations.getGroup(id)
    assert(type(id) == "string" and id ~= "", "expected a body location group name")
    if groups[id] == nil then
        groups[id] = setmetatable({groupId = id, locations = {}, order = {}}, groupMethods)
        table.insert(groupOrder, groups[id])
    end
    return groups[id]
end
function BodyLocations.getAllGroups() return listView(groupOrder) end
function BodyLocations.reset()
    for id in pairs(groups) do groups[id] = nil end
    for i = #groupOrder, 1, -1 do groupOrder[i] = nil end
end
return groups
)lua";

void expect(bool valid)
{
    if (!valid)
        throw std::runtime_error("Unrecognized native wardrobe data");
}

struct Cbor {
    std::string_view data;
    size_t offset = 0;

    uint32_t read(unsigned major)
    {
        expect(offset < data.size());
        const auto initial = static_cast<unsigned char>(data[offset++]);
        expect(static_cast<unsigned>(initial >> 5) == major);
        const unsigned detail = initial & 31;
        if (detail < 24)
            return detail;
        expect(detail <= 26);
        const unsigned size = 1u << (detail - 24);
        expect(size <= data.size() - offset);
        uint32_t result = 0;
        for (unsigned i = 0; i < size; ++i)
            result = (result << 8) | static_cast<unsigned char>(data[offset++]);
        return result;
    }

    void skip(size_t bytes)
    {
        expect(bytes <= data.size() - offset);
        offset += bytes;
    }

    void text(std::string_view expected)
    {
        const auto size = read(3);
        expect(size == expected.size() && data.substr(offset, size) == expected);
        skip(size);
    }
};

struct Location {
    std::string id;
    bool multi;
};

struct Rule {
    std::string kind;
    int from;
    int to;

    bool operator<(const Rule& other) const
    {
        return std::tie(kind, from, to) < std::tie(other.kind, other.from, other.to);
    }

    bool operator==(const Rule& other) const
    {
        return std::tie(kind, from, to) == std::tie(other.kind, other.from, other.to);
    }
};

struct Wardrobe {
    std::string_view data;
    size_t sectionLength;
    size_t textLength;
    size_t textStart;
    std::map<int, Location> locations;
    std::map<uint16_t, std::string> textures;
    std::vector<int16_t> skeletonModels;
    std::vector<WardrobeItem> items;
    std::map<std::string, int> itemLocations;
    std::set<Rule> rules;

    explicit Wardrobe(std::string_view bytes) : data(bytes)
    {
        Cbor cbor{bytes};
        expect(cbor.read(6) == 55799 && cbor.read(5) == 5);
        cbor.text("pz"); cbor.text("PZDF");
        cbor.text("kind"); cbor.text("ZMSH");
        cbor.text("stamp"); cbor.skip(cbor.read(2));
        cbor.text("version");
        expect(cbor.read(0) == 2);
        cbor.text("sections");
        expect(cbor.read(4) == 2 && cbor.read(5) == 2);
        cbor.text("len");
        const auto meshSize = cbor.read(0);
        cbor.text("name"); cbor.text("meshes");
        expect(cbor.read(5) == 2);
        cbor.text("len");
        sectionLength = cbor.offset;
        const auto outfitSize = cbor.read(0);
        cbor.text("name"); cbor.text("outfits");
        expect(cbor.read(2) == meshSize);
        cbor.skip(meshSize);
        textLength = cbor.offset;
        expect(cbor.read(3) == outfitSize && bytes.size() - cbor.offset == outfitSize);
        textStart = cbor.offset;
        expect(!bytes.empty() && bytes.back() == '\n');
        std::istringstream rows(std::string(data.substr(textStart)));
        std::string row;
        while (std::getline(rows, row)) {
            std::istringstream columns(row);
            std::string kind;
            columns >> kind;
            if (kind == "location") {
                int index = -1, multi = -1;
                std::string name;
                expect(static_cast<bool>(columns >> index >> name >> multi) && index >= 0 &&
                    (multi == 0 || multi == 1) && !name.empty());
                expect(locations.emplace(index, Location{std::move(name), multi == 1}).second);
            } else if (kind == "texture" && nativeZombieAppearanceAvailable()) {
                int index = -1;
                std::string name;
                expect(static_cast<bool>(columns >> index >> name) && index >= 0 && index < UINT16_MAX);
                expect(textures.emplace(static_cast<uint16_t>(index), std::move(name)).second);
            } else if (kind == "mesh" && nativeZombieAppearanceAvailable()) {
                int16_t index = -1;
                std::string name;
                expect(static_cast<bool>(columns >> index >> name) && index >= 0);
                const auto slash = name.find_last_of("/\\");
                const auto* model = name.c_str() + (slash == std::string::npos ? 0 : slash + 1);
                if (_stricmp(model, "Male_Skeleton") == 0 || _stricmp(model, "Female_Skeleton") == 0)
                    skeletonModels.push_back(index);
            } else if (kind == "item" && (nativeZombieAppearanceAvailable() || fiveAcLayout())) {
                readItem(columns);
            } else if (kind == "hide" || kind == "exclusive") {
                int from = -1, to = -1;
                expect(static_cast<bool>(columns >> from >> to) && locations.count(from) && locations.count(to));
                if (kind == "exclusive" && from > to)
                    std::swap(from, to);
                rules.insert({kind, from, to});
            }
        }
        expect(!locations.empty());
    }

    void readItem(std::istringstream& columns)
    {
        WardrobeItem item{};
        int id = -1, location = -1;
        expect(static_cast<bool>(columns >> id >> item.name >> location) &&
            id >= 0 && id <= INT16_MAX && locations.count(location));
        itemLocations.emplace(item.name, location);
        if (!nativeZombieAppearanceAvailable())
            return;
        expect(static_cast<bool>(columns >> item.meshes[0] >> item.meshes[1]));
        item.id = static_cast<int16_t>(id);
        item.location = locations.at(location).id;
        std::string ignored;
        for (int field = 6; field <= 10; ++field)
            expect(static_cast<bool>(columns >> ignored));
        expect(static_cast<bool>(columns >> item.hatCategory >> ignored >> ignored));
        const auto readVariants = [&](std::vector<int32_t>& target) {
            int count = -1;
            expect(static_cast<bool>(columns >> count) && count >= 0 && count <= UINT16_MAX);
            target.reserve(static_cast<size_t>(count));
            for (int i = 0; i < count; ++i) {
                int index = -1;
                expect(static_cast<bool>(columns >> index) && (index == -1 ||
                    (index >= 0 && index < UINT16_MAX && textures.count(static_cast<uint16_t>(index)))));
                target.push_back(index);
            }
        };
        readVariants(item.baseTextures);
        readVariants(item.modelTextures);
        items.push_back(std::move(item));
    }

    std::string withText(std::string_view text) const
    {
        expect(data[sectionLength] == 0x1a && data[textLength] == 0x7a && text.size() <= UINT32_MAX);
        std::string result(data.substr(0, textStart));
        for (const size_t start : {sectionLength, textLength})
            for (unsigned i = 1; i <= 4; ++i)
                result[start + i] = static_cast<char>(text.size() >> ((4 - i) * 8));
        result.append(text.data(), text.size());
        return result;
    }
};

std::string readAsset(const fs::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("Native wardrobe asset is unavailable");
    return {std::istreambuf_iterator<char>(stream), {}};
}

void pushGroupLocation(lua_State* l, int group, std::string_view id)
{
    lua_getfield(l, group, "locations");
    if (!lua_istable(l, -1)) {
        lua_pushnil(l);
        lua_replace(l, -2);
        return;
    }
    pushBodyLocation(l, id);
    lua_rawget(l, -2);
    lua_remove(l, -2);
}

void createLocations(lua_State* l, const Wardrobe& wardrobe)
{
    lua_getglobal(l, "BodyLocations");
    lua_getfield(l, -1, "getGroup");
    lua_pushliteral(l, "Human");
    lua_call(l, 1, 1);
    const int group = lua_gettop(l);
    for (const auto& binding : wardrobe.locations) {
        lua_getfield(l, group, "getOrCreateLocation");
        lua_pushvalue(l, group);
        pushBodyLocation(l, binding.second.id);
        lua_call(l, 2, 1);
        lua_pushboolean(l, binding.second.multi);
        lua_setfield(l, -2, "multiple");
        lua_pop(l, 1);
    }
    for (const auto& rule : wardrobe.rules) {
        lua_getfield(l, group, rule.kind == "hide" ? "setHideModel" : "setExclusive");
        lua_pushvalue(l, group);
        pushBodyLocation(l, wardrobe.locations.at(rule.from).id);
        pushBodyLocation(l, wardrobe.locations.at(rule.to).id);
        lua_call(l, 3, 0);
    }
    lua_pop(l, 2);

    lua_createtable(l, 0, static_cast<int>(wardrobe.itemLocations.size()));
    for (const auto& [name, location] : wardrobe.itemLocations) {
        pushBodyLocation(l, wardrobe.locations.at(location).id);
        lua_setfield(l, -2, name.c_str());
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &itemLocationsKey);
}

void createTextureLookup(lua_State* l, const Wardrobe& wardrobe)
{
    if (wardrobe.textures.empty())
        return;
    lua_createtable(l, static_cast<int>(wardrobe.textures.size()), 0);
    lua_createtable(l, 0, static_cast<int>(wardrobe.textures.size()));
    for (const auto& entry : wardrobe.textures) {
        std::string_view name = entry.second;
        if (name.substr(0, 5) == "Body_")
            name.remove_prefix(5);
        lua_pushlstring(l, name.data(), name.size());
        lua_rawseti(l, -3, entry.first);
        lua_pushlstring(l, name.data(), name.size());
        lua_pushinteger(l, entry.first);
        lua_rawset(l, -3);
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &textureIdsKey);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &textureNamesKey);
}
}

void pushWardrobeBodyLocation(lua_State* l, std::string_view clothing)
{
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &itemLocationsKey) == LUA_TTABLE && !clothing.empty()) {
        lua_pushlstring(l, clothing.data(), clothing.size());
        lua_rawget(l, -2);
        lua_remove(l, -2);
    } else {
        lua_pop(l, 1);
        lua_pushnil(l);
    }
}

void pushWardrobeTexture(lua_State* l, uint16_t id)
{
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &textureNamesKey) == LUA_TTABLE) {
        lua_rawgeti(l, -1, id);
        lua_remove(l, -2);
    }
}

std::optional<uint16_t> findWardrobeTexture(lua_State* l, std::string_view name)
{
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &textureIdsKey) != LUA_TTABLE) {
        lua_pop(l, 1);
        return {};
    }
    lua_pushlstring(l, name.data(), name.size());
    lua_rawget(l, -2);
    const auto id = lua_isinteger(l, -1) ? std::optional<uint16_t>(static_cast<uint16_t>(lua_tointeger(l, -1))) : std::nullopt;
    lua_pop(l, 2);
    return id;
}

void exposeWardrobe(lua_State* l, const fs::path& file)
{
    if (luaL_loadbufferx(l, api, sizeof api - 1, "=PZ: RE body locations", "t") != LUA_OK ||
        lua_pcall(l, 0, 1, 0) != LUA_OK)
        throw std::runtime_error(lua_tostring(l, -1));
    lua_rawsetp(l, LUA_REGISTRYINDEX, &groupsKey);
    try {
        const auto native = readAsset(file);
        const Wardrobe wardrobe(native);
        createLocations(l, wardrobe);
        createTextureLookup(l, wardrobe);
        if (nativeZombieAppearanceAvailable()) {
            std::vector<uint16_t> textures;
            for (const auto& [id, name] : wardrobe.textures) {
                if (_stricmp(name.c_str(), "Skeleton") == 0 || _stricmp(name.c_str(), "SkeletonBurned") == 0 ||
                    _stricmp(name.c_str(), "SkeletonMuscle") == 0)
                    textures.push_back(id);
            }
            setDeb8SkeletonAssets(wardrobe.skeletonModels, std::move(textures));
        }
        for (const auto& item : wardrobe.items)
            registerWardrobeItem(l, item);
    }
    catch (const std::exception& error) {
        log("Native wardrobe lookup unavailable", error.what());
    }
}

void applyWardrobe(lua_State* l, const fs::path& file, std::optional<std::string>& overlay)
{
    struct StackGuard {
        lua_State* state;
        int top;
        ~StackGuard() { lua_settop(state, top); }
    } guard{l, lua_gettop(l)};
    lua_rawgetp(l, LUA_REGISTRYINDEX, &groupsKey);
    lua_getfield(l, -1, "Human");
    if (!lua_istable(l, -1))
        return;
    const int group = lua_gettop(l);
    const auto native = readAsset(file);
    const Wardrobe base(native);
    const Wardrobe asset(overlay ? std::string_view(*overlay) : std::string_view(native));
    auto rules = asset.rules;
    std::map<int, bool> multiples;
    for (const auto& from : base.locations) {
        pushGroupLocation(l, group, from.second.id);
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            continue;
        }
        lua_getfield(l, -1, "multiple");
        const bool multi = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        if (multi != from.second.multi)
            multiples.emplace(from.first, multi);
        for (const auto& fields : {std::pair{"HideModel", "hide"}, std::pair{"Exclusive", "exclusive"}}) {
            lua_getfield(l, -1, fields.first);
            if (!lua_istable(l, -1)) {
                lua_pop(l, 1);
                continue;
            }
            for (const auto& to : base.locations) {
                if (std::string_view(fields.second) == "exclusive" && from.first > to.first)
                    continue;
                pushBodyLocation(l, to.second.id);
                lua_rawget(l, -2);
                const bool current = lua_toboolean(l, -1) != 0;
                lua_pop(l, 1);
                Rule rule{fields.second, from.first, to.first};
                const bool original = base.rules.count(rule) != 0;
                if (current && !original)
                    rules.insert(std::move(rule));
                if (!current && original)
                    rules.erase(rule);
            }
            lua_pop(l, 1);
        }
        lua_pop(l, 1);
    }
    if (rules == asset.rules && multiples.empty())
        return;
    std::string text;
    std::istringstream rows(std::string(asset.data.substr(asset.textStart)));
    std::string row;
    bool inserted = false;
    while (std::getline(rows, row)) {
        if (row.compare(0, 5, "hide ") == 0 || row.compare(0, 10, "exclusive ") == 0) {
            Rule rule{};
            std::istringstream columns(row);
            expect(static_cast<bool>(columns >> rule.kind >> rule.from >> rule.to));
            if (rule.kind == "exclusive" && rule.from > rule.to)
                std::swap(rule.from, rule.to);
            if (!rules.count(rule))
                continue;
        }
        if (!inserted && row.compare(0, 5, "item ") == 0) {
            for (const auto& rule : rules) {
                if (!asset.rules.count(rule))
                    text += rule.kind + " " + std::to_string(rule.from) + " " + std::to_string(rule.to) + "\n";
            }
            inserted = true;
        }
        if (!multiples.empty() && row.compare(0, 9, "location ") == 0) {
            const auto index = std::stoi(row.substr(9));
            const auto replacement = multiples.find(index);
            if (replacement != multiples.end())
                row.back() = replacement->second ? '1' : '0';
        }
        text += row + "\n";
    }
    expect(inserted);
    overlay = asset.withText(text);
    log("Applied Lua clothing rules to the native wardrobe");
}
}

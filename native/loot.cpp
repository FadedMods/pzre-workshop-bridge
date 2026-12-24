#include "loot.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <utility>
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace pzre {
namespace {
std::string_view nextColumn(std::string_view& row)
{
    const size_t tab = row.find('\t');
    const std::string_view value = row.substr(0, tab);
    row = tab == std::string_view::npos ? std::string_view() : row.substr(tab + 1);
    return value;
}

std::string_view nextLine(std::string_view source, size_t& cursor)
{
    const size_t end = source.find('\n', cursor);
    auto line = source.substr(cursor, end == std::string_view::npos ? end : end - cursor);
    cursor = end == std::string_view::npos ? source.size() : end + 1;
    if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
    return line;
}

void rawField(lua_State* l, int table, std::string_view field)
{
    table = lua_absindex(l, table);
    lua_pushlstring(l, field.data(), field.size());
    lua_rawget(l, table);
}

void setField(lua_State* l, int table, std::string_view field)
{
    table = lua_absindex(l, table);
    lua_pushlstring(l, field.data(), field.size());
    lua_insert(l, -2);
    lua_rawset(l, table);
}

std::string_view stringValue(lua_State* l, int index)
{
    if (lua_type(l, index) != LUA_TSTRING)
        return {};
    size_t length = 0;
    const char* text = lua_tolstring(l, index, &length);
    return {text, length};
}

bool itemName(std::string_view name)
{
    return !name.empty() && name.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.- ") == std::string_view::npos;
}

std::string_view bareName(std::string_view id)
{
    if (id.compare(0, 5, "Base.") == 0)
        id.remove_prefix(5);
    return id;
}

std::optional<std::string_view> lootItem(const ItemEdits& items, std::string_view id, bool& empty)
{
    empty = false;
    const auto exact = items.name(id);
    constexpr std::string_view suffix = "Empty";
    if (exact || id.size() <= suffix.size() || id.substr(id.size() - suffix.size()) != suffix)
        return exact;
    id.remove_suffix(suffix.size());
    empty = items.hasFluidContainer(id);
    return empty ? items.name(id) : std::nullopt;
}

struct NativeDrop {
    int32_t item;
    float weight;
    unsigned char emptyFluid;
};

struct NativeDrops {
    NativeDrop* records;
    int64_t count;
};

struct NativeList {
    const char* name;
    int64_t nameLength;
    float rolls;
    uint16_t flags;
    NativeDrops main;
    unsigned char hasJunk;
    float junkRolls;
    NativeDrops junk;
    int32_t fill;
};

struct NativeLists {
    NativeList* records;
    int64_t count;
};

static_assert(sizeof(NativeDrop) == 0xc && offsetof(NativeDrop, weight) == 4);
static_assert(sizeof(NativeList) == 0x48 && offsetof(NativeList, main) == 0x18 &&
    offsetof(NativeList, junk) == 0x30);

const NativeLists* liveLists() noexcept
{
    if (!fiveAcLayout() || networkRole() != NetworkRole::Standalone)
        return nullptr;
    // The pinned L/I/J/JI reader publishes this array at 0x5fd811, 0x5fd6ea and 0x5fd950.
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto* lists = reinterpret_cast<const NativeLists*>(image + 0xc13d60);
    if (!readable(lists, sizeof(*lists)) || lists->count <= 0 || lists->count > 65535 ||
        !readable(lists->records, static_cast<size_t>(lists->count) * sizeof(NativeList), true))
        return nullptr;
    return lists;
}

template<typename Number>
Number nativeNumber(std::string_view text)
{
    if (text.empty())
        throw std::runtime_error("Missing native loot number");
    Number value{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc() || parsed.ptr != end || !std::isfinite(value) || value < 0)
        throw std::runtime_error("Invalid native loot number");
    return value;
}

void clearTable(lua_State* l, int table)
{
    table = lua_absindex(l, table);
    lua_pushnil(l);
    while (lua_next(l, table)) {
        lua_pop(l, 1);
        lua_pushvalue(l, -1);
        lua_pushnil(l);
        lua_rawset(l, table);
    }
}
}

int LootEdits::group(std::string_view name, int parent)
{
    for (size_t i = 0; i < groups.size(); ++i)
        if (groups[i].name == name && groups[i].parent == parent)
            return static_cast<int>(i);
    if (parent >= 0)
        groups[parent].fields.insert(name);
    else
        roots.push_back(groups.size());
    groups.push_back({name, parent, {}, {}});
    return static_cast<int>(groups.size()) - 1;
}

LootEdits::Pool LootEdits::nativePool(std::string_view rolls, std::string_view items, std::string_view rowType)
{
    if (nextColumn(items) != rowType)
        throw std::runtime_error("Native loot item row is missing");
    Pool result;
    result.rolls = nativeNumber<int>(rolls);
    while (!items.empty()) {
        const auto item = nextColumn(items);
        const auto weight = nextColumn(items);
        if (!itemName(item) || weight.empty())
            throw std::runtime_error("Invalid native loot entry");
        result.entries.push_back({std::string(item), nativeNumber<double>(weight)});
    }
    return result;
}

LootEdits::LootEdits(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    source.assign(std::istreambuf_iterator<char>(file), {});
    if (source.rfind("# loot lists and rooms (", 0) != 0)
        throw std::runtime_error("Unrecognized native loot format");
    newline = source.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    const int suburbs = group("SuburbsDistributions", -1);
    const int procedural = group("list", group("ProceduralDistributions", -1));
    const int vehicles = group("VehicleDistributions", -1);
    std::unordered_set<std::string_view> direct;
    std::unordered_set<std::string_view> bags;
    for (size_t cursor = 0; cursor < source.size();) {
        auto row = nextLine(source, cursor);
        const auto type = nextColumn(row);
        if (type == "C") {
            nextColumn(row);
            if (nextColumn(row) == "list")
                direct.insert(nextColumn(row));
        } else if (type == "L") {
            const auto key = nextColumn(row);
            if (key.compare(0, 4, "bag/") == 0)
                bags.insert(key.substr(4));
        }
    }
    for (size_t cursor = 0; cursor < source.size();) {
        List list;
        list.begin = cursor;
        auto row = nextLine(source, cursor);
        if (nextColumn(row) != "L")
            continue;
        list.key = nextColumn(row);
        const auto rolls = nextColumn(row);
        list.flags = row;
        list.original.main = nativePool(rolls, nextLine(source, cursor), "I");
        size_t junkCursor = cursor;
        auto junk = nextLine(source, junkCursor);
        if (nextColumn(junk) == "J") {
            list.original.junk = nativePool(junk, nextLine(source, junkCursor), "JI");
            cursor = junkCursor;
        }
        list.end = cursor;
        const auto separator = list.key.find('/');
        list.field = separator == std::string_view::npos ? list.key : list.key.substr(separator + 1);
        if (list.field.empty() || list.field.find('/') != std::string_view::npos)
            continue;
        if (separator == std::string_view::npos)
            list.group = procedural;
        else if (list.key.substr(0, separator) == "bag")
            // The native bag/ prefix separates these pools from rooms. Lua
            // addresses them directly on SuburbsDistributions by bag type.
            list.group = suburbs;
        else if (list.key.substr(0, separator) == "vehicle")
            list.group = vehicles;
        else {
            const auto room = list.key.substr(0, separator);
            if (direct.count(list.key) == 0 || bags.count(room) != 0)
                continue;
            list.group = group(room, suburbs);
        }
        if (!groups[list.group].fields.insert(list.field).second)
            throw std::runtime_error("Ambiguous native loot list");
        // Keep the qualified zombie inventory spelling used by the previous runtime.
        if (list.key == "all/inventorymale" || list.key == "all/inventoryfemale")
            for (auto& entry : list.original.main.entries)
                if (entry.item.find('.') == std::string::npos)
                    entry.item.insert(0, "Base.");
        list.current = list.original;
        lists.push_back(std::move(list));
    }
    if (lists.empty())
        throw std::runtime_error("Native loot file contains no supported pools");

    std::unordered_map<std::string_view, size_t> byKey;
    for (size_t i = 0; i < lists.size(); ++i)
        byKey.emplace(lists[i].key, i);
    std::map<std::pair<std::string_view, std::string_view>, size_t> sharedParts;
    for (size_t cursor = 0; cursor < source.size();) {
        auto row = nextLine(source, cursor);
        const auto variant = nextColumn(row);
        if (variant != "V" && variant != "VS")
            continue;
        auto vehicle = nextColumn(row);
        if (variant == "VS")
            vehicle = nextColumn(row);
        if (vehicle.empty() || vehicle == "-" || groups[vehicles].fields.count(vehicle))
            continue;
        while (!row.empty()) {
            const auto part = nextColumn(row);
            const auto list = byKey.find(nextColumn(row));
            if (part.empty() || list == byKey.end())
                continue;
            const auto [found, added] = sharedParts.try_emplace({vehicle, part}, list->second);
            if (!added && found->second != list->second)
                found->second = lists.size();
        }
    }
    for (const auto& [key, list] : sharedParts) {
        if (list == lists.size())
            continue;
        const int parent = group(key.first, vehicles);
        if (groups[parent].fields.insert(key.second).second)
            containerAliases.push_back({parent, key.second, list});
    }
}

void LootEdits::retain(lua_State* l, Table& table, int index)
{
    const void* identity = lua_istable(l, index) ? lua_topointer(l, index) : nullptr;
    if (table.identity == identity)
        return;
    luaL_unref(l, LUA_REGISTRYINDEX, table.reference);
    if (identity) {
        lua_pzre_watchtable(l, index);
        lua_pushvalue(l, index);
        table.reference = luaL_ref(l, LUA_REGISTRYINDEX);
    } else {
        table.reference = LUA_NOREF;
    }
    table.identity = identity;
}

void LootEdits::setItems(lua_State* l, const Pool& pool)
{
    lua_Integer index = 1;
    for (const auto& entry : pool.entries) {
        lua_pushlstring(l, entry.item.data(), entry.item.size());
        lua_rawseti(l, -2, index++);
        lua_pushnumber(l, entry.weight);
        lua_rawseti(l, -2, index++);
    }
}

void LootEdits::exposePool(lua_State* l, const Pool& pool, Table& items)
{
    lua_pushinteger(l, pool.rolls);
    setField(l, -2, "rolls");
    lua_createtable(l, static_cast<int>(pool.entries.size() * 2), 0);
    setItems(l, pool);
    retain(l, items, -1);
    setField(l, -2, "items");
}

void LootEdits::expose(lua_State* l)
{
    lua_pushglobaltable(l);
    const int globals = lua_absindex(l, -1);
    lua_pzre_watchtable(l, globals);
    for (auto& group : groups) {
        if (group.parent >= 0)
            lua_rawgeti(l, LUA_REGISTRYINDEX, groups[group.parent].table.reference);
        const int parent = group.parent < 0 ? globals : lua_absindex(l, -1);
        lua_createtable(l, 0, static_cast<int>(group.fields.size()));
        retain(l, group.table, -1);
        setField(l, parent, group.name);
        if (group.parent >= 0)
            lua_pop(l, 1);
    }
    lua_pop(l, 1);
    for (auto& list : lists) {
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[list.group].table.reference);
        lua_createtable(l, 0, 3);
        retain(l, list.distribution, -1);
        exposePool(l, list.current.main, list.items);
        if (list.current.junk) {
            lua_createtable(l, 0, 2);
            retain(l, list.junk, -1);
            exposePool(l, *list.current.junk, list.junkItems);
            setField(l, -2, "junk");
        }
        setField(l, -2, list.field);
        lua_pop(l, 1);
    }
    for (const auto& alias : containerAliases) {
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[alias.group].table.reference);
        lua_rawgeti(l, LUA_REGISTRYINDEX, lists[alias.list].distribution.reference);
        setField(l, -2, alias.field);
        lua_pop(l, 1);
    }
    // Vanilla publishes the same room table under both of these names.
    lua_createtable(l, 1, 0);
    lua_getglobal(l, "SuburbsDistributions");
    lua_rawseti(l, -2, 1);
    lua_setglobal(l, "Distributions");

    // V rows describe the normal part map, VS rows the ordered variants.
    // Reuse the exposed pools so edits through either spelling stay visible.
    lua_getglobal(l, "VehicleDistributions");
    const int vehicles = lua_absindex(l, -1);
    lua_newtable(l);
    const int index = lua_absindex(l, -1);
    for (size_t cursor = 0; cursor < source.size();) {
        auto row = nextLine(source, cursor);
        const auto variant = nextColumn(row);
        if (variant != "V" && variant != "VS")
            continue;
        const auto script = nextColumn(row);
        const auto map = variant == "V" ? script : nextColumn(row);
        if (script.empty() || script == "-" || map.empty() || map == "-")
            continue;
        rawField(l, vehicles, map);
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            continue;
        }
        rawField(l, index, script);
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            setField(l, index, script);
        }
        if (variant == "V") {
            lua_pushvalue(l, -2);
            setField(l, -2, "Normal");
        } else {
            luaL_getsubtable(l, -1, "Specific");
            lua_pushvalue(l, -3);
            lua_rawseti(l, -2, lua_rawlen(l, -2) + 1);
            lua_pop(l, 1);
        }
        lua_pop(l, 2);
    }
    lua_pushvalue(l, -1);
    vehicleIndex = luaL_ref(l, LUA_REGISTRYINDEX);
    lua_rawseti(l, vehicles, 1);
    lua_pop(l, 1);
    lua_pzre_tablechanged(l);
}

void LootEdits::resetLuaRegistration()
{
    previousDistributions.clear();
    previousDistributions.reserve(lists.size());
    for (auto& group : groups)
        group.table = {};
    for (auto& list : lists) {
        previousDistributions.push_back(std::move(list.current));
        if (list.sourceJunk)
            list.original.junk = list.sourceJunk;
        list.current = list.original;
        list.distribution = {};
        list.items = {};
        list.junk = {};
        list.junkItems = {};
    }
    failure.clear();
}

void LootEdits::finishLuaRegistration(lua_State* l, const ItemEdits& items)
{
    bool restoreTables = false;
    size_t alignedPools = 0;
    size_t nativeEdits = 0;
    for (size_t index = 0; index < previousDistributions.size(); ++index) {
        auto& list = lists[index];
        auto& previous = previousDistributions[index];
        if (list.current == previous)
            continue;
        if (alignPoolForReload(list.current.main, previous.main, items))
            ++alignedPools;
        if (list.current.junk && previous.junk && alignPoolForReload(*list.current.junk, *previous.junk, items))
            ++alignedPools;
        const auto* main = list.current.main == previous.main ? nullptr : &list.current.main;
        const auto* junk = list.current.junk && !(list.current.junk == previous.junk) ? &*list.current.junk : nullptr;
        const bool removeJunk = previous.junk && !list.current.junk;
        std::vector<std::pair<float*, float>> edits;
        std::string problem;
        if (prepareLiveEdits(list, previous, main, junk, removeJunk, items, edits, problem)) {
            for (const auto& [weight, value] : edits)
                *weight = value;
            nativeEdits += edits.size();
            continue;
        }
        if (previous.junk && !list.current.junk) {
            lua_createtable(l, 0, 2);
            retain(l, list.junk, -1);
            exposePool(l, *previous.junk, list.junkItems);
            lua_pop(l, 1);
        } else if (!previous.junk && list.current.junk) {
            lua_pushnil(l);
            retain(l, list.junk, -1);
            retain(l, list.junkItems, -1);
            lua_pop(l, 1);
        }
        list.current = std::move(previous);
        restoreTables = true;
        const std::string detail = std::string(list.key) + ": " + problem;
        log("World Lua reload retained the installed native loot pool", detail.c_str());
        noteLoad("loot", "world Lua reload", false, detail.c_str());
    }
    previousDistributions.clear();
    if (restoreTables || alignedPools)
        restore(l);
    if (alignedPools || nativeEdits) {
        const auto detail = std::to_string(alignedPools) + " pools aligned, " + std::to_string(nativeEdits) +
            " native weights or roll counts updated";
        log("Reconciled native loot on world Lua reload", detail.c_str());
    }
}

bool LootEdits::alignPoolForReload(Pool& rebuilt, const Pool& installed, const ItemEdits& items)
{
    if (rebuilt.entries.size() != installed.entries.size() || rebuilt == installed)
        return false;

    using Key = std::tuple<std::string_view, bool, bool>;
    const auto keyOf = [&](const Entry& entry) -> Key {
        bool empty = false;
        const auto name = lootItem(items, entry.item, empty);
        return {name.value_or(bareName(entry.item)), empty, entry.skipped};
    };

    std::map<Key, std::vector<const Entry*>> matches;
    for (const auto& entry : rebuilt.entries)
        matches[keyOf(entry)].push_back(&entry);

    // Lua can enumerate the same keys in a different order in the new VM.
    // Keep the installed slots and match duplicate entries by their weight first.
    std::vector<Entry> aligned;
    aligned.reserve(installed.entries.size());
    for (const auto& entry : installed.entries) {
        const auto match = matches.find(keyOf(entry));
        if (match == matches.end() || match->second.empty())
            return false;
        auto& candidates = match->second;
        const auto exact = std::find_if(candidates.begin(), candidates.end(), [&](const Entry* candidate) {
            return candidate->weight == entry.weight;
        });
        const auto selected = exact == candidates.end() ? candidates.begin() : exact;
        aligned.push_back(**selected);
        candidates.erase(selected);
    }
    if (aligned == rebuilt.entries)
        return false;
    rebuilt.entries.swap(aligned);
    return true;
}

void LootEdits::linkStockClutter(lua_State* l)
{
    const int top = lua_gettop(l);
    lua_getglobal(l, "ClutterTables");
    if (!lua_istable(l, -1)) {
        lua_settop(l, top);
        return;
    }
    const int clutter = lua_absindex(l, -1);
    std::vector<std::string> names;
    lua_pushnil(l);
    while (lua_next(l, clutter)) {
        const auto key = stringValue(l, -2);
        if (!key.empty() && lua_istable(l, -1))
            names.emplace_back(key);
        lua_pop(l, 1);
    }
    std::sort(names.begin(), names.end());
    for (const auto& aliasName : names) {
        rawField(l, clutter, aliasName);
        const int alias = lua_absindex(l, -1);
        rawField(l, alias, "rolls");
        int integer = 0;
        const auto rolls = lua_tointegerx(l, -1, &integer);
        lua_pop(l, 1);
        rawField(l, alias, "items");
        const int stockItems = lua_absindex(l, -1);
        const auto count = lua_istable(l, stockItems) ? lua_rawlen(l, stockItems) : 0;
        if (integer && rolls >= 0 && rolls <= std::numeric_limits<int>::max() && count && count % 2 == 0) {
            Pool stock{static_cast<int>(rolls), {}};
            for (size_t i = 1; i < count; i += 2) {
                lua_rawgeti(l, stockItems, static_cast<lua_Integer>(i));
                lua_rawgeti(l, stockItems, static_cast<lua_Integer>(i + 1));
                const auto name = stringValue(l, -2);
                if (name.empty() || lua_type(l, -1) != LUA_TNUMBER) {
                    lua_pop(l, 2);
                    break;
                }
                stock.entries.push_back({std::string(name), lua_tonumber(l, -1)});
                lua_pop(l, 2);
            }
            if (stock.entries.size() == count / 2) {
                for (auto& list : lists) {
                    if (!list.original.junk || list.original.junk->rolls != stock.rolls ||
                        list.original.junk->entries.size() != stock.entries.size())
                        continue;
                    const bool same = std::equal(stock.entries.begin(), stock.entries.end(),
                        list.original.junk->entries.begin(), [](const Entry& a, const Entry& b) {
                            return bareName(a.item) == bareName(b.item) &&
                                static_cast<float>(a.weight) == static_cast<float>(b.weight);
                        });
                    if (!same)
                        continue;
                    // Keep the stock spelling and weights as the Lua baseline. The baked rows
                    // are reused byte-for-byte when no mod changes the shared table.
                    if (!list.sourceJunk)
                        list.sourceJunk = list.original.junk;
                    list.original.junk = stock;
                    list.current.junk = stock;
                    retain(l, list.junk, alias);
                    retain(l, list.junkItems, stockItems);
                    lua_rawgeti(l, LUA_REGISTRYINDEX, list.distribution.reference);
                    lua_pushvalue(l, alias);
                    setField(l, -2, "junk");
                    lua_pop(l, 1);
                }
            }
        }
        lua_pop(l, 2);
    }
    lua_settop(l, top);
    lua_pzre_tablechanged(l);
}

bool LootEdits::changed(lua_State* l) const
{
    const int writes = lua_pzre_tablechanged(l);
    if (writes & 1)
        return true;
    // Replacing a distribution root requires a write to the global table.
    if (!(writes & 2))
        return false;
    lua_pushglobaltable(l);
    for (const auto root : roots) {
        const auto& group = groups[root];
        rawField(l, -1, group.name);
        const bool replaced = lua_topointer(l, -1) != group.table.identity;
        lua_pop(l, 1);
        if (replaced) {
            lua_pop(l, 1);
            return true;
        }
    }
    lua_pop(l, 1);
    return false;
}

bool LootEdits::adoptPool(lua_State* l, size_t groupIndex, std::string_view field, const ItemEdits& items,
    std::string& problem)
{
    const int top = lua_gettop(l);
    const int table = lua_absindex(l, -1);
    rawField(l, table, "rolls");
    const bool distribution = lua_type(l, -1) == LUA_TNUMBER;
    lua_pop(l, 1);
    // Part maps such as MVRVehicle point at real pools. They are not pools themselves.
    if (!distribution)
        return true;
    const Pool empty;
    std::optional<Pool> main;
    std::optional<Pool> junk;
    const auto finish = [&](bool accepted) {
        lua_settop(l, top);
        return accepted;
    };
    if (!readPool(l, table, empty, empty, items, main, problem) || !main)
        return finish(false);
    rawField(l, table, "junk");
    if (lua_istable(l, -1)) {
        rawField(l, -1, "rolls");
        const bool pool = lua_type(l, -1) == LUA_TNUMBER;
        lua_pop(l, 1);
        if (pool && !readPool(l, -1, empty, empty, items, junk, problem))
            return finish(false);
    }
    const auto& owner = groups[groupIndex];
    std::string key(field);
    if (owner.name == "VehicleDistributions")
        key.insert(0, "vehicle/");
    else if (owner.parent >= 0 && groups[owner.parent].name == "SuburbsDistributions")
        key.insert(0, std::string(owner.name) + "/");
    ownedNames.push_back(std::string(field));
    const auto& ownedField = ownedNames.back();
    ownedNames.push_back(std::move(key));
    const auto& ownedKey = ownedNames.back();
    groups[groupIndex].fields.insert(ownedField);
    List list;
    list.key = ownedKey;
    list.field = ownedField;
    list.group = static_cast<int>(groupIndex);
    list.appended = true;
    list.original.main = *main;
    if (junk)
        list.original.junk = *junk;
    list.current = list.original;
    lists.push_back(std::move(list));
    return finish(true);
}

bool LootEdits::readPool(lua_State* l, int table, const Pool& current, const Pool& original,
    const ItemEdits& items, std::optional<Pool>& change, std::string& problem)
{
    const auto reject = [&](std::string_view reason) {
        problem.assign(reason);
        return false;
    };
    table = lua_absindex(l, table);
    rawField(l, table, "rolls");
    const bool numeric = lua_type(l, -1) == LUA_TNUMBER;
    const auto rounded = numeric && std::isfinite(lua_tonumber(l, -1)) ? std::llround(lua_tonumber(l, -1)) : -1;
    const auto rolls = static_cast<lua_Integer>(rounded);
    const bool validRolls = numeric && rounded >= 0 && rounded <= std::numeric_limits<int>::max();
    lua_pop(l, 1);
    if (!validRolls)
        return reject("invalid roll count");
    rawField(l, table, "items");
    if (!lua_istable(l, -1))
        return reject("items must be a table");
    const int array = lua_absindex(l, -1);
    const size_t elements = lua_rawlen(l, array);
    if (elements % 2 != 0)
        return reject("items must contain complete item and weight pairs");
    // rawlen alone can hide a sparse entry beyond the array's boundary.
    lua_pushnil(l);
    while (lua_next(l, array)) {
        const auto key = lua_tointeger(l, -2);
        if (!lua_isinteger(l, -2) || key < 1 || static_cast<size_t>(key) > elements)
            return reject("items must be a dense array");
        lua_pop(l, 1);
    }
    if (rolls != current.rolls || elements / 2 != current.entries.size())
        change = Pool{static_cast<int>(rolls), {}};
    for (size_t i = 0; i < elements / 2; ++i) {
        lua_rawgeti(l, array, static_cast<lua_Integer>(2 * i + 1));
        const auto item = stringValue(l, -1);
        lua_rawgeti(l, array, static_cast<lua_Integer>(2 * i + 2));
        const auto weight = lua_tonumber(l, -1);
        if (item.empty() || lua_type(l, -1) != LUA_TNUMBER)
            return reject("expected an item name and numeric weight");
        const bool same = i < current.entries.size() && item == current.entries[i].item && weight == current.entries[i].weight;
        bool skipped = same && current.entries[i].skipped;
        if (!same) {
            const auto id = bareName(item);
            if (!itemName(item) || !std::isfinite(weight) || weight < 0 || weight > std::numeric_limits<float>::max())
                return reject(std::string("invalid item or weight for ").append(item));
            bool emptyFluid = false;
            if (!lootItem(items, item, emptyFluid) && std::none_of(original.entries.begin(), original.entries.end(),
                [id](const Entry& entry) { return bareName(entry.item) == id; })) {
                // Stock ItemPickerJava retains valid pairs when a reference has no item definition, so one
                // stale or misspelled name must not drop the rest of a mod's loot. Skipped pairs are never
                // written to the fork's loot rows, which keeps this independent of the engine layout.
                // capture() logs each skipped name once, and flags a mod item the baker did not produce.
                skipped = true;
            }
            if (!change) {
                change = Pool{static_cast<int>(rolls), {}};
                change->entries.insert(change->entries.end(), current.entries.begin(), current.entries.begin() + i);
            }
        }
        if (change)
            change->entries.push_back({std::string(item), weight, skipped});
        lua_pop(l, 2);
    }
    return true;
}

bool LootEdits::prepareLiveEdits(const List& list, const Distribution& current, const Pool* nextMain,
    const Pool* nextJunk, bool removeJunk, const ItemEdits& items,
    std::vector<std::pair<float*, float>>& edits, std::string& problem)
{
    if (!nextMain && !nextJunk && !removeJunk)
        return true;
    const auto* native = liveLists();
    if (!native) {
        // Stock IsoWorld.init runs ItemPickerJava.Parse before OnInitGlobalModData, so a later Lua edit changes
        // no container until a reparse. Builds without live access to the fork's pools match that.
        static bool reported = false;
        if (!std::exchange(reported, true))
            log("Loot edits after world load are ignored on this build, as stock ignores them after ItemPickerJava.Parse");
        return true;
    }
    if (removeJunk || (nextJunk && !current.junk)) {
        problem = "the running game can only update existing pool weights and roll counts";
        return false;
    }
    auto* record = std::find_if(native->records, native->records + native->count, [&](const NativeList& candidate) {
        return candidate.nameLength == static_cast<int64_t>(list.key.size()) &&
            readable(candidate.name, list.key.size()) &&
            std::string_view(candidate.name, list.key.size()) == list.key;
    });
    const auto preparePool = [&](const Pool& from, const Pool& to, NativeDrops& drops, float& rolls) {
        bool prefix = to.entries.size() >= from.entries.size();
        for (size_t i = 0; prefix && i < from.entries.size(); ++i)
            prefix = from.entries[i].item == to.entries[i].item && from.entries[i].skipped == to.entries[i].skipped;
        if (!prefix) {
            problem = "the running native pool cannot change the item count";
            return false;
        }
        std::vector<NativeDrop> extra;
        for (size_t i = from.entries.size(); i < to.entries.size(); ++i) {
            const auto& edited = to.entries[i];
            if (edited.skipped)
                continue;
            bool empty = false;
            const auto nativeName = lootItem(items, edited.item, empty);
            const auto id = nativeName ? items.nativeIndex(*nativeName) : std::nullopt;
            if (!id) {
                problem = "the running native pool cannot add an entry: " + edited.item;
                return false;
            }
            NativeDrop drop{};
            drop.item = static_cast<int32_t>(*id);
            drop.weight = static_cast<float>(edited.weight);
            drop.emptyFluid = empty ? 1 : 0;
            extra.push_back(drop);
        }
        if (!extra.empty()) {
            const auto nextCount = drops.count + static_cast<int64_t>(extra.size());
            auto* block = static_cast<NativeDrop*>(std::malloc(sizeof(NativeDrop) * static_cast<size_t>(nextCount)));
            if (!block || (drops.count > 0 && !readable(drops.records, sizeof(NativeDrop) * static_cast<size_t>(drops.count)))) {
                std::free(block);
                problem = "the running native pool cannot change the item count";
                return false;
            }
            if (drops.count > 0)
                std::memcpy(block, drops.records, sizeof(NativeDrop) * static_cast<size_t>(drops.count));
            std::memcpy(block + drops.count, extra.data(), sizeof(NativeDrop) * extra.size());
            drops.records = block;
            drops.count = nextCount;
        }
        const auto currentCount = std::count_if(from.entries.begin(), from.entries.end(),
            [](const Entry& entry) { return !entry.skipped; }) + static_cast<std::ptrdiff_t>(extra.size());
        if (drops.count != currentCount || rolls != static_cast<float>(from.rolls) || (drops.count &&
            !readable(drops.records, static_cast<size_t>(drops.count) * sizeof(NativeDrop), true))) {
            problem = "the running native pool has different roll or entry counts";
            return false;
        }
        size_t nativeIndex = 0;
        for (size_t i = 0; i < from.entries.size(); ++i) {
            const auto& old = from.entries[i];
            const auto& edited = to.entries[i];
            if (old.skipped != edited.skipped) {
                problem = "the running native pool cannot add or omit an entry: " + old.item + " -> " + edited.item;
                return false;
            }
            if (old.skipped)
                continue;
            auto& drop = drops.records[nativeIndex++];
            if (old.item == edited.item && old.weight == edited.weight)
                continue;
            bool empty = false;
            const auto nativeName = lootItem(items, old.item, empty);
            const auto oldId = nativeName ? items.nativeIndex(*nativeName) : std::nullopt;
            if (old.item != edited.item) {
                bool nextEmpty = false;
                const auto nextName = lootItem(items, edited.item, nextEmpty);
                const auto nextId = nextName ? items.nativeIndex(*nextName) : std::nullopt;
                if (oldId != nextId || empty != nextEmpty) {
                    problem = "the running native pool cannot replace or reorder entries: " + old.item + " -> " + edited.item;
                    return false;
                }
            }
            const auto oldWeight = static_cast<float>(old.weight);
            if (drop.item != (oldId ? static_cast<int32_t>(*oldId) : -1) ||
                (drop.emptyFluid != 0) != empty || !std::isfinite(drop.weight) ||
                (drop.weight != oldWeight && drop.weight != std::nextafter(oldWeight, drop.weight))) {
                problem = "the running native entry differs for " + old.item;
                return false;
            }
            if (old.weight != edited.weight)
                edits.emplace_back(&drop.weight, static_cast<float>(edited.weight));
        }
        if (from.rolls != to.rolls)
            edits.emplace_back(&rolls, static_cast<float>(to.rolls));
        return true;
    };
    auto* mutableRecord = const_cast<NativeList*>(record);
    if (record != native->records + native->count && (!nextMain || preparePool(current.main, *nextMain, mutableRecord->main, mutableRecord->rolls)) &&
        (!nextJunk || (record->hasJunk && preparePool(*current.junk, *nextJunk, mutableRecord->junk, mutableRecord->junkRolls))))
        return true;
    if (problem.empty())
        problem = "the running native pool is unavailable";
    return false;
}

// Some maps publish their own room table as SuburbsDistributions after inserting
// it into Distributions. Translate the procedural routes without unbinding any
// existing room, direct pool or references retained by other mods.
bool LootEdits::readRoutes(lua_State* l, int table, Routes& pending, std::string& problem) const
{
    table = lua_absindex(l, table);
    problem = "expected a room table with procedural containers";
    lua_pushnil(l);
    while (lua_next(l, table)) {
        const auto room = stringValue(l, -2);
        if (!itemName(room) || !lua_istable(l, -1))
            return false;
        lua_pushnil(l);
        while (lua_next(l, -2)) {
            const auto container = stringValue(l, -2);
            if (!itemName(container) || !lua_istable(l, -1))
                return false;
            rawField(l, -1, "procedural");
            if (!lua_isboolean(l, -1) || !lua_toboolean(l, -1))
                return false;
            lua_pop(l, 1);
            rawField(l, -1, "procList");
            if (!lua_istable(l, -1) || lua_rawlen(l, -1) == 0)
                return false;
            auto& entries = pending[{std::string(room), std::string(container)}];
            const size_t count = lua_rawlen(l, -1);
            for (size_t i = 1; i <= count; ++i) {
                lua_rawgeti(l, -1, static_cast<lua_Integer>(i));
                if (!lua_istable(l, -1))
                    return false;
                rawField(l, -1, "name");
                const auto name = stringValue(l, -1);
                if (!itemName(name))
                    return false;
                std::string entry = "P\t" + std::string(name);
                lua_pop(l, 1);
                int minimum = 0;
                for (const auto key : {"min", "max", "weightChance"}) {
                    rawField(l, -1, key);
                    int valid = 0;
                    const auto value = lua_tointegerx(l, -1, &valid);
                    const bool missing = lua_isnil(l, -1);
                    lua_pop(l, 1);
                    if (!missing && (!valid || value < 0 || value > 2147483647))
                        return false;
                    const int number = missing ? (key[0] == 'm' && key[1] == 'a' ? 99 : 0) : static_cast<int>(value);
                    if (std::string_view(key) == "min")
                        minimum = number;
                    if (std::string_view(key) == "max" && number < minimum)
                        return false;
                    entry += "\t" + std::to_string(number);
                }
                for (const auto key : {"forceForTiles", "forceForItems", "forceForZones", "forceForRooms"}) {
                    rawField(l, -1, key);
                    const auto value = stringValue(l, -1);
                    if ((!lua_isnil(l, -1) && lua_type(l, -1) != LUA_TSTRING) ||
                        value.find_first_of("\t\r\n\0", 0, 4) != std::string_view::npos)
                        return false;
                    entry += '\t';
                    entry.append(value.empty() ? std::string_view("-") : value);
                    lua_pop(l, 1);
                }
                entries.push_back(std::move(entry));
                lua_pop(l, 1);
            }
            lua_pop(l, 2);
        }
        lua_pop(l, 1);
    }
    if (pending.empty())
        return false;
    problem.clear();
    return true;
}

bool LootEdits::overlayPools(lua_State* l, int table, size_t groupIndex, std::string& problem)
{
    table = lua_absindex(l, table);
    const auto& owner = groups[groupIndex];
    lua_rawgeti(l, LUA_REGISTRYINDEX, owner.table.reference);
    const int target = lua_absindex(l, -1);
    bool any = false;
    lua_pushnil(l);
    while (lua_next(l, table)) {
        const auto field = stringValue(l, -2);
        if (!itemName(field) || !lua_istable(l, -1))
            return false;
        rawField(l, -1, "rolls");
        if (lua_type(l, -1) != LUA_TNUMBER)
            return false;
        lua_pop(l, 1);
        rawField(l, target, field);
        if (!lua_isnil(l, -1) && !lua_rawequal(l, -1, -2)) {
            // During world registration the already installed appended pools
            // are exposed again. Never overwrite an unrelated earlier pool.
            if (previousDistributions.empty() || std::none_of(lists.begin(), lists.end(), [&](const List& list) {
                return list.appended && list.group == static_cast<int>(groupIndex) && list.field == field;
            })) {
                problem = "replacement would overwrite " + std::string(field);
                return false;
            }
        }
        lua_pop(l, 1);
        setField(l, target, field);
        any = true;
    }
    lua_pop(l, 1);
    return any;
}

bool LootEdits::capture(lua_State* l, const ItemEdits& items, bool startup)
{
    struct Change {
        size_t list;
        std::optional<Pool> main;
        std::optional<Pool> junk;
        bool removeJunk = false;
    };
    const int top = lua_gettop(l);
    std::string problem;
    Routes pending;
    const size_t oldSize = lists.size();
    bool insertedRooms = false;
    auto fail = [&](std::string_view name, bool zombie = false) {
        lua_settop(l, top);
        failure = zombie ? "Invalid or unsupported zombie loot edit in " : "Invalid or unsupported loot edit in ";
        failure.append(name);
        if (!problem.empty())
            failure.append(". ").append(problem);
        // Do not expose an earlier adopted pool from the same failed script.
        while (lists.size() > oldSize) {
            const auto& added = lists.back();
            groups[added.group].fields.erase(added.field);
            lists.pop_back();
        }
        if (insertedRooms) {
            lua_getglobal(l, "Distributions");
            const auto length = static_cast<lua_Integer>(lua_rawlen(l, -1));
            for (lua_Integer i = 1; i <= length; ++i) {
                lua_rawgeti(l, -1, i + 1);
                lua_rawseti(l, -2, i);
            }
            lua_pop(l, 1);
        }
        return false;
    };
    for (size_t groupIndex = 0; groupIndex < groups.size(); ++groupIndex) {
        auto& group = groups[groupIndex];
        if (group.parent < 0)
            lua_pushglobaltable(l);
        else
            lua_rawgeti(l, LUA_REGISTRYINDEX, groups[group.parent].table.reference);
        rawField(l, -1, group.name);
        if (lua_topointer(l, -1) != group.table.identity) {
            if (!startup || !lua_istable(l, -1))
                return fail(group.name);
            const int replacement = lua_absindex(l, -1);
            if (group.parent < 0 && group.name == "SuburbsDistributions") {
                lua_getglobal(l, "Distributions");
                if (!lua_istable(l, -1))
                    return fail(group.name);
                lua_rawgeti(l, -1, 1);
                insertedRooms = lua_rawequal(l, -1, replacement) != 0;
                lua_pop(l, 2);
                if (!insertedRooms || !readRoutes(l, replacement, pending, problem))
                    return fail(group.name);
            } else if (group.parent < 0 && group.name == "ProceduralDistributions") {
                rawField(l, replacement, "list");
                const auto child = std::find_if(groups.begin(), groups.end(), [&](const Group& candidate) {
                    return candidate.parent == static_cast<int>(groupIndex) && candidate.name == "list";
                });
                if (!lua_istable(l, -1) || child == groups.end() ||
                    !overlayPools(l, -1, static_cast<size_t>(child - groups.begin()), problem))
                    return fail(group.name);
                lua_pop(l, 1);
            } else if (group.name == "list" && group.parent >= 0 && groups[group.parent].name == "ProceduralDistributions") {
                if (!overlayPools(l, replacement, groupIndex, problem))
                    return fail(group.name);
            } else
                return fail(group.name);
            lua_pop(l, 1);
            lua_rawgeti(l, LUA_REGISTRYINDEX, group.table.reference);
            lua_pushvalue(l, -1);
            setField(l, -3, group.name);
        }
        lua_pushnil(l);
        while (lua_next(l, -2)) {
            // Stock keeps VehicleDistributions[1] as the script-name index beside the named pools.
            if (lua_type(l, -2) != LUA_TSTRING) {
                lua_pop(l, 1);
                continue;
            }
            const auto field = stringValue(l, -2);
            if (group.fields.count(field) == 0) {
                // Mods keep idempotency flags beside ProceduralDistributions.list.
                // Leave those Lua values alone. Pool entries inside list still
                // go through the normal validation and rollback path.
                if (group.parent < 0 && group.name == "ProceduralDistributions" && lua_isboolean(l, -1)) {
                    lua_pop(l, 1);
                    continue;
                }
                if (!lua_istable(l, -1) || !adoptPool(l, groupIndex, field, items, problem))
                    return fail(field.empty() ? group.name : field);
                // Non-pool keys are accepted without a list. Remember them so a later
                // capture does not treat the same key as a new edit.
                if (group.fields.count(field) == 0) {
                    ownedNames.push_back(std::string(field));
                    group.fields.insert(ownedNames.back());
                }
            }
            lua_pop(l, 1);
        }
        lua_pop(l, 2);
    }

    for (const auto& alias : containerAliases) {
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[alias.group].table.reference);
        rawField(l, -1, alias.field);
        if (lua_topointer(l, -1) != lists[alias.list].distribution.identity)
            return fail(groups[alias.group].name);
        lua_pop(l, 2);
    }

    std::vector<Change> changes;
    const Pool empty;
    for (size_t index = 0; index < lists.size(); ++index) {
        auto& list = lists[index];
        const bool zombie = list.key == "all/inventorymale" || list.key == "all/inventoryfemale";
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[list.group].table.reference);
        rawField(l, -1, list.field);
        if (!lua_istable(l, -1))
            return fail(list.key, zombie);
        const int distribution = lua_absindex(l, -1);
        Change change{index, {}, {}, false};
        if (!readPool(l, distribution, list.current.main, list.original.main, items, change.main, problem))
            return fail(list.key, zombie);
        bool rebound = lua_topointer(l, distribution) != list.distribution.identity ||
            lua_topointer(l, -1) != list.items.identity;
        rawField(l, distribution, "junk");
        if (lua_isnil(l, -1)) {
            change.removeJunk = list.current.junk.has_value();
        } else {
            if (!lua_istable(l, -1))
                return fail(list.key, zombie);
            rebound |= lua_topointer(l, -1) != list.junk.identity;
            if (!readPool(l, -1, list.current.junk ? *list.current.junk : empty,
                list.original.junk ? *list.original.junk : empty, items, change.junk, problem))
                return fail(list.key, zombie);
            rebound |= lua_topointer(l, -1) != list.junkItems.identity;
            if (!list.current.junk && !change.junk)
                change.junk.emplace();
        }
        if (rebound || change.main || change.junk || change.removeJunk)
            changes.push_back(std::move(change));
        lua_settop(l, top);
    }

    std::vector<std::pair<float*, float>> liveEdits;
    if (!startup) {
        for (const auto& change : changes) {
            const auto& list = lists[change.list];
            const auto* main = change.main ? &*change.main : nullptr;
            const auto* junk = change.junk ? &*change.junk : nullptr;
            if (!prepareLiveEdits(list, list.current, main, junk, change.removeJunk, items, liveEdits, problem))
                return fail(list.key);
        }
    }

    const auto reportMissing = [&](const Pool& pool) {
        for (const auto& entry : pool.entries)
            if (entry.skipped && skippedReferences.insert(entry.item).second)
                log(items.isUnbaked(entry.item) ? "Loot reference names a mod item the fork's baker did not produce"
                    : "Loot reference has no item definition; skipped as stock does", entry.item.c_str());
    };
    for (auto& change : changes) {
        auto& list = lists[change.list];
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[list.group].table.reference);
        rawField(l, -1, list.field);
        const int distribution = lua_absindex(l, -1);
        const bool replaced = lua_topointer(l, distribution) != list.distribution.identity;
        retain(l, list.distribution, distribution);
        rawField(l, distribution, "items");
        retain(l, list.items, -1);
        rawField(l, distribution, "junk");
        retain(l, list.junk, -1);
        if (lua_istable(l, -1))
            rawField(l, -1, "items");
        else
            lua_pushnil(l);
        retain(l, list.junkItems, -1);
        if (change.main) {
            reportMissing(*change.main);
            list.current.main = std::move(*change.main);
        }
        if (change.junk) {
            reportMissing(*change.junk);
            list.current.junk = std::move(*change.junk);
        }
        if (change.removeJunk)
            list.current.junk.reset();
        if (replaced) {
            for (const auto& alias : containerAliases) {
                if (alias.list != change.list)
                    continue;
                lua_rawgeti(l, LUA_REGISTRYINDEX, groups[alias.group].table.reference);
                lua_pushvalue(l, distribution);
                setField(l, -2, alias.field);
                lua_pop(l, 1);
            }
        }
        lua_settop(l, top);
    }
    for (const auto& [weight, value] : liveEdits)
        *weight = value;
    if (!liveEdits.empty())
        log("Updated native loot rolls and weights in the running world");
    for (const auto& [key, rows] : pending) {
        auto& target = routes[key];
        for (const auto& row : rows)
            if (std::find(target.begin(), target.end(), row) == target.end())
                target.push_back(row);
    }
    return true;
}

void LootEdits::restorePool(lua_State* l, const Pool& pool, const Table& items)
{
    lua_pushinteger(l, pool.rolls);
    setField(l, -2, "rolls");
    if (items.reference == LUA_NOREF) {
        lua_pushnil(l);
        setField(l, -2, "items");
        return;
    }
    lua_rawgeti(l, LUA_REGISTRYINDEX, items.reference);
    clearTable(l, -1);
    setItems(l, pool);
    setField(l, -2, "items");
}

void LootEdits::restore(lua_State* l) const
{
    for (const auto& group : groups) {
        if (group.parent < 0)
            lua_pushglobaltable(l);
        else
            lua_rawgeti(l, LUA_REGISTRYINDEX, groups[group.parent].table.reference);
        lua_rawgeti(l, LUA_REGISTRYINDEX, group.table.reference);
        lua_pushnil(l);
        while (lua_next(l, -2)) {
            lua_pop(l, 1);
            if (group.fields.count(stringValue(l, -1)) == 0) {
                lua_pushvalue(l, -1);
                lua_pushnil(l);
                lua_rawset(l, -4);
            }
        }
        if (group.parent < 0 && group.name == "VehicleDistributions") {
            lua_rawgeti(l, LUA_REGISTRYINDEX, vehicleIndex);
            lua_rawseti(l, -2, 1);
        }
        setField(l, -2, group.name);
        lua_pop(l, 1);
    }
    for (const auto& list : lists) {
        if (list.distribution.reference == LUA_NOREF)
            continue;
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[list.group].table.reference);
        lua_rawgeti(l, LUA_REGISTRYINDEX, list.distribution.reference);
        restorePool(l, list.current.main, list.items);
        if (list.current.junk) {
            lua_rawgeti(l, LUA_REGISTRYINDEX, list.junk.reference);
            restorePool(l, *list.current.junk, list.junkItems);
        } else {
            lua_pushnil(l);
        }
        setField(l, -2, "junk");
        setField(l, -2, list.field);
        lua_pop(l, 1);
    }
    for (const auto& alias : containerAliases) {
        lua_rawgeti(l, LUA_REGISTRYINDEX, groups[alias.group].table.reference);
        lua_rawgeti(l, LUA_REGISTRYINDEX, lists[alias.list].distribution.reference);
        setField(l, -2, alias.field);
        lua_pop(l, 1);
    }
    lua_pzre_tablechanged(l);
}

std::string LootEdits::makeRows(const List& list, const ItemEdits& items) const
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9);
    auto writeItems = [&](const Pool& pool, std::string_view prefix) {
        out << prefix;
        for (const auto& entry : pool.entries) {
            if (entry.skipped)
                continue;
            bool empty = false;
            const auto name = lootItem(items, entry.item, empty);
            out << '\t' << name.value_or(bareName(entry.item));
            if (empty)
                out << "Empty";
            out << '\t' << entry.weight;
        }
        out << newline;
    };
    out << "L\t" << list.key << '\t' << list.current.main.rolls;
    if (!list.flags.empty())
        out << '\t' << list.flags;
    out << newline;
    writeItems(list.current.main, "I");
    if (list.current.junk) {
        out << "J\t" << list.current.junk->rolls << newline;
        writeItems(*list.current.junk, "JI");
    }
    return out.str();
}

std::string LootEdits::routeRows(std::string_view rows) const
{
    // Pools and rooms can be supplied by different files, in either order.
    // Resolve names only after every startup transaction has completed.
    std::unordered_set<std::string_view> pools;
    for (const auto& list : lists)
        pools.insert(list.key);
    Routes pending;
    size_t count = 0;
    for (const auto& [key, entries] : routes) {
        for (const auto& entry : entries) {
            std::string_view row(entry);
            nextColumn(row);
            if (!pools.count(nextColumn(row))) {
                log("Skipped room route with no corresponding loot pool", entry.c_str());
                noteLoad("loot", "room distribution", false, entry.c_str());
                continue;
            }
            pending[key].push_back(entry);
            ++count;
        }
    }
    std::string out;
    out.reserve(rows.size() + count * 96);
    auto line = [&](std::string_view text) {
        out.append(text);
        out.append(newline);
    };
    auto write = [&](Routes::iterator it, std::string_view direct) {
        line("C\t" + it->first.second + "\tproc");
        // Keep an existing direct distribution in the procedural selection.
        if (!direct.empty())
            line("P\t" + std::string(direct) + "\t0\t99\t100\t-\t-\t-\t-");
        for (const auto& entry : it->second)
            line(entry);
        pending.erase(it);
    };
    std::string room;
    auto finishRoom = [&]() {
        auto it = pending.lower_bound({room, ""});
        while (it != pending.end() && it->first.first == room)
            write(it++, {});
        room.clear();
    };
    for (size_t cursor = 0; cursor < rows.size();) {
        const auto original = nextLine(rows, cursor);
        auto row = original;
        const auto type = nextColumn(row);
        if (!room.empty() && type != "C" && type != "P")
            finishRoom();
        if (type == "R")
            room = nextColumn(row);
        if (type == "C") {
            const auto it = pending.find({room, std::string(nextColumn(row))});
            if (it != pending.end()) {
                const auto kind = nextColumn(row);
                write(it, kind == "list" ? nextColumn(row) : std::string_view());
                continue;
            }
        }
        line(original);
    }
    finishRoom();
    while (!pending.empty()) {
        room = pending.begin()->first.first;
        line("R\t" + room);
        finishRoom();
    }
    log("Merged native procedural loot routes", std::to_string(count).c_str());
    return out;
}

std::optional<std::string> LootEdits::render(const ItemEdits& items) const
{
    std::optional<std::string> result;
    for (auto i = lists.rbegin(); i != lists.rend(); ++i) {
        if (i->appended) {
            if (!result)
                result = source;
            if (!result->empty() && result->back() != '\n')
                *result += '\n';
            *result += makeRows(*i, items);
            continue;
        }
        if (i->current == i->original)
            continue;
        if (!result)
            result = source;
        result->replace(i->begin, i->end - i->begin, makeRows(*i, items));
    }
    if (!routes.empty())
        return routeRows(result ? *result : source);
    return result;
}
}

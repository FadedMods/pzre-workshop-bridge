#pragma once

#include "runtime.hpp"
#include <deque>
#include <map>
#include <unordered_set>

struct lua_State;

namespace pzre {
class LootEdits {
public:
    explicit LootEdits(const fs::path& source);
    LootEdits(const LootEdits&) = delete;
    LootEdits& operator=(const LootEdits&) = delete;
    void expose(lua_State* state);
    void linkStockClutter(lua_State* state);
    void resetLuaRegistration();
    void finishLuaRegistration(lua_State* state, const ItemEdits& items);
    bool changed(lua_State* state) const;
    bool capture(lua_State* state, const ItemEdits& items, bool startup);
    void restore(lua_State* state) const;
    std::optional<std::string> render(const ItemEdits& items) const;
    const std::string& error() const noexcept { return failure; }

private:
    struct Entry {
        std::string item;
        double weight;
        bool skipped = false;
        bool operator==(const Entry& other) const
        {
            return item == other.item && weight == other.weight && skipped == other.skipped;
        }
    };

    struct Pool {
        int rolls = 0;
        std::vector<Entry> entries;
        bool operator==(const Pool& other) const { return rolls == other.rolls && entries == other.entries; }
    };

    struct Distribution {
        Pool main;
        std::optional<Pool> junk;
        bool operator==(const Distribution& other) const { return main == other.main && junk == other.junk; }
    };

    struct Table {
        int reference = -2;
        const void* identity = nullptr;
    };

    struct Group {
        std::string_view name;
        int parent;
        Table table;
        std::unordered_set<std::string_view> fields;
    };

    struct List {
        std::string_view key;
        std::string_view field;
        std::string_view flags;
        int group = -1;
        size_t begin = 0;
        size_t end = 0;
        bool appended = false;
        Distribution original;
        Distribution current;
        std::optional<Pool> sourceJunk;
        Table distribution;
        Table items;
        Table junk;
        Table junkItems;
    };

    struct ContainerAlias {
        int group;
        std::string_view field;
        size_t list;
    };

    int group(std::string_view name, int parent);
    static Pool nativePool(std::string_view rolls, std::string_view items, std::string_view rowType);
    static void retain(lua_State* l, Table& table, int index);
    static void setItems(lua_State* l, const Pool& pool);
    static void exposePool(lua_State* l, const Pool& pool, Table& items);
    static void restorePool(lua_State* l, const Pool& pool, const Table& items);
    static bool readPool(lua_State* l, int table, const Pool& current, const Pool& original,
        const ItemEdits& items, std::optional<Pool>& change, std::string& problem);
    bool adoptPool(lua_State* l, size_t groupIndex, std::string_view field, const ItemEdits& items, std::string& problem);
    static bool prepareLiveEdits(const List& list, const Distribution& current, const Pool* nextMain,
        const Pool* nextJunk, bool removeJunk, const ItemEdits& items,
        std::vector<std::pair<float*, float>>& edits, std::string& problem);
    static bool alignPoolForReload(Pool& rebuilt, const Pool& installed, const ItemEdits& items);
    std::string makeRows(const List& list, const ItemEdits& items) const;
    using Routes = std::map<std::pair<std::string, std::string>, std::vector<std::string>>;
    bool readRoutes(lua_State* l, int table, Routes& pending, std::string& problem) const;
    bool overlayPools(lua_State* l, int table, size_t groupIndex, std::string& problem);
    std::string routeRows(std::string_view rows) const;
    Routes routes;

    std::string source;
    std::string_view newline;
    std::vector<Group> groups;
    std::vector<size_t> roots;
    std::vector<List> lists;
    std::vector<Distribution> previousDistributions;
    std::vector<ContainerAlias> containerAliases;
    int vehicleIndex = -2;
    std::unordered_set<std::string> skippedReferences;
    std::deque<std::string> ownedNames;
    std::string failure;
};
}

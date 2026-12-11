#pragma once
#include <string>
#include <string_view>

struct lua_State;

namespace pzre {
constexpr size_t modDataLimit = 32 * 1024 * 1024;
inline constexpr std::string_view localPlayerModData = "player:0";
std::string itemUnwantedKey(std::string_view name);
bool playerItemUnwanted(lua_State* l, std::string_view name);
void setPlayerItemUnwanted(lua_State* l, std::string_view name, bool unwanted);
void exposeModData(lua_State* l, int (*names)(lua_State*));
void pushModData(lua_State* l);
bool modDataTableHasEntries(lua_State* l, int table);
void peekObjectModData(lua_State* l, std::string_view key);
void pushObjectModData(lua_State* l, std::string_view key);
void setObjectModData(lua_State* l, std::string_view key, int value);
void removeObjectModData(lua_State* l, std::string_view key);
void resetModData(lua_State* l, std::string_view saved);
std::string snapshotModData(lua_State* l);
std::string snapshotModDataTable(lua_State* l, int table);
void pushSavedModDataTable(lua_State* l, std::string_view bytes);
std::string checkpointNamedModData(lua_State* l, std::string_view previous);
}

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

struct lua_State;

namespace pzre {
inline constexpr uintptr_t ef4SandboxRva = 0x2c381e0;
inline constexpr size_t ef4SandboxBytes = 508;

using SandboxValue = std::variant<bool, int32_t, double, std::string>;
using SandboxValues = std::map<std::string, SandboxValue, std::less<>>;

// One "option NAME { ... }" block of a mod's sandbox-options.txt.
struct SandboxDeclaration {
    std::string type; // boolean, integer, double, enum or string
    SandboxValue value; // the declared default
    std::optional<double> min;
    std::optional<double> max;
    std::optional<int32_t> numValues;
};
using SandboxDeclarations = std::map<std::string, SandboxDeclaration, std::less<>>;

struct SandboxView {
    const unsigned char* record = nullptr;
    SandboxValues defaults;
    SandboxDeclarations declarations;
};

SandboxView readSandboxView(const unsigned char* state, const std::vector<std::filesystem::path>& mediaRoots,
    const std::map<std::string, std::string>& overrides = {});
std::optional<SandboxValue> readNativeSandboxValue(const unsigned char* state, std::string_view name);
std::optional<SandboxValue> readLuaSandboxValue(lua_State* l, std::string_view name, const SandboxValue& declared);
int sandboxDayLengthMinutes(const unsigned char* state);
// The hour a new world starts at (GameTime:getStartTimeOfDay).
int sandboxStartHour(const unsigned char* state);
// The native sandbox record exposeSandbox bound to this state, or null.
const unsigned char* sandboxRecord(lua_State* l);
void exposeSandbox(lua_State* l, const SandboxView& sandbox);
void refreshSandboxVars(lua_State* l);
// Mod options changed through SandboxOptions (setValue or parse) belong to the world, as
// stock keeps them in the save's map_sand.bin. These keep them in the bridge's world ModData.
void saveSandboxOverrides(lua_State* l);
void restoreSandboxOverrides(lua_State* l);
}

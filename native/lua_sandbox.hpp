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

struct SandboxView {
    const unsigned char* record = nullptr;
    SandboxValues defaults;
};

SandboxView readSandboxView(const unsigned char* state, const std::vector<std::filesystem::path>& mediaRoots);
std::optional<SandboxValue> readNativeSandboxValue(const unsigned char* state, std::string_view name);
std::optional<SandboxValue> readLuaSandboxValue(lua_State* l, std::string_view name, const SandboxValue& declared);
int sandboxDayLengthMinutes(const unsigned char* state);
void exposeSandbox(lua_State* l, const SandboxView& sandbox);
void refreshSandboxVars(lua_State* l);
}
